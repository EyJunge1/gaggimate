#pragma once
#include <cstdint>
#include <vector>
class SoftWire {
  public:
    std::vector<uint8_t> tx;
    int bytes[5] = {0x80, 0x12, 0x30, 0x04, 0x56};
    int shortLength = 0, writes = 0, index = 0;
    bool nack = false, failWrite = false;
    void beginTransmission(uint8_t) { tx.clear(); }
    size_t write(uint8_t byte) {
        tx.push_back(byte);
        return 1;
    }
    int endTransmission(bool = true) {
        if (tx.size() > 1) {
            ++writes;
            if (failWrite)
                return 2;
        }
        return nack ? 2 : 0;
    }
    int requestFrom(uint8_t, uint8_t count) {
        index = 0;
        return count - (count == shortLength);
    }
    int read() { return bytes[index++]; }
};
