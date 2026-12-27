#pragma once
#include <cstdint>

constexpr uint32_t PING_TIMEOUT_MS = 20000;

constexpr bool pingTimedOut(uint32_t now, uint32_t lastPing) { return now - lastPing >= PING_TIMEOUT_MS; }
