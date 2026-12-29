// Host-side test of the pulse decoder in src/main.cpp (interrupt + ring buffer + decode).
// Simulates time in 1ms steps, the wallbox signal on GPIO14, the edge interrupt, and blocking
// display/network calls. Each scenario runs in its own process: ./sim <scenario>, ./sim list
#include <Arduino.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>
#include <algorithm>
#include "captures.h"

void setup();
void loop();
extern volatile bool edgeOverflow;

// ---------- simulated hardware ----------
static uint64_t simTime = 0;       // ms since boot
static uint32_t epochOffset = 0;   // shifts millis() to test 32-bit wrap
static int pinLevel = HIGH;
static void (*isr)() = nullptr;
static bool sawOverflow = false;

struct Edge { uint64_t t; int level; bool glitch; };  // glitch: ISR fires but the pin has already settled back
static std::vector<Edge> wave;
static size_t waveIdx = 0;

unsigned long millis() { return (uint32_t)(simTime + epochOffset); }
int digitalRead(int pin) {
  if (pin != 14) { fprintf(stderr, "digitalRead on wrong pin %d\n", pin); exit(2); }
  return pinLevel;
}
void attachInterrupt(int pin, void (*fn)(), int mode) {
  if (pin != 14 || mode != CHANGE) { fprintf(stderr, "attachInterrupt(%d, mode %d) - expected pin 14, CHANGE\n", pin, mode); exit(2); }
  isr = fn;
}

static void advance(uint64_t ms) {
  for (uint64_t i = 0; i < ms; i++) {
    simTime++;
    while (waveIdx < wave.size() && wave[waveIdx].t <= simTime) {
      const Edge& e = wave[waveIdx++];
      if (!e.glitch) pinLevel = e.level;
      if (isr) isr();
      if (e.glitch && isr) isr();
    }
    if (edgeOverflow) sawOverflow = true;
  }
}

// ---------- simulated peripherals ----------
static uint64_t displayMs = 5, sendMs = 50, firstSendMs = 0;  // firstSendMs: block the first API call only
static uint64_t wifiUpAt = 0, wifiDownFrom = UINT64_MAX, wifiDownTo = 0;
struct Play { std::string code; uint64_t t; };
static std::vector<Play> plays;
static int splitCountCalls = 0;

void connectWiFiEnterprise() {}
bool isWiFiConnected() { return simTime >= wifiUpAt && !(simTime >= wifiDownFrom && simTime < wifiDownTo); }
void displayCenteredText(const char*, const char*) { advance(displayMs); }
void displaySplitCount(int, int) { splitCountCalls++; advance(displayMs); }
void displayCombo(char, int) { advance(displayMs); }
void sendPlay(char letter, int number) {
  char b[4]; snprintf(b, sizeof b, "%c%d", letter, number);
  plays.push_back({b, simTime});
  advance(plays.size() == 1 && firstSendMs ? firstSendMs : sendMs);
}

static std::vector<std::string> debugLines;
void sendDebug(const char* line) { debugLines.push_back(line); advance(20); }  // a reachable server answers quickly

// ---------- signal generation ----------
enum Mode { CAP, CAP_CHATTER, BOUNCE, NOCAP, GLITCH };
struct Timing { int on, off, gap; };
static const Timing NOMINAL{75, 59, 330}, FAST{50, 40, 280}, SLOW{90, 70, 420};

static void add(uint64_t t, int level, bool glitch = false) { wave.push_back({t, level, glitch}); }

// One contact closure of `on` ms starting at c, as it appears on the GPIO pin
static void pulse(uint64_t c, int on, Mode m) {
  uint64_t e = c + on;
  switch (m) {
    case CAP:          add(c + 1, LOW); add(e + 14, HIGH); break;                       // 1uF: fast fall, ~14ms rise
    case CAP_CHATTER:  add(c + 1, LOW); add(e + 12, HIGH); add(e + 13, LOW); add(e + 14, HIGH); break; // slow rise through the threshold
    case BOUNCE:       add(c, LOW); add(c + 1, HIGH); add(c + 2, LOW); add(c + 3, HIGH); add(c + 5, LOW);
                       add(e, HIGH); add(e + 2, LOW); add(e + 3, HIGH); break;
    case NOCAP:        add(c, LOW);
                       for (uint64_t z = c + 7; z + 1 < e; z += 10) { add(z, HIGH); add(z + 1, LOW); } // mains zero-crossings
                       add(e, HIGH); break;
    case GLITCH:       add(c + 1, LOW);                                                  // 1uF signal plus an interrupt every 3ms
                       for (uint64_t g = c + 2; g < e + 14; g += 3) add(g, LOW, true);   // that doesn't change the level
                       add(e + 14, HIGH);
                       for (uint64_t g = e + 15; g < e + 14 + 40; g += 3) add(g, HIGH, true);
                       break;
  }
}

// A selection: X pulses, the gap, Y pulses. Returns the time the contact last opened.
// hold: how long the last pulse before the gap stays closed (J selections: ~1420ms), 0 for a normal pulse
static uint64_t selection(uint64_t start, int X, int Y, Mode m, Timing tm, int hold = 0) {
  uint64_t c = start;
  for (int i = 0; i < X; i++) {
    int on = (i == X - 1 && hold) ? hold : tm.on;
    pulse(c, on, m);
    c += on + (i == X - 1 ? tm.gap : tm.off);
  }
  for (int i = 0; i < Y; i++) { pulse(c, tm.on, m); c += tm.on + tm.off; }
  return c - tm.off;
}

// The Pi decoder (pi-seeburg.c) is the reference: pre/post are the pulse counts less one
static std::string reference(int X, int Y) {
  int pre = X - 1, post = Y - 1;
  char L = 'A' + 2 * post + (pre > 10);
  L += (L > 'H');
  char b[4]; snprintf(b, sizeof b, "%c%d", L, pre % 10);
  return b;
}

// Every physical selection: 2..21 pulses before the gap and 1..5 after gives A1..K0
static std::vector<std::pair<int, int>> allSelections() {
  std::vector<std::pair<int, int>> v;
  for (int Y = 1; Y <= 5; Y++) for (int X = 2; X <= 21; X++) v.push_back({X, Y});
  return v;
}

// ---------- running ----------
static void run(uint64_t until) {
  std::stable_sort(wave.begin(), wave.end(), [](const Edge& a, const Edge& b) { return a.t < b.t; });
  setup();
  while (simTime < until) { loop(); advance(1); }
}

static int failures = 0;
static void check(bool ok, const std::string& what) {
  if (!ok) { printf("  FAIL: %s\n", what.c_str()); failures++; }
}
static std::string list(const std::vector<std::string>& v) {
  std::string s; for (auto& x : v) s += x + " "; return s;
}
static std::vector<std::string> played() {
  std::vector<std::string> v; for (auto& p : plays) v.push_back(p.code); return v;
}

// Schedule every selection back to back; `space` is the silence between selections
static std::vector<std::string> scheduleAll(uint64_t start, Mode m, Timing tm, uint64_t space, int hold = 0) {
  std::vector<std::string> expected;
  uint64_t t = start;
  for (auto [X, Y] : allSelections()) {
    t = selection(t, X, Y, m, tm, hold) + space;
    expected.push_back(reference(X, Y));
  }
  return expected;
}

static void expectExactly(const std::vector<std::string>& expected) {
  auto got = played();
  check(got == expected, "played " + std::to_string(got.size()) + " selections, expected " + std::to_string(expected.size()) +
        (got == expected ? "" : "\n    got:      " + list(got) + "\n    expected: " + list(expected)));
}

static void scenarioAll(Mode m, Timing tm, int hold = 0) {
  wifiUpAt = 0;
  auto expected = scheduleAll(3000, m, tm, 1500, hold);
  run(wave.back().t + 5000);
  expectExactly(expected);
}

struct Scenario { const char* name; void (*fn)(); };
static const Scenario scenarios[] = {
  {"mapping", [] {
    // The reference mapping itself: 100 selections, all distinct, exactly A1..K0 without I
    std::set<std::string> codes, want;
    for (auto [X, Y] : allSelections()) codes.insert(reference(X, Y));
    for (char L : std::string("ABCDEFGHJK")) for (int n = 0; n <= 9; n++) want.insert(std::string(1, L) + char('0' + n));
    check(codes == want, "reference mapping does not cover A1..K0 exactly");
  }},
  {"cap", [] { scenarioAll(CAP, NOMINAL); }},
  {"cap-chatter", [] { scenarioAll(CAP_CHATTER, NOMINAL); }},
  {"bounce", [] { scenarioAll(BOUNCE, NOMINAL); }},
  {"no-cap", [] { scenarioAll(NOCAP, NOMINAL); }},
  {"isr-glitches", [] { scenarioAll(GLITCH, NOMINAL); }},
  {"fast-mechanism-no-cap", [] { scenarioAll(NOCAP, FAST); }},
  {"fast-mechanism-cap", [] { scenarioAll(CAP_CHATTER, FAST); }},
  {"slow-mechanism-cap", [] { scenarioAll(CAP, SLOW); }},
  {"slow-mechanism-no-cap", [] { scenarioAll(NOCAP, SLOW); }},
  {"slow-display", [] { displayMs = 40; scenarioAll(NOCAP, NOMINAL); }},
  {"millis-wrap", [] { epochOffset = 0xFFFFFFFFu - 120000; scenarioAll(NOCAP, NOMINAL); }},
  {"next-selection-during-api-call", [] {
    // The API call blocks for 2s; each selection starts 1.3s after the previous one, i.e. mid-call
    sendMs = 2000;
    std::vector<std::string> expected; uint64_t t = 3000;
    for (auto [X, Y] : allSelections()) { t = selection(t, X, Y, CAP, NOMINAL) + 1300; expected.push_back(reference(X, Y)); }
    run(t + 20000);
    expectExactly(expected);
  }},
  {"whole-selections-buffered", [] {
    // An 8s API call: the next few complete selections arrive while it blocks and are decoded from the buffer
    firstSendMs = 8000;
    auto sel = allSelections();
    std::vector<std::string> expected; uint64_t t = 3000;
    for (int i = 0; i < 6; i++) { auto [X, Y] = sel[i * 7]; t = selection(t, X, Y, CAP, NOMINAL) + 1300; expected.push_back(reference(X, Y)); }
    run(t + 20000);
    check(!sawOverflow, "edge buffer overflowed");
    expectExactly(expected);
  }},
  {"buffer-overflow-is-safe", [] {
    // No capacitor and an 8s API call floods the buffer. Lost edges must never play a wrong track,
    // and decoding must recover for a selection made after things settle.
    sendMs = 8000;
    auto sel = allSelections();
    std::vector<std::string> made; uint64_t t = 3000;
    for (int i = 0; i < 8; i++) { auto [X, Y] = sel[i * 11]; t = selection(t, X, Y, NOCAP, NOMINAL) + 1300; made.push_back(reference(X, Y)); }
    t += 30000;
    auto [X, Y] = sel[99]; t = selection(t, X, Y, NOCAP, NOMINAL); made.push_back(reference(X, Y));
    run(t + 20000);
    check(sawOverflow, "test did not overflow the buffer");
    auto got = played();
    size_t j = 0;  // every play must be one of the selections made, in order
    for (auto& g : got) { while (j < made.size() && made[j] != g) j++; check(j < made.size(), "played " + g + ", which was not selected (or out of order)"); if (j < made.size()) j++; }
    check(!got.empty() && got.back() == made.back(), "selection after the overflow was not played: got " + list(got));
  }},
  {"selection-while-connecting-is-ignored", [] {
    // WiFi comes up at 8s, then the IP is shown for 2s. A selection made while connecting and one that
    // starts while the IP is shown are both ignored, even though the second ends after monitoring starts.
    wifiUpAt = 8000;
    selection(1500, 10, 2, NOCAP, NOMINAL);
    uint64_t t = selection(9300, 15, 3, NOCAP, NOMINAL);
    t = selection(t + 1500, 7, 4, NOCAP, NOMINAL);
    run(t + 5000);
    expectExactly({reference(7, 4)});
    check(splitCountCalls == 1 + 6 + 3, "pulse counts were shown " + std::to_string(splitCountCalls) +
          " times, expected 10 (only the train that played)");
  }},
  {"wifi-drop", [] {
    // A selection before the drop plays, one during the reconnect is ignored, one after plays
    wifiUpAt = 0;
    uint64_t t = selection(3000, 5, 1, NOCAP, NOMINAL);
    wifiDownFrom = t + 1500; wifiDownTo = t + 8000;
    selection(t + 2500, 12, 2, NOCAP, NOMINAL);
    t = selection(wifiDownTo + 4000, 20, 5, NOCAP, NOMINAL);
    run(t + 5000);
    expectExactly({reference(5, 1), reference(20, 5)});
  }},
  {"idle-noise", [] {
    // Short spikes and ISR glitches while idle play nothing; a lone long pulse (a train with no gap)
    // plays nothing; real selections either side still decode
    wifiUpAt = 0;
    uint64_t t = selection(3000, 9, 3, NOCAP, NOMINAL) + 2000;
    for (int i = 0; i < 20; i++) { add(t, LOW); add(t + 3, HIGH); add(t + 500, HIGH, true); t += 1700; }
    add(t, LOW); add(t + 60, HIGH); t += 3000;
    t = selection(t, 14, 2, NOCAP, NOMINAL);
    run(t + 5000);
    expectExactly({reference(9, 3), reference(14, 2)});
  }},
  {"overflow-mid-train-never-plays-wrong", [] {
    // A 30s API call. Meanwhile one complete selection (400 edges) and the start of another arrive,
    // overflowing the 512-edge buffer part-way through the second one's post-gap pulses. Neither may
    // play (the second would otherwise decode with too few pulses), and the next selection must.
    wifiUpAt = 0; firstSendMs = 30000;
    uint64_t t = selection(3000, 6, 2, NOCAP, NOMINAL);
    t = selection(t + 1300, 20, 5, NOCAP, NOMINAL);
    t = selection(t + 1500, 3, 5, NOCAP, NOMINAL);
    t = selection(40000, 12, 4, NOCAP, NOMINAL);
    run(t + 5000);
    check(sawOverflow, "test did not overflow the buffer");
    expectExactly({reference(6, 2), reference(12, 4)});
  }},
  {"debug-output", [] {
    // The diagnostics report every raw edge and the decoder's verdict, in lines short
    // enough to arrive in one TCP segment, without disturbing decoding
    wifiUpAt = 0;
    uint64_t t = selection(3000, 21, 5, NOCAP, NOMINAL);
    t = selection(t + 4000, 6, 5, CAP, NOMINAL);
    run(t + 6000);
    expectExactly({reference(21, 5), reference(6, 5)});
#if !DEBUG_PULSES
    check(debugLines.empty(), "debug reports were sent with DEBUG_PULSES off");
    return;
#endif
    int notes = 0, edges = 0; bool shortLines = true;
    for (auto& l : debugLines) {
      if (l.size() > 440) shortLines = false;
      if (l.find(" notes ") != std::string::npos && l.find("end(b=") != std::string::npos) notes++;
      for (size_t p = l.find(' '); p != std::string::npos; p = l.find(' ', p + 1))
        if (p + 1 < l.size() && isdigit((unsigned char)l[p + 1])) edges++;
    }
    size_t expectedEdges = wave.size();
    check(notes == 2, "expected 2 debug reports, got " + std::to_string(notes));
    check((size_t)edges == expectedEdges, "debug listed " + std::to_string(edges) + " edges, " + std::to_string(expectedEdges) + " happened");
    check(shortLines, "a debug line is over 440 characters (one 536-byte TCP segment, less the 65-character signature)");
  }},
  // As captured from J6 on 2026-12-29: the last pulse before the gap is held closed for 1420ms,
  // then the contact opens for a 325ms gap. Applied to every selection, in case others do it too.
  {"held-before-gap-cap", [] { scenarioAll(CAP_CHATTER, Timing{75, 59, 325}, 1420); }},
  {"held-before-gap-no-cap", [] { scenarioAll(NOCAP, Timing{75, 59, 325}, 1420); }},
  {"held-before-gap-up-to-9s", [] {
    // However long the hold, the selection still decodes
    wifiUpAt = 0;
    std::vector<std::string> expected; uint64_t t = 3000;
    for (int hold : {300, 999, 1000, 1001, 2500, 5000, 9000}) {
      t = selection(t, 7, 5, CAP, NOMINAL, hold) + 1500; expected.push_back(reference(7, 5));
    }
    run(t + 5000);
    expectExactly(expected);
  }},
  {"stuck-contact", [] {
    // A contact stuck closed for 15s (mid-selection and from idle) plays nothing; selections afterwards still work
    wifiUpAt = 0;
    uint64_t t = 3000;
    for (int i = 0; i < 4; i++) { pulse(t, 75, NOCAP); t += 134; }
    pulse(t, 15000, NOCAP); t += 15000 + 2000;
    t = selection(t, 9, 2, NOCAP, NOMINAL) + 2000;
    pulse(t, 15000, CAP); t += 15000 + 2000;
    t = selection(t, 16, 4, CAP, NOMINAL);
    run(t + 5000);
    expectExactly({reference(9, 2), reference(16, 4)});
  }},
  {"long-idle", [] {
    // Selections after long silences, including just over 65.536s (where 16-bit time arithmetic wraps)
    wifiUpAt = 0;
    std::vector<std::string> expected; uint64_t t = 3000;
    for (uint64_t idle : {65536ull + 400, 2 * 65536ull + 700, 600000ull, 65536ull + 900}) {
      t = selection(t, 8, 3, NOCAP, NOMINAL) + idle;
      expected.push_back(reference(8, 3));
    }
    t = selection(t, 17, 1, CAP, NOMINAL);
    expected.push_back(reference(17, 1));
    run(t + 5000);
    expectExactly(expected);
  }},
};

// ---------- replays of real selections ----------
static void replay(const Capture& c, uint64_t start) {
  for (int i = 0; i < c.count; i++) add(start + c.time[i], c.level[i] == 'H' ? HIGH : LOW);
}

// The decoder trace from a debug report, without the timing-dependent "timeout@" entry
[[maybe_unused]] static std::string trace(std::string notes) {
  size_t d = notes.find("dropped=");
  if (d != std::string::npos) notes = notes.substr(notes.find(' ', d) + 1);
  size_t p = notes.find("timeout@");
  if (p != std::string::npos) notes.erase(p, notes.find(' ', p) - p + 1);
  while (!notes.empty() && notes.back() == ' ') notes.pop_back();
  return notes;
}

static void replayOne(const Capture& c) {
  // Play the edges back exactly as the board saw them, and decode them the same way
  wifiUpAt = 0;
  replay(c, 3000);
  run(3000 + c.time[c.count - 1] + 6000);
  expectExactly({c.code});
#if DEBUG_PULSES
  std::string got;
  for (auto& l : debugLines) if (l.rfind("debug:0 notes", 0) == 0) got = trace(l);
  if (c.notes) check(got == trace(c.notes), "decoder trace differs from the board's\n    got:   " + got + "\n    board: " + trace(c.notes));
#endif
}

static void replaySequence(uint64_t space) {
  wifiUpAt = 0;
  std::vector<std::string> expected; uint64_t t = 3000;
  for (auto& c : captures) { replay(c, t); t += c.time[c.count - 1] + space; expected.push_back(c.code); }
  run(t + 6000);
  expectExactly(expected);
}

static const Scenario captureScenarios[] = {
  // As performed: each selection about 5s after the previous one ended
  {"captures-in-sequence", [] { replaySequence(5000); }},
  // Each selection starting 1.3s after the previous one ends, while a slow (2s) API call is blocking
  {"captures-during-slow-api", [] { sendMs = 2000; replaySequence(1300); }},
  // Slow display updates on every counted pulse
  {"captures-slow-display", [] { displayMs = 40; replaySequence(1500); }},
};

int main(int argc, char** argv) {
  if (argc != 2) { fprintf(stderr, "usage: sim <scenario>|list\n"); return 2; }
  if (!strcmp(argv[1], "list")) {
    for (auto& s : scenarios) printf("%s\n", s.name);
    for (auto& c : captures) printf("capture-%s\n", c.code);
    for (auto& s : captureScenarios) printf("%s\n", s.name);
    return 0;
  }
  if (!strncmp(argv[1], "capture-", 8)) {
    for (auto& c : captures) {
      if (strcmp(argv[1] + 8, c.code)) continue;
      replayOne(c);
      printf("%-40s %s\n", argv[1], failures ? "FAIL" : "ok");
      return failures ? 1 : 0;
    }
  }
  for (auto& s : captureScenarios) {
    if (strcmp(argv[1], s.name)) continue;
    s.fn();
    printf("%-40s %s\n", s.name, failures ? "FAIL" : "ok");
    return failures ? 1 : 0;
  }
  for (auto& s : scenarios) {
    if (strcmp(argv[1], s.name)) continue;
    s.fn();
    printf("%-40s %s\n", s.name, failures ? "FAIL" : "ok");
    return failures ? 1 : 0;
  }
  fprintf(stderr, "unknown scenario %s\n", argv[1]);
  return 2;
}
