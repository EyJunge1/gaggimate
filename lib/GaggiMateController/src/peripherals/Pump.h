#ifndef PUMP_H
#define PUMP_H
#include <atomic>
#include <mutex>

class Pump {
  public:
    virtual ~Pump() = default;

    virtual void setup() = 0;
    virtual void loop() = 0;
    virtual void setPower(float setpoint) = 0;
    virtual float getPowerTarget() const = 0;

  protected:
    // Serialize the entire control step through output commit. A waiting stop
    // also vetoes ON before it can acquire the lock to clear the demand.
    mutable std::mutex mutex;
    std::atomic<unsigned> stopping{0};
};

#endif // PUMP_H
