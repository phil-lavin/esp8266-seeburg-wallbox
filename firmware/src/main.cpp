#include <Arduino.h>
#include <ArduinoOTA.h>
#include <stdarg.h>
#include <algorithm>
#include "wifi.h"
#include "oled.h"
#include "api.h"

// Which GPIO pin is the wallbox signal connected to?
#define INPUT_PIN 14

// The pin goes LOW while the wallbox contact is closed, one pulse per step of the arm.
// A level only counts once it has been stable this long. This removes contact bounce, mains
// zero-crossing dropouts (no capacitor fitted) and chatter on slow edges (capacitor fitted).
// Without the capacitor the pin is only LOW for ~9ms between dropouts, so this must stay below that.
#define DEBOUNCE_MSEC 5
// What is the minimum HIGH time before a pulse for it to count as "after the gap"
#define MIN_GAP_LEN_MSEC 250 // 0.25 sec
// How long the contact must stay open for the train to have ended. Open, not just unchanged:
// on J selections the contact stays closed for ~1.4s before the gap.
#define MIN_TRAIN_BOUNDARY_MSEC 1000 // 1 sec

// Edges are timestamped by the interrupt and decoded in loop(), so a blocking display update or
// API call can't skew the timing. 512 edges covers several seconds of the no-capacitor signal.
#define EDGE_BUFFER_SIZE 512 // must be a power of 2

// Diagnostics: after each burst of activity on the pin (3s of silence), send every raw
// edge and what the decoder made of it to the jukebox server, which logs it. 1 to enable.
#ifndef DEBUG_PULSES
#define DEBUG_PULSES 0
#endif

// Application states
enum AppState {
  STATE_CONNECTING,
  STATE_SHOW_IP,
  STATE_MONITORING,
  STATE_DECODING
};

AppState appState = STATE_CONNECTING;   // Current state of the application's loop
uint32_t stateTimer = 0;                // General-purpose timer for state transitions
uint32_t lastSignalCheck = 0;           // Timer for WiFi signal strength checks
bool otaStarted = false;                // OTA is started once, on the first WiFi connection

int rawLevel = HIGH;                    // Pin level after the last edge from the ISR
uint32_t rawTime = 0;                   // When that edge happened
int pinState = HIGH;                    // Debounced pin level
uint32_t lastPulseTime = 0;             // When the debounced level last changed
int beforeGap = 0;                      // Pulse count before the gap
int afterGap = 0;                       // Pulse count after the gap
bool gapDetected = false;               // Whether a gap has been detected in this train

// Single-producer (ISR) / single-consumer (loop) ring buffer of edges
volatile uint32_t edgeTime[EDGE_BUFFER_SIZE];
volatile uint8_t edgeLevel[EDGE_BUFFER_SIZE];
volatile uint16_t edgeHead = 0;         // Written only by the ISR
volatile uint16_t edgeTail = 0;         // Written only by loop()
volatile bool edgeOverflow = false;

void IRAM_ATTR onInputEdge() {
  uint16_t next = (edgeHead + 1) & (EDGE_BUFFER_SIZE - 1);

  if (next == edgeTail) {
    edgeOverflow = true;
    return;
  }

  edgeTime[edgeHead] = millis();
  edgeLevel[edgeHead] = digitalRead(INPUT_PIN);
  edgeHead = next;
}

#if DEBUG_PULSES
#define DEBUG_MAX_EDGES 600
#define DEBUG_QUIET_MSEC 3000
uint32_t dbgTime[DEBUG_MAX_EDGES];
uint8_t dbgLevel[DEBUG_MAX_EDGES];
int dbgCount = 0;
int dbgDropped = 0;
bool dbgActive = false;
uint32_t dbgStart = 0;
uint32_t dbgLast = 0;
char dbgNotes[300];
size_t dbgNotesLen = 0;

void dbgNote(const char* fmt, ...) {
  if (!dbgActive || dbgNotesLen >= sizeof(dbgNotes) - 1) return;
  va_list args;
  va_start(args, fmt);
  int n = vsnprintf(dbgNotes + dbgNotesLen, sizeof(dbgNotes) - dbgNotesLen, fmt, args);
  va_end(args);
  if (n > 0) dbgNotesLen = std::min(sizeof(dbgNotes) - 1, dbgNotesLen + n);
}

void dbgEdge(uint32_t time, int level) {
  if (!dbgActive) {
    if (level != LOW) return;
    dbgActive = true;
    dbgStart = time;
    dbgCount = 0;
    dbgDropped = 0;
    dbgNotesLen = 0;
    dbgNotes[0] = '\0';
  }
  if (dbgCount < DEBUG_MAX_EDGES) {
    dbgTime[dbgCount] = time - dbgStart;
    dbgLevel[dbgCount] = level;
    dbgCount++;
  } else {
    dbgDropped++;
  }
  dbgLast = time;
}

// Lines of up to ~400 characters, so each fits in one 536-byte TCP segment with its signature. Times are ms from the first edge.
void dbgFlush() {
  static char line[520];
  int part = 0;
  int i = 0;
  dbgActive = false;

  snprintf(line, sizeof(line), "debug:%d notes edges=%d dropped=%d %s", part++, dbgCount, dbgDropped, dbgNotes);
  sendDebug(line);

  while (i < dbgCount) {
    int len = snprintf(line, sizeof(line), "debug:%d edges", part++);
    while (i < dbgCount && len < 400) {
      len += snprintf(line + len, sizeof(line) - len, " %lu%c", (unsigned long)dbgTime[i], dbgLevel[i] ? 'H' : 'L');
      i++;
    }
    sendDebug(line);
  }
}
#define DBG_NOTE(...) dbgNote(__VA_ARGS__)
#define DBG_T(t) ((unsigned long)((t) - dbgStart))
#else
#define DBG_NOTE(...)
#endif

void updateSignal() {
  int percent = getWiFiSignalPercent();
  oledSetSignal(percent);
}

// Decode and play the train if it is valid, then wait for the next one
void finishTrain() {
  DBG_NOTE("end(b=%d,a=%d,gap=%d) ", beforeGap, afterGap, gapDetected);

  if ((beforeGap > 0 || afterGap > 0) && gapDetected) {
    char letter = 'A' + (2 * afterGap) + (beforeGap > 10); // A plus the offset plus 1 more if pre gap pulses > 10
    letter += (letter > 'H'); // Hax for missing I
    int number = (beforeGap % 10);

    // Output the decoded combo on the screen
    displayCombo(letter, number);

    // Send the combo to the jukebox server
    sendPlay(letter, number);
  }

  appState = STATE_MONITORING;
}

// A debounced change of level, timestamped when the stable level began
void handleTransition(uint32_t time, int level) {
  uint32_t timeSincePulse = time - lastPulseTime;
  lastPulseTime = time;
  pinState = level;

  // The contact being open for long enough ends the train. This is also checked in loop(), but
  // buffered edges can hold the end of one train and the start of the next.
  if (appState == STATE_DECODING && level == LOW && timeSincePulse >= MIN_TRAIN_BOUNDARY_MSEC) {
    DBG_NOTE("silence%lu@%lu ", (unsigned long)timeSincePulse, DBG_T(time));
    finishTrain();
  }

  // Only the start of a pulse (falling edge) counts. timeSincePulse is then how long
  // the pin was HIGH, i.e. the space before this pulse.
  if (level == HIGH) return;

  if (appState == STATE_MONITORING) {
    // A train only starts after a full train boundary of silence. Otherwise this is the middle of
    // one that began while we weren't listening (e.g. connecting to WiFi), so wait for it to end.
    if (timeSincePulse < MIN_TRAIN_BOUNDARY_MSEC) {
      DBG_NOTE("ignored@%lu ", DBG_T(time));
      return;
    }

    DBG_NOTE("start@%lu ", DBG_T(time));

    // Start of a train. We don't count the first pulse as it acts as a "start" signal
    beforeGap = 0;
    afterGap = 0;
    gapDetected = false;
    displaySplitCount(beforeGap, afterGap);
    appState = STATE_DECODING;
    return;
  }

  // Selections made while connecting to WiFi are ignored
  if (appState != STATE_DECODING) return;

  // Detect "the gap" - we don't need to count this as a pulse
  // If we're already after the gap, this also serves to ignore changes that are
  // too long. These seem to have something to do with running out of money
  if (timeSincePulse >= MIN_GAP_LEN_MSEC) {
    DBG_NOTE("gap%lu@%lu ", (unsigned long)timeSincePulse, DBG_T(time));
    gapDetected = true;
    return;
  }

  // Increment the correct counter
  if (gapDetected) {
    afterGap++;
  } else {
    beforeGap++;
  }

  // Update display
  displaySplitCount(beforeGap, afterGap);
}

// Accept the latest raw level if it has held for the debounce time by `time`.
// Signed, because `time` can be older than an edge that has already been read.
void confirmLevel(uint32_t time) {
  if (rawLevel != pinState && (int32_t)(time - rawTime) >= DEBOUNCE_MSEC) {
    handleTransition(rawTime, rawLevel);
  }
}

void handleEdge(uint32_t time, int level) {
#if DEBUG_PULSES
  dbgEdge(time, level);
#endif
  confirmLevel(time);

  // Bounces faster than the ISR can read the pin can repeat a level
  if (level == rawLevel) return;

  rawLevel = level;
  rawTime = time;
}

// Forget everything in flight and start again from the pin's current level
void resyncInput(uint32_t now) {
  rawLevel = pinState = digitalRead(INPUT_PIN);
  rawTime = lastPulseTime = now;
}

void processEdges() {
  // Edges were lost, so the train in progress can't be trusted. Drop it rather than play the wrong track.
  if (edgeOverflow) {
    DBG_NOTE("OVERFLOW ");
    edgeTail = edgeHead;
    edgeOverflow = false;
    resyncInput(millis());
    if (appState == STATE_DECODING) {
      appState = STATE_MONITORING;
    }
    return;
  }

  while (edgeTail != edgeHead) {
    uint16_t i = edgeTail;
    handleEdge(edgeTime[i], edgeLevel[i]);
    edgeTail = (i + 1) & (EDGE_BUFFER_SIZE - 1);
  }
}

void setup() {
  // Set GPIO pin as input
  pinMode(INPUT_PIN, INPUT);
  resyncInput(millis());
  attachInterrupt(digitalPinToInterrupt(INPUT_PIN), onInputEdge, CHANGE);

  // Initialize peripherals
  oledInit();

  // Start WiFi connection
  displayCenteredText("Connecting", "to WiFi...");
  connectWiFiEnterprise();
  stateTimer = millis();
  appState = STATE_CONNECTING;
}

void loop() {
  ArduinoOTA.handle();

  // Read the time before draining, so any edge still to come is no older than now
  uint32_t now = millis();
  processEdges();
  confirmLevel(now);

  switch (appState) {
    case STATE_CONNECTING:
      if (isWiFiConnected()) {
        if (!otaStarted) {
          startOTA();
          otaStarted = true;
        }

        // WiFi just connected — update signal and show IP
        updateSignal();
        lastSignalCheck = now;
        String ip = getIPAddress();
        displayCenteredText("IP Address:", ip.c_str());
        stateTimer = now;
        appState = STATE_SHOW_IP;
      }
      break;

    case STATE_SHOW_IP:
      // After showing the IP for a few seconds, switch to monitoring mode
      if (now - stateTimer >= 2000) {
        appState = STATE_MONITORING;
      }
      break;

    case STATE_MONITORING:
      // Update signal strength every 60 seconds
      if (now - lastSignalCheck >= 60000) {
        lastSignalCheck = now;
        updateSignal();
      }

      // Check if WiFi dropped
      if (!isWiFiConnected()) {
        connectWiFiEnterprise();
        displayCenteredText("Connecting", "to WiFi...");
        stateTimer = now;
        appState = STATE_CONNECTING;
      }
      break;

    case STATE_DECODING:
      // If the contact has been open for > 1 second then we need to handle the train
      if (pinState == HIGH && rawLevel == HIGH && (int32_t)(now - rawTime) >= MIN_TRAIN_BOUNDARY_MSEC) {
        DBG_NOTE("timeout@%lu ", DBG_T(now));
        finishTrain();
      }
      break;
  }

#if DEBUG_PULSES
  if (dbgActive && (int32_t)(now - dbgLast) >= DEBUG_QUIET_MSEC) {
    dbgFlush();
  }
#endif

  yield();
}
