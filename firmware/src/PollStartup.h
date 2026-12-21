#pragma once
#include <stdint.h>

namespace riden {
// Only before the first poll. Keep serving the network and never hold the
// instrument offline indefinitely, even without Wi-Fi or under heavy HTTP load.
class PollStartup {
 public:
  bool ready(uint64_t uptime) {
    if (startedMs) return true;
    const uint32_t now = static_cast<uint32_t>(uptime);
    if (seen) {
      const uint32_t gap = now - previous;
      if (gap > maxGapMs) maxGapMs = gap;
      if (gap > 50) stableSince = now;
    } else {
      stableSince = now;
      seen = true;
    }
    previous = now;
    // Observe at least one full response budget past the original 3 s guard.
    if (uptime < 5000 && (now < 3250 || now - stableSince < 250)) return false;
    startedMs = now ? now : 1;
    return true;
  }
  uint32_t startedMs = 0;
  uint32_t maxGapMs = 0;
 private:
  bool seen = false;
  uint32_t previous = 0;
  uint32_t stableSince = 0;
};
} // namespace riden
