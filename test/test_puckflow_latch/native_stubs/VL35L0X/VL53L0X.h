#pragma once
struct VL53L0X {
    enum { RESULT_INTERRUPT_STATUS, RESULT_RANGE_STATUS, SYSTEM_INTERRUPT_CLEAR, IDENTIFICATION_MODEL_ID };
    inline static int range;
    int last_status = 0;
    VL53L0X(void *) {}
    void setAddress(int) {}
    void setTimeout(int) {}
    bool init() { return true; }
    void startContinuous(int) {}
    void softReset() {}
    void writeReg(int, int) {}
    int readReg(int reg) { return reg == IDENTIFICATION_MODEL_ID ? 0xee : 1; }
    int readReg16Bit(int) { return range; }
};
