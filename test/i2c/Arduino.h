#pragma once
#include <cmath>
#include <cstdint>
constexpr int HIGH = 1, LOW = 0, OUTPUT = 1;
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
inline int digitalRead(int) { return HIGH; }
inline uint32_t clockMs;
inline uint32_t millis() { return clockMs; }
inline void delay(uint32_t ms) { clockMs += ms; }
inline void yield() {}
