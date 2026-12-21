#pragma once
#include <vector>
#include <stdint.h>
#include <stddef.h>

constexpr int U_FLASH = 0;
struct FakeUpdate {
    size_t capacity = 0;
    std::vector<uint8_t> bytes;
    unsigned began = 0, aborted = 0, finalized = 0;
    bool signatureValid = true;
    bool isRunning() { return capacity != 0; }
    bool begin(size_t size, int command) {
        if (command != U_FLASH || isRunning()) return false;
        ++began;
        capacity = size;
        bytes.clear();
        return true;
    }
    size_t write(uint8_t* data, size_t count) {
        if (bytes.size() + count > capacity) return 0;
        bytes.insert(bytes.end(), data, data + count);
        return count;
    }
    bool end(bool partial) {
        if (partial || bytes.size() == capacity) ++finalized;
        else ++aborted;
        capacity = 0;
        return partial && signatureValid;
    }
};
extern FakeUpdate Update;
