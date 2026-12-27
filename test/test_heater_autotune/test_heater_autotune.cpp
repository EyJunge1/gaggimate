#include <algorithm>
#include <cmath>
#include <thread>
#include <freertos/task.h>
#include <unity.h>

static uint32_t nowMs;
static bool relay, everOn;
static uint32_t firstHigh;
static TaskFunction_t heaterTask;
static TickType_t nextWake;
struct EndOfIteration {};

unsigned long millis() { return nowMs; }
unsigned long micros() { return nowMs * 1000UL; }
static void (*delayHook)();
void delay(uint32_t ms) {
    nowMs += ms;
    if (delayHook)
        delayHook();
}
static void digitalWrite(int channel, bool on) {
    if (channel != 1)
        return;
    if (on && !everOn)
        firstHigh = nowMs;
    relay = on;
    everOn |= on;
}
static void pinMode(int, int) {}
#define OUTPUT 1
#define HIGH 1
#define LOW 0
#define PI 3.14159265358979f
#define ESP_LOGV(...)
#define ESP_LOGI(...)
#define ESP_LOGW(...)
#define ESP_LOGE(...)
template <typename T> static T constrain(T v, T lo, T hi) { return std::clamp(v, lo, hi); }

// Capture the real task and stop at its first scheduler call.
#define xTaskCreate(fn, ...) heaterTask = fn
static void captureWake(TickType_t *base, TickType_t interval) {
    nextWake = *base + interval;
    throw EndOfIteration{};
}
#define xTaskDelayUntil captureWake
#include "Autotune/Autotune.cpp"
#include "SimplePID/SimplePID.cpp"
#include "peripherals/Heater.cpp"
#include "peripherals/HeaterCoordinator.cpp"

struct Sensor : TemperatureSensor {
    uint32_t changeAt = UINT32_MAX;
    float changedValue = 30.0f;
    bool fault = false;
    bool ramp = false;
    int baselineEnd = 4;
    uint32_t readCost = 0;
    void setup() override {}
    Snapshot snapshot() const override {
        const float value = readValue();
        return {value, nowMs, fault && nowMs >= changeAt};
    }
    float readValue() const {
        nowMs += readCost;
        if (ramp) {
            const int sample = nowMs / 999;
            return 30.0f + std::min(changedValue, 4.0f * std::max(0, sample - baselineEnd));
        }
        return nowMs >= changeAt ? changedValue : 30.0f;
    }
};

struct Fixture {
    Sensor sensor;
    int errors = 0, failures = 0, results = 0;
    bool relayAtError = false;
    float kp = 0, ki = 0, kff = -1;
    Heater heater{&sensor, 1,
                  [this] {
                      relayAtError = relay;
                      ++errors;
                  },
                  [this](float p, float i, float, float ff) {
                      kp = p;
                      ki = i;
                      kff = ff;
                      ++results;
                  },
                  [this] { ++failures; }};
    Fixture() { heater.setup(); }
    void runTaskOnce() {
        try {
            heaterTask(&heater);
        } catch (const EndOfIteration &) {
        }
    }
};

void setUp() {
    nowMs = nextWake = 0;
    relay = everOn = false;
}
void tearDown() {}

static void checkAbort(uint32_t at, float value, bool fault, bool expectedHeating) {
    Fixture f;
    f.sensor.changeAt = at;
    f.sensor.changedValue = value;
    f.sensor.fault = fault;
    f.heater.autotune(30, 4, 1000);
    f.heater.loop();
    TEST_ASSERT_EQUAL_UINT32(at, nowMs);
    TEST_ASSERT_EQUAL(expectedHeating, everOn);
    TEST_ASSERT_FALSE(relay);
    TEST_ASSERT_FALSE(f.relayAtError);
    TEST_ASSERT_FALSE(f.heater.isAutotuning());
    TEST_ASSERT_EQUAL_FLOAT(0, f.heater.getDutyCycle());
    TEST_ASSERT_EQUAL(1, f.errors);
    TEST_ASSERT_EQUAL(0, f.results + f.failures);
}

static void test_hot_at_first_power_window() { checkAbort(3 * 999, 126, false, false); }
static void test_hot_during_power_window() { checkAbort(4200, 126, false, true); }
static void test_fault_during_power_window() { checkAbort(4200, 30, true, true); }
static void test_fault_at_entry() { checkAbort(0, 30, true, false); }
static void test_nan_during_power_window() { checkAbort(4200, NAN, false, true); }

static void test_flat_response_preserves_local_pid() {
    Fixture f;
    f.sensor.ramp = true;
    f.sensor.changedValue = 12;
    f.heater.setTunings(10, 0, 0);
    f.heater.autotune(30, 4, 1000);
    f.heater.loop();
    TEST_ASSERT_LESS_THAN_UINT32(30000, nowMs); // Invalid model, not a timeout.
    TEST_ASSERT_EQUAL(1, f.failures);
    TEST_ASSERT_EQUAL(0, f.results + f.errors);
    TEST_ASSERT_FALSE(relay);
    f.heater.setSetpoint(52);
    f.heater.loop();
    delay(1000);
    f.heater.loop();
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, f.heater.getDutyCycle());
}

static void test_valid_ramp_without_wattage() {
    Fixture f;
    f.sensor.ramp = true;
    f.sensor.changedValue = 60;
    f.heater.autotune(30, 4, 0);
    f.heater.loop();
    TEST_ASSERT_EQUAL(1, f.results);
    TEST_ASSERT_EQUAL(0, f.failures + f.errors);
    TEST_ASSERT_GREATER_THAN_FLOAT(0, f.kp);
    TEST_ASSERT_EQUAL_FLOAT(0, f.kff);
    TEST_ASSERT_FALSE(relay);
}

static void test_delay_from_granted_power_step() {
    Fixture f;
    Heater steam(&f.sensor, 2, nullptr, nullptr);
    HeaterCoordinator coordinator(&f.heater, &steam);
    coordinator.configure(true, 400);
    coordinator.request(&steam, true);
    f.sensor.ramp = true;
    f.sensor.changedValue = 60;
    f.sensor.baselineEnd = 5;
    f.heater.autotune(30, 6, 1000);
    f.heater.loop();
    TEST_ASSERT_EQUAL_UINT32(5 * 999 + 400, firstHigh);
    TEST_ASSERT_EQUAL(1, f.results);
    // SIMC: Ki = Kp / (10 L). The first rising sample is at 6 * 999 ms.
    TEST_ASSERT_FLOAT_WITHIN(0.002f, 0.599f, f.kp / (10 * f.ki));
}

static void test_power_handover_across_clock_wrap() {
    const uint32_t start = UINT32_MAX - 3100;
    nowMs = start;
    Fixture f;
    Heater steam(&f.sensor, 2, nullptr, nullptr);
    HeaterCoordinator coordinator(&f.heater, &steam);
    coordinator.configure(true, 400);
    coordinator.request(&steam, true);
    f.heater.autotune(30, 4, 1000);
    f.heater.loop();
    TEST_ASSERT_EQUAL_UINT32(3 * 999 + 400, firstHigh - start);
    TEST_ASSERT_EQUAL(1, f.failures);
    TEST_ASSERT_FALSE(relay);
    TEST_ASSERT_GREATER_THAN_UINT32(30000, nowMs - firstHigh);
    TEST_ASSERT_LESS_THAN_UINT32(31000, nowMs - firstHigh);
}

static void test_task_skips_missed_periods_after_timeout() {
    Fixture f;
    f.heater.autotune(120, 4, 0);
    f.runTaskOnce();
    TEST_ASSERT_EQUAL(1, f.failures);
    TEST_ASSERT_GREATER_THAN_UINT32(120000, nowMs);
    TEST_ASSERT_EQUAL_UINT32(nowMs + 10, nextWake);
}

static void test_normal_task_keeps_cadence_across_wrap() {
    Fixture f;
    nowMs = UINT32_MAX - 1;
    f.heater.setSetpoint(40);
    f.sensor.readCost = 3;
    f.runTaskOnce();
    TEST_ASSERT_EQUAL_UINT32(8, nextWake);
}

static void test_duplicate_start_cannot_replace_pending_or_running_tune() {
    Fixture f;
    TEST_ASSERT_TRUE(f.heater.autotune(120, 4, 1000));
    TEST_ASSERT_FALSE(f.heater.autotune(1, 2, 0));
    static std::atomic<bool> start{false}, done{false};
    bool accepted = false;
    delayHook = [] {
        if (nowMs == 5000)
            start = true;
        if (nowMs == 100000)
            while (!done)
                std::this_thread::yield();
    };
    std::thread reconnect([&] {
        while (!start)
            std::this_thread::yield();
        for (int i = 0; i < 10000; ++i)
            accepted |= f.heater.autotune(1, 2, 0);
        done = true;
    });
    f.heater.loop();
    start = true;
    reconnect.join();
    delayHook = nullptr;
    TEST_ASSERT_FALSE(accepted);
    TEST_ASSERT_GREATER_THAN_UINT32(120000, nowMs);
    TEST_ASSERT_EQUAL(1, f.failures);
    f.heater.stop();
    TEST_ASSERT_TRUE(f.heater.autotune(30, 4, 0));
    f.heater.stop();
    f.heater.loop();
    TEST_ASSERT_FALSE(f.heater.isAutotuning());
    TEST_ASSERT_EQUAL(1, f.failures);
}

static void test_gains_during_mode_changes() {
    Fixture f;
    std::atomic<bool> running{true};
    std::thread settings([&] {
        while (running) {
            f.heater.setTunings(20, 1, 2);
            f.heater.setTunings(30, 2, 1);
        }
    });
    for (int i = 0; i < 5000; ++i) {
        f.heater.setSetpoint(0);
        f.heater.loop();
        delay(1000);
        f.heater.setSetpoint(40);
        f.heater.loop();
    }
    running = false;
    settings.join();
    f.heater.setTunings(40, 2, 1);
    f.heater.setTunings(10, 0, 0);
    delay(1000);
    f.heater.loop();
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, f.heater.getDutyCycle());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_duplicate_start_cannot_replace_pending_or_running_tune);
    RUN_TEST(test_gains_during_mode_changes);
    RUN_TEST(test_hot_at_first_power_window);
    RUN_TEST(test_hot_during_power_window);
    RUN_TEST(test_fault_during_power_window);
    RUN_TEST(test_fault_at_entry);
    RUN_TEST(test_nan_during_power_window);
    RUN_TEST(test_flat_response_preserves_local_pid);
    RUN_TEST(test_valid_ramp_without_wattage);
    RUN_TEST(test_delay_from_granted_power_step);
    RUN_TEST(test_power_handover_across_clock_wrap);
    RUN_TEST(test_task_skips_missed_periods_after_timeout);
    RUN_TEST(test_normal_task_keeps_cadence_across_wrap);
    return UNITY_END();
}
