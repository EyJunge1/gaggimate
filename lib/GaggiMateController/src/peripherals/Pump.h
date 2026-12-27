#ifndef PUMP_H
#define PUMP_H

class Pump {
  public:
    virtual ~Pump() = default;

    virtual void setup() = 0;
    virtual void loop() = 0;
    virtual void setPower(float setpoint) = 0;
    virtual float *getPumpPowerPtr() = 0; // For external pump control
    virtual float getPowerTarget() const { return 0.0f; }
};

#endif // PUMP_H
