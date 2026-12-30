#pragma once
#include <Arduino.h>
struct WiFiStub {
  String macAddress() { return "00:11:22:33:44:55"; }
};
extern WiFiStub WiFi;
