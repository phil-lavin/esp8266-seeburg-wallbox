#ifndef WIFI_H
#define WIFI_H

#include <ESP8266WiFi.h>

void connectWiFiEnterprise();
bool isWiFiConnected();
String getIPAddress();
int getWiFiSignalPercent();
void startOTA();

#endif
