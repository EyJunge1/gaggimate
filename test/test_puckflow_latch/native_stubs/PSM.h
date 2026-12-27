#pragma once
struct PSM {
    inline static int output;
    PSM(int, int, int, int, int, int) {}
    void set(int value) { output = value; }
    int cps() { return 50; }
    void setDivider(int) {}
};
