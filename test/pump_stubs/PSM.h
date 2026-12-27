#pragma once
#include <cstdint>
constexpr int FALLING = 1;
struct PSM {
    PSM(int, int, int, int, int, int) {}
    int cps() { return 50; }
    void setDivider(int) {}
    void set(int value) {
        power = value;
        energized |= value != 0;
    }
    static inline bool energized = false;
    static inline int power = 0;
};
