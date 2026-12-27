#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
using String = std::string;
using std::isfinite;
using std::max;
inline unsigned long clockMs = 10;
inline unsigned long millis() { return clockMs; }
#define ESP_LOGW(...)
