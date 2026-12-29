#include "api.h"
#include <Arduino.h>
#include <ESP8266WiFi.h>

// API_HOST comes from secrets.ini
#define API_PORT 8080
#define API_TIMEOUT_MS 2000

void sendPlay(char letter, int number) {
  WiFiClient client;
  client.setTimeout(API_TIMEOUT_MS);

  if (!client.connect(API_HOST, API_PORT)) {
    return;
  }

  char cmd[16];
  snprintf(cmd, sizeof(cmd), "play:%c%d\n", letter, number);
  client.print(cmd);

  client.stop();
}

// For DEBUG_PULSES: the jukebox server logs every line it receives, so this lands in its journal
void sendDebug(const char* line) {
  WiFiClient client;
  client.setTimeout(API_TIMEOUT_MS);

  if (!client.connect(API_HOST, API_PORT)) {
    return;
  }

  // One write, so the line arrives in one piece
  String out(line);
  out += '\n';
  client.print(out);

  client.stop();
}
