#!/usr/bin/env bash
set -euo pipefail
build=.pio/profile-test
mkdir -p "$build"
includes=(-Isim/platform -Isim/platform/arduino)
cc "${includes[@]}" -c sim/platform/arduino/stdlib_noniso.c -o "$build/noniso.o"
cc "${includes[@]}" -c sim/platform/noniso_extra.c -o "$build/extra.o"
c++ -std=gnu++17 -DARDUINO=10812 -DGAGGIMATE_SIM "${includes[@]}" -Isrc \
    -I.pio/libdeps/display-sim/ArduinoJson/src scripts/profile_roundtrip.cpp sim/platform/arduino/WString.cpp \
    "$build/noniso.o" "$build/extra.o" -o "$build/roundtrip"
node scripts/test_profiles.cjs
