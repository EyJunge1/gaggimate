#pragma once
#include <cmath>
#include <cstdint>
#include <string>
using String = std::string;
inline uint32_t clockMs;
inline unsigned long millis() { return clockMs; }
#define ESP_LOGW(...)
#define ESP_LOGI(...)
