#pragma once
#include <cstdint>
#include <mutex>

// The caller holds mutex from clock sampling through the last actuator write.
// Never hold it while notifying or disconnecting a client.
class OutputInterlock {
  public:
    std::mutex mutex;
    void connected(uint32_t now) { lastPing = now; }
    void ping(uint32_t now) {
        lastPing = now;
        timedOut = false;
    }
    bool allowed() const { return !thermalFault && !timedOut; }
    bool runaway() const { return thermalFault; }
    bool trip() {
        if (thermalFault)
            return false;
        thermalFault = true;
        return true;
    }
    bool expire(uint32_t now) {
        // Preserve the original >20 whole seconds threshold across millis wrap.
        if (!allowed() || uint32_t(now - lastPing) < 21000)
            return false;
        timedOut = true;
        return true;
    }

  private:
    uint32_t lastPing = 0;
    bool timedOut = false;
    bool thermalFault = false;
};

template <class Relay, class Model> void setBrewValve(Relay &relay, Model *model, bool open) {
    relay.set(open);
    if (model)
        model->setValveState(open);
}
