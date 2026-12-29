#pragma once
#include <Arduino.h>
void connectWiFiEnterprise();
bool isWiFiConnected();
inline String getIPAddress() { return "192.168.1.50"; }
inline int getWiFiSignalPercent() { return 50; }
inline void startOTA() {}
