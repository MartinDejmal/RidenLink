#pragma once
#include <stdint.h>
#include <stddef.h>

// A single budget for all parts of one response. Never replay a partial write.
template<class Client, class Now, class Idle>
bool writeReadPart(Client& client, const char* data, size_t length, uint32_t started,
                   Now now, Idle idle) {
  constexpr uint32_t limitMs = 350;
  while (length) {
    const uint32_t spent = now() - started;
    if (spent >= limitMs || !client.connected()) return false;
    const int space = client.availableForWrite();
    if (space <= 0) { idle(); continue; }
    const size_t count = length < size_t(space) ? length : size_t(space);
    const uint32_t remaining = limitMs - spent;
    client.setTimeout(remaining < 40 ? remaining : 40);
    if (client.write(reinterpret_cast<const uint8_t*>(data), count) != count) return false;
    length -= count;
    data += count;
  }
  return true;
}
