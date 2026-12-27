#include <OutputInterlock.h>
#include <thread>
#include <unity.h>
void setUp() {}
void tearDown() {}
void thermal_fault_survives_timeout_and_ping() {
    OutputInterlock gate;
    std::unique_lock<std::mutex> lock(gate.mutex);
    TEST_ASSERT_TRUE(gate.expire(21000));
    std::thread fault([&] {
        std::lock_guard<std::mutex> guard(gate.mutex);
        gate.trip();
    });
    lock.unlock();
    fault.join();
    gate.ping(22000);
    TEST_ASSERT_FALSE(gate.expire(50000));
    gate.ping(50001);
    TEST_ASSERT_FALSE(gate.trip());
    TEST_ASSERT_TRUE(gate.runaway());
    TEST_ASSERT_FALSE(gate.allowed());
}
void timeout_closes_relay_and_model() {
    struct Relay {
        bool state = false;
        void set(bool on) { state = on; }
    } relay;
    struct Model {
        bool state = false;
        void setValveState(bool on) { state = on; }
    } model;
    OutputInterlock gate;
    gate.ping(UINT32_MAX - 999);
    setBrewValve(relay, &model, true);
    TEST_ASSERT_TRUE(relay.state && model.state);
    TEST_ASSERT_FALSE(gate.expire(18999));
    if (gate.expire(19000))
        setBrewValve(relay, &model, false);
    TEST_ASSERT_FALSE(relay.state || model.state);
    TEST_ASSERT_FALSE(gate.expire(19001));
    gate.connected(20002);
    TEST_ASSERT_FALSE(gate.allowed());
    gate.ping(20003);
    TEST_ASSERT_TRUE(gate.allowed());
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(thermal_fault_survives_timeout_and_ping);
    RUN_TEST(timeout_closes_relay_and_model);
    return UNITY_END();
}
