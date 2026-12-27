#!/bin/sh
# Run from the repository root.
set -eu
mkdir -p .pio
cc -c sim/platform/arduino/stdlib_noniso.c -Isim/platform -o .pio/noniso.o
cc -c sim/platform/noniso_extra.c -Isim/platform/arduino -o .pio/extra.o
cc -c lib/OTA/src/semver.c -o .pio/semver.o
c++ -std=c++17 -fsanitize=address,undefined -Itest/ota_common/release -Isim/platform -Isim/platform/arduino -Ilib/OTA/src -Ilib/NanoPbComm/src test/ota_common/release/check.cpp lib/OTA/src/semver_extensions.cpp sim/platform/arduino/WString.cpp .pio/noniso.o .pio/extra.o .pio/semver.o -o .pio/release-check
.pio/release-check
