#pragma once
#include <cstring>
enum {
    PCA963X_OK,
    PCA963X_LEDON,
    PCA963X_LEDPWM,
    PCA963X_LEDOFF,
    PCA963X_MODE2_TOTEMPOLE,
    PCA963X_MODE2_NONE,
    PCA963X_MODE1_NONE,
    PCA963X_MODE1_SLEEP
};
struct PCA9634 {
    inline static uint8_t pwm[8];
    inline static int mode;
    PCA9634(int, void *) {}
    bool begin() { return true; }
    int lastError() { return 0; }
    int getMode1() { return 0; }
    void setMode1(int) {}
    int setMode2(int value) {
        mode = value;
        return 0;
    }
    int setLedDriverMode(int, int) { return 0; }
    int setLedDriverModeAll(int) { return 0; }
    int write1(int ch, int value) {
        pwm[ch] = value;
        return 0;
    }
    int writeAll(uint8_t *values) {
        memcpy(pwm, values, sizeof pwm);
        return 0;
    }
};
