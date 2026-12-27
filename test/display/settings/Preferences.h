#pragma once
#include <Arduino.h>
struct Preferences {
    bool fail = false, present = false;
    String data;
    std::function<void()> duringWrite;
    bool isKey(const char *) { return present; }
    String getString(const char *, String fallback) { return present ? data : fallback; }
    size_t putString(const char *, const String &value) {
        if (duringWrite)
            duringWrite();
        if (fail)
            return 0;
        data = value;
        present = true;
        return data.size();
    }
#define NUMBER(Type, Name, Width)                                                                                                \
    Type get##Name(const char *, Type v) { return v; }                                                                           \
    size_t put##Name(const char *, Type) { return fail ? 0 : Width; }
    NUMBER(int, Int, 4)
    NUMBER(unsigned long, ULong, 4)
    NUMBER(bool, Bool, 1)
    NUMBER(float, Float, 4)
    NUMBER(double, Double, 8)
#undef NUMBER
};
