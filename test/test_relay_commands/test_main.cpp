#include <display/plugins/RelayCommands.h>
#include <unity.h>
using Action = RelayCommands::Action;
void setUp() {}
void tearDown() {}
void stopWins() {
    RelayCommands q;
    q.start(0, true);
    auto on = q.take(1);
    q.stop(2, true);
    TEST_ASSERT_FALSE(q.validOn(on, 3));
    auto off = q.take(4);
    TEST_ASSERT_TRUE(off.action == Action::Off);
    q.stop(50, false);
    q.complete(off, true, 600);
    auto next = q.take(601);
    TEST_ASSERT_TRUE(next.action == Action::Off);
    q.complete(next, true, 602);
    TEST_ASSERT_TRUE(q.take(1200).action == Action::Idle);
}
void pulseExpires() {
    RelayCommands q;
    q.stop(0, true);
    q.complete(q.take(1), true, 1200);
    TEST_ASSERT_TRUE(q.take(1700).action == Action::Idle);
    q.stop(2000, true);
    q.complete(q.take(2001), true, 2100);
    TEST_ASSERT_TRUE(q.take(2599).action == Action::Idle);
    TEST_ASSERT_TRUE(q.take(2600).action == Action::On);
}
void retryClosed() {
    RelayCommands q;
    q.stop(0, true);
    q.complete(q.take(0), false, 100);
    TEST_ASSERT_TRUE(q.take(299).action == Action::Idle);
    auto retry = q.take(300);
    TEST_ASSERT_TRUE(retry.action == Action::Off);
    q.complete(retry, true, 400);
    TEST_ASSERT_TRUE(q.take(900).action == Action::Idle);
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(stopWins);
    RUN_TEST(pulseExpires);
    RUN_TEST(retryClosed);
    return UNITY_END();
}
