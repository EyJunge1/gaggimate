#pragma once
#include <Arduino.h>
#include <cstdint>
#include <mutex>

constexpr double MAX_SAFE_TEMP = 170.0;

class TemperatureSensor {
  public:
    struct Snapshot {
        float temperature = 0.0f;
        uint32_t lastFreshMs = 0;
        bool error = true;

        float value() const { return error ? 0.0f : temperature; }
    };

    virtual ~TemperatureSensor() = default;
    virtual void setup() = 0;

    virtual Snapshot snapshot() const {
        std::lock_guard<std::mutex> lock(_mutex);
        Snapshot sample = _sample;
        if (_timeoutMs && static_cast<uint32_t>(millis() - sample.lastFreshMs) >= _timeoutMs)
            sample.error = true;
        return sample;
    }

    float read() const { return snapshot().value(); }
    bool isErrorState() const { return snapshot().error; }

  protected:
    // Filter and fault-window state belong to the monitor task. Only publish completed updates.
    void publish(float temperature, uint32_t lastFreshMs, bool fault, uint32_t timeoutMs = 0) {
        std::lock_guard<std::mutex> lock(_mutex);
        _sample = {temperature, lastFreshMs, fault || !(temperature > 0 && temperature <= MAX_SAFE_TEMP)};
        _timeoutMs = timeoutMs;
    }

  private:
    mutable std::mutex _mutex;
    Snapshot _sample;
    uint32_t _timeoutMs = 0;
};
