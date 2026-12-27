#pragma once
#include <cstdint>
#include <mutex>

// One consumer, multiple event producers. OFF is a barrier, not a replaceable target.
class RelayCommands {
  public:
    enum class Action { Idle, Off, On };
    struct Command {
        Action action;
        uint32_t generation;
    };

    void start(uint32_t now, bool powerOn) {
        std::lock_guard<std::mutex> lock(mutex);
        ++generation;
        restore = false;
        onPending = powerOn;
        requestedAt = now;
    }

    void stop(uint32_t now, bool pulse) {
        std::lock_guard<std::mutex> lock(mutex);
        ++generation;
        offPending = true;
        onPending = false;
        restore = pulse;
        requestedAt = now;
        failures = 0;
    }

    Command take(uint32_t now) {
        std::lock_guard<std::mutex> lock(mutex);
        if (offPending) {
            if (failures && now - failedAt < 200)
                return {Action::Idle, generation};
            offPending = false;
            return {Action::Off, generation};
        }
        if (onPending && now - requestedAt > MaxAge)
            onPending = false;
        if (onPending && (!restore || now - switchedOffAt >= 500)) {
            onPending = false;
            return {Action::On, generation};
        }
        return {Action::Idle, generation};
    }

    bool validOn(Command cmd, uint32_t now) {
        std::lock_guard<std::mutex> lock(mutex);
        return cmd.generation == generation && now - requestedAt <= MaxAge;
    }

    bool isCurrent(Command cmd) {
        std::lock_guard<std::mutex> lock(mutex);
        return cmd.generation == generation;
    }

    void complete(Command cmd, bool ok, uint32_t now) {
        std::lock_guard<std::mutex> lock(mutex);
        if (offPending)
            return; // a newer stop supersedes this result
        if (!ok) {
            // Even a timed-out ON might have reached the relay. Fail closed.
            onPending = restore = false;
            if (cmd.action == Action::On)
                failures = 0;
            failedAt = now;
            offPending = ++failures <= 3;
        } else if (cmd.action == Action::Off) {
            failures = 0;
            if (cmd.generation == generation && restore) {
                switchedOffAt = now;
                onPending = true;
            }
        }
    }

  private:
    static constexpr uint32_t MaxAge = 1500;
    std::mutex mutex;
    bool offPending = false, onPending = false, restore = false;
    uint32_t generation = 0, requestedAt = 0, switchedOffAt = 0, failedAt = 0;
    unsigned failures = 0;
};
