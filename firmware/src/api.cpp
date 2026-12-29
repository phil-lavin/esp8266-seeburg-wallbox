#include "api.h"
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <Crypto.h>

// API_HOST and JUKEBOX_KEY come from secrets.ini
#define API_PORT 8080
// Long enough to wait out the server finishing the previous play before it sends our nonce
#define API_TIMEOUT_MS 5000

// The server opens each connection with a single-use nonce. Commands are signed with
// HMAC-SHA256(key, nonce + "\n" + command), so only holders of the key can send them and a
// recorded command can't be replayed.
static void sendCommand(const String& command) {
  WiFiClient client;
  client.setTimeout(API_TIMEOUT_MS);

  if (!client.connect(API_HOST, API_PORT)) {
    return;
  }

  String greeting = client.readStringUntil('\n');
  if (!greeting.startsWith("nonce:")) {
    client.stop();
    return;
  }

  String mac = experimental::crypto::SHA256::hmac(greeting.substring(6) + "\n" + command, JUKEBOX_KEY, strlen(JUKEBOX_KEY), 32);

  // One write, so the line arrives in one piece
  client.print(command + " " + mac + "\n");

  client.stop();
}

void sendPlay(char letter, int number) {
  char cmd[16];
  snprintf(cmd, sizeof(cmd), "play:%c%d", letter, number);
  sendCommand(cmd);
}

// For DEBUG_PULSES: the jukebox server logs every line it receives, so this lands in its journal
void sendDebug(const char* line) {
  sendCommand(line);
}
