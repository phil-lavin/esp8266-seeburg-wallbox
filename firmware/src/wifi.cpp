#include "wifi.h"
#include <ESP8266WiFi.h>
#include <ArduinoOTA.h>
#include "oled.h"

extern "C" {
  #include "user_interface.h"
  #include "wpa2_enterprise.h"
}

// WIFI_SSID, WIFI_USER, WIFI_PASSWORD, WIFI_MAC and OTA_PASSWORD come from secrets.ini
static const char* OTA_HOSTNAME = "wallbox";

void connectWiFiEnterprise() {
  wifi_station_disconnect();
  wifi_set_opmode_current(STATION_MODE);
  uint8_t mac[6];
  if (sscanf(WIFI_MAC, "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", &mac[0], &mac[1], &mac[2], &mac[3], &mac[4], &mac[5]) == 6) {
    wifi_set_macaddr(STATION_IF, mac);
  }
  struct station_config wifi_config;
  memset(&wifi_config, 0, sizeof(wifi_config));
  strcpy((char*)wifi_config.ssid, WIFI_SSID);
  wifi_station_set_config_current(&wifi_config);

  wifi_station_clear_cert_key();
  wifi_station_clear_enterprise_ca_cert();
  wifi_station_clear_enterprise_identity();
  wifi_station_clear_enterprise_username();
  wifi_station_clear_enterprise_password();

  wifi_station_set_wpa2_enterprise_auth(1);
  wifi_station_set_enterprise_identity((uint8*)WIFI_USER, strlen(WIFI_USER));
  wifi_station_set_enterprise_username((uint8*)WIFI_USER, strlen(WIFI_USER));
  wifi_station_set_enterprise_password((uint8*)WIFI_PASSWORD, strlen(WIFI_PASSWORD));

  wifi_station_connect();
}

bool isWiFiConnected() {
  return WiFi.status() == WL_CONNECTED;
}

String getIPAddress() {
  return WiFi.localIP().toString();
}

int getWiFiSignalPercent() {
  if (WiFi.status() != WL_CONNECTED) return 0;
  int rssi = WiFi.RSSI();
  // Map RSSI: -90 dBm = 0%, -40 dBm = 100%
  if (rssi <= -90) return 0;
  if (rssi >= -40) return 100;
  return (rssi + 90) * 2;
}

void startOTA() {
  ArduinoOTA.setHostname(OTA_HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([]() { displayCenteredText("Updating", "firmware..."); });
  ArduinoOTA.begin();
}
