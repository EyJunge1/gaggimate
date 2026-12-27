#pragma once
#include <cstdint>
constexpr int FALLING = 1;
struct PSM {
    PSM(int, int, int, int, int, int) {}
    int cps() { return 50; }
    void setDivider(int) {}
    void set(int value) { power = value; }
    static inline int power = 0;
};
