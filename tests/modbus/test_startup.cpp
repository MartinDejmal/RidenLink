#include "PollStartup.h"
#include <cassert>

int main() {
    riden::PollStartup regular;
    for (unsigned t = 0; t < 3250; ++t) assert(!regular.ready(t));
    assert(regular.ready(3250));
    assert(regular.startedMs == 3250 && regular.maxGapMs == 1);
    // Reproduce a scheduler gap during the original first Modbus exchange.
    riden::PollStartup stalled;
    for (unsigned t = 0; t <= 3030; ++t) assert(!stalled.ready(t));
    for (unsigned t = 3925; t < 4175; ++t) assert(!stalled.ready(t));
    assert(stalled.ready(4175));
    assert(stalled.startedMs == 4175 && stalled.maxGapMs == 895);
    assert(stalled.ready(9000) && stalled.ready(1ULL << 32));
    assert(stalled.startedMs == 4175 && stalled.maxGapMs == 895);
    riden::PollStartup busy;
    for (unsigned t = 0; t < 5000; t += 100) assert(!busy.ready(t));
    assert(busy.ready(5000));
    riden::PollStartup delayed;
    assert(!delayed.ready(4100));
    assert(!delayed.ready(4150));
    assert(delayed.ready(9000));
}
