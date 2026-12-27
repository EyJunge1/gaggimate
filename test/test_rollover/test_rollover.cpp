#include "PingWatchdog.h"
#include "display/core/constants.h"
#include <cstdint>
#include <initializer_list>
#include <unity.h>

// Run the actual relay loop with a 32-bit ESP clock and a single simulated GPIO.
using xTaskHandle = void *;
constexpr int OUTPUT = 1;
constexpr int configMINIMAL_STACK_SIZE = 1;
constexpr int portTICK_PERIOD_MS = 1;
static uint32_t nowMs;
static int pinLevel;
static uint32_t millis() { return nowMs; }
static void pinMode(int, int) {}
static void digitalWrite(int, int level) { pinLevel = level; }
static void xTaskCreate(void (*)(void *), const char *, int, void *, int, xTaskHandle *) {}
static void vTaskDelay(int) {}

#include "peripherals/SimplePump.cpp"

// Supply the base vtable for native RTTI; all exercised methods are SimplePump overrides.
void Pump::setup() {}
void Pump::loop() {}
void Pump::setPower(float) {}
float *Pump::getPumpPowerPtr() { return nullptr; }

void setUp() {}
void tearDown() {}

static void test_watchdog_deadline_and_refresh() {
    for (const uint32_t ping : {0u, UINT32_MAX - 5000u}) {
        TEST_ASSERT_FALSE(pingTimedOut(ping, ping));
        TEST_ASSERT_FALSE(pingTimedOut(ping + 19999u, ping));
        TEST_ASSERT_TRUE(pingTimedOut(ping + 20000u, ping));
        TEST_ASSERT_TRUE(pingTimedOut(ping + 21000u, ping));
        TEST_ASSERT_FALSE(pingTimedOut(ping + 21000u, ping + 18000u));
    }
}

static void test_standby_rollover_disabled_and_boundary() {
    constexpr uint32_t start = UINT32_MAX - 1000u;
    constexpr uint32_t deadline = start + DEFAULT_STANDBY_TIMEOUT_MS;
    TEST_ASSERT_FALSE(standbyTimedOut(start + 1u, start, DEFAULT_STANDBY_TIMEOUT_MS));
    TEST_ASSERT_FALSE(standbyTimedOut(0, start, DEFAULT_STANDBY_TIMEOUT_MS));
    TEST_ASSERT_FALSE(standbyTimedOut(deadline, start, DEFAULT_STANDBY_TIMEOUT_MS));
    TEST_ASSERT_TRUE(standbyTimedOut(deadline + 1u, start, DEFAULT_STANDBY_TIMEOUT_MS));
    TEST_ASSERT_FALSE(standbyTimedOut(deadline + 1u, deadline, DEFAULT_STANDBY_TIMEOUT_MS));
    TEST_ASSERT_FALSE(standbyTimedOut(deadline + 1u, start, 0));
    TEST_ASSERT_FALSE(standbyTimedOut(deadline + 1u, start, -1));
}

static void test_pump_edges_across_wrap() {
    for (const int active : {0, 1}) {
        SimplePump pump(1, active, 1000.0f);
        pump.setup();
        TEST_ASSERT_EQUAL_INT(!active, pinLevel);
        pump.setPower(50.0f);
        nowMs = UINT32_MAX - 249u;
        pump.loop();
        TEST_ASSERT_EQUAL_INT(active, pinLevel);
        nowMs = 0;
        pump.loop();
        TEST_ASSERT_EQUAL_INT(active, pinLevel);
        nowMs = 250;
        pump.loop();
        TEST_ASSERT_EQUAL_INT(active, pinLevel);
        nowMs = 275;
        pump.loop();
        TEST_ASSERT_EQUAL_INT(!active, pinLevel);
        nowMs = 750;
        pump.loop();
        TEST_ASSERT_EQUAL_INT(active, pinLevel);
        pump.setPower(0.0f);
        TEST_ASSERT_EQUAL_INT(!active, pinLevel);
        pump.setPower(100.0f);
        TEST_ASSERT_EQUAL_INT(active, pinLevel);
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_watchdog_deadline_and_refresh);
    RUN_TEST(test_standby_rollover_disabled_and_boundary);
    RUN_TEST(test_pump_edges_across_wrap);
    return UNITY_END();
}
