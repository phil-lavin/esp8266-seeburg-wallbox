#pragma once
#include <cstdint>
#include <string>
#define HIGH 1
#define LOW 0
#define INPUT 0
#define CHANGE 3
#define IRAM_ATTR
unsigned long millis();
int digitalRead(int pin);
void attachInterrupt(int interrupt, void (*isr)(), int mode);
inline int digitalPinToInterrupt(int pin) { return pin; }
inline void pinMode(int, int) {}
inline void yield() {}
struct String : std::string { String(const char* s = "") : std::string(s) {} };
