#ifndef GRINDPROCESS_H
#define GRINDPROCESS_H

#include <algorithm>
#include <display/core/constants.h>
#include <display/core/predictive.h>
#include <display/core/process/Process.h>

class GrindProcess : public Process {
  public:
    ProcessTarget target;
    static constexpr uint32_t MAX_RUNTIME_MS = 300000;  // same ceiling as the timed grind UI
    static constexpr uint32_t SAMPLE_TIMEOUT_MS = 1500; // Bluetooth scale grace period
    bool active = true;
    bool reachedTarget = false;
    uint32_t lastSample;
    int time;
    double grindVolume;
    double grindDelay;
    unsigned long started;
    unsigned long finished{};
    double currentVolume = 0;
    VolumetricRateCalculator volumetricRateCalculator{static_cast<double>(PREDICTIVE_TIME)};

    explicit GrindProcess(ProcessTarget target = ProcessTarget::TIME, int time = 0, double volume = 0, double grindDelay = 0.0)
        : target(target), time(time), grindVolume(volume), grindDelay(grindDelay) {
        started = millis();
        lastSample = started;
    }

    void updateVolume(double volume) override {
        if (!std::isfinite(volume))
            return;
        if (active) {
            const uint32_t now = millis();
            if (target == ProcessTarget::VOLUMETRIC && now - lastSample >= SAMPLE_TIMEOUT_MS) {
                finish(); // a late sample must not revive an expired run
                return;
            }
            lastSample = now;
        }
        currentVolume = volume;
        if (active) { // only store measurements while active
            volumetricRateCalculator.addMeasurement(volume);
        }
    }

    bool isRelayActive() override { return false; }

    bool isAltRelayActive() override { return active; }

    float getPumpValue() override { return 0.f; }

    void finish() {
        if (!active)
            return;
        active = false;
        finished = millis();
    }

    void progress() override {
        if (!active)
            return;
        const uint32_t now = millis();
        const uint32_t elapsed = now - static_cast<uint32_t>(started);
        if (elapsed >= MAX_RUNTIME_MS || (target == ProcessTarget::TIME && (time <= 0 || elapsed >= uint32_t(time)))) {
            finish();
        } else if (target == ProcessTarget::VOLUMETRIC) {
            if (now - lastSample >= SAMPLE_TIMEOUT_MS) {
                finish();
            } else if (currentVolume >= grindVolume ||
                       currentVolume + volumetricRateCalculator.getRate() * grindDelay >= grindVolume) {
                reachedTarget = true;
                finish();
            }
        }
    }

    double getNewDelayTime() {
        if (!reachedTarget)
            return -1;
        double newDelay = grindDelay + volumetricRateCalculator.getOvershootAdjustMillis(grindVolume, currentVolume);
        ESP_LOGI("GrindProcess", "Setting new delay time - Old: %2f, Expected Volume: %f, Actual Volume: %2f, New Delay: %f",
                 grindDelay, grindVolume, currentVolume, newDelay);
        if (newDelay <= 0.0 || newDelay >= PREDICTIVE_TIME) {
            return -1;
        }
        return newDelay;
    }

    bool isActive() override { return active; }

    bool isComplete() override { return !active && (!reachedTarget || millis() - finished > PREDICTIVE_TIME); }

    int getType() override { return MODE_GRIND; }
};

#endif // GRINDPROCESS_H
