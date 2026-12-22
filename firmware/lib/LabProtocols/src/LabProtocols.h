#pragma once

#include <stddef.h>
#include <stdint.h>
#include "RidenModbus.h"

namespace lab {

struct Cache {
    riden::Snapshot snapshot;
    bool fastFresh, settingsFresh, slowFresh;
    const char* version;
};

struct Response {
    uint8_t bytes[260];
    size_t size;
    // Set on the byte completing a rejected command, even when no reply is sent.
    bool error, stale;
};

enum class FeedResult { Pending, Reply, Close };

// One instance per client. No socket, UART, mutable device or clock access.
class ScpiSession {
public:
    FeedResult push(uint8_t byte, const Cache& cache, Response& response);
    bool pending() const { return length_ != 0; }
    void reset();
private:
    FeedResult execute(const Cache& cache, Response& response);
    void queue(int16_t code);
    int16_t pop();
    char line_[129]{};
    size_t length_ = 0;
    int16_t errors_[8]{};
    size_t errorHead_ = 0, errorCount_ = 0;
};

class ModbusSession {
public:
    explicit ModbusSession(uint8_t unit = 1) : unit_(unit) {}
    FeedResult push(uint8_t byte, const Cache& cache, Response& response);
    bool pending() const { return length_ != 0; }
    void reset() { length_ = 0; expected_ = 0; }
private:
    FeedResult execute(const Cache& cache, Response& response);
    uint8_t unit_;
    uint8_t frame_[260]{};
    size_t length_ = 0, expected_ = 0;
};

} // namespace lab
