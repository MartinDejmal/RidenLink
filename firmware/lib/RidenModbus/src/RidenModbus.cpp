#include "RidenModbus.h"
#include "RidenMemories.h"
#include <initializer_list>

namespace riden {
namespace {

struct Block { uint16_t first, count; };
const Block blocks8[] = {{0, 4}, {512, 2}, {515, 8}, {525, 1}, {527, 2}, {538, 8}};
const Block blocks7[] = {{0, 4}, {512, 2}, {4, 2}, {8, 7}, {16, 3}};
const Block blocksFast[] = {{519, 4}, {525, 1}};
const Block blocksSettings[] = {{516, 3}, {538, 8}};
const Block blocksSlow[] = {{0, 4}, {512, 2}, {515, 1}, {527, 2}};
struct Map { const Block* blocks; size_t count; };
const Map v8{blocks8, sizeof(blocks8)/sizeof(Block)};
const Map v7{blocks7, sizeof(blocks7)/sizeof(Block)};
const Map& mapFor(uint16_t protocol) { return protocol == 7 ? v7 : v8; }
const Map fast{blocksFast, sizeof(blocksFast)/sizeof(Block)};
const Map settings{blocksSettings, sizeof(blocksSettings)/sizeof(Block)};
const Map slow{blocksSlow, sizeof(blocksSlow)/sizeof(Block)};
const Map& mapForGroup(PollGroup group) {
    switch (group) {
    case PollGroup::Settings: return settings;
    case PollGroup::Slow: return slow;
    default: return fast;
    }
}
const uint32_t groupIntervalMs[] = {200, 500, 1000};
const uint32_t groupMaximumAgeMs[] = {500, 1200, 2500};
const uint8_t readFunction = 3;

uint16_t word(const uint8_t* bytes) {
    return static_cast<uint16_t>((uint16_t(bytes[0]) << 8) | bytes[1]);
}

uint32_t pair(const uint16_t* words) {
    return (uint32_t(words[0]) << 16) | words[1];
}

bool powerMw(const uint16_t* words, uint32_t& result) {
    const uint32_t raw = pair(words);
    if (raw > UINT32_MAX / 10u) return false;
    result = raw * 10u;
    return true;
}

} // namespace

bool allowedRead(uint16_t first, uint16_t count) {
    if (first == MemoryFirstRegister && count == MemoryRegisterCount) return true;
    if (first == PanelClockFirstRegister && count == PanelClockRegisterCount) return true;
    if ((first == 590 || first == 720) && count == 1) return true;
    if (first == 660 && count == 2) return true;
    // Preserve the original public single-temperature request.
    if (first == 527 && count == 1) return true;
    for (const Map* map : {&v7, &v8, &fast, &settings, &slow}) {
        for (size_t i = 0; i < map->count; ++i) {
            if (map->blocks[i].first == first && map->blocks[i].count == count) return true;
        }
    }
    return false;
}

uint16_t crc16(const uint8_t* bytes, size_t size) {
    uint16_t crc = 0xffff;
    for (size_t i = 0; i < size; ++i) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xa001u) : (crc >> 1);
        }
    }
    return crc;
}

bool makeReadRequest(uint8_t address, uint16_t first, uint16_t count,
                     uint8_t (&request)[8]) {
    if (address < 1 || address > 247 || !allowedRead(first, count)) return false;
    request[0] = address;
    request[1] = readFunction;
    request[2] = static_cast<uint8_t>(first >> 8);
    request[3] = static_cast<uint8_t>(first);
    request[4] = static_cast<uint8_t>(count >> 8);
    request[5] = static_cast<uint8_t>(count);
    const uint16_t crc = crc16(request, 6);
    request[6] = static_cast<uint8_t>(crc);
    request[7] = static_cast<uint8_t>(crc >> 8);
    return true;
}

Error parseReadResponse(const uint8_t* frame, size_t size, uint8_t address,
                        uint16_t count, uint16_t* words, uint8_t& exceptionCode) {
    exceptionCode = 0;
    if (!frame || !words || !count || count > 125 || size < 5 || size > 255)
        return Error::Length;
    const uint16_t expectedCrc = uint16_t(frame[size - 2]) |
                                 (uint16_t(frame[size - 1]) << 8);
    if (crc16(frame, size - 2) != expectedCrc) return Error::Crc;
    if (frame[0] != address) return Error::Address;
    if (frame[1] == (readFunction | 0x80)) {
        if (size != 5) return Error::Length;
        exceptionCode = frame[2];
        return Error::Exception;
    }
    if (frame[1] != readFunction) return Error::Function;
    if (size != 5u + 2u * count || frame[2] != 2u * count) return Error::Length;
    for (uint16_t i = 0; i < count; ++i) words[i] = word(frame + 3 + 2 * i);
    return Error::None;
}

Poller::Poller(Transport& transport, uint8_t address, uint32_t intervalMs,
               uint32_t timeoutMs, uint32_t quietMs, bool splitRates)
    : transport_(transport), address_(address), intervalMs_(intervalMs),
      timeoutMs_(timeoutMs ? timeoutMs : 1), quietMs_(quietMs ? quietMs : 1),
      snapshot_{}, pending_{}, hasSnapshot_(false), initialized_(false),
      failed_(false), snapshotTimeMs_(0), sequence_(0), lastActivityMs_(0),
      cycleEndMs_(0), requestMs_(0), cycleStartMs_(0), splitRates_(splitRates), diagnostics_{},
      stage_(Stage::Idle),
      lastError_(Error::None), exceptionCode_(0), block_(0), frame_{},
      frameSize_(0) {}

bool Poller::groupFresh(PollGroup group, uint32_t nowMs) const {
    const size_t index = static_cast<size_t>(group);
    const auto& status = groups_[index];
    return status.valid && nowMs - status.timeMs <=
           (splitRatesActive() ? groupMaximumAgeMs[index] : 3000u);
}

bool Poller::controlFresh(uint32_t nowMs) const {
    return hasSnapshot_ && !needFull_ && groupFresh(PollGroup::Fast, nowMs) &&
           groupFresh(PollGroup::Settings, nowMs) && groupFresh(PollGroup::Slow, nowMs);
}

uint16_t Poller::activeFirst() const {
    return (fullCycle_ ? mapFor(pending_.protocolVersion) : mapForGroup(activeGroup_)).blocks[block_].first;
}
uint16_t Poller::activeCount() const {
    return (fullCycle_ ? mapFor(pending_.protocolVersion) : mapForGroup(activeGroup_)).blocks[block_].count;
}
size_t Poller::activeBlockCount() const {
    return (fullCycle_ ? mapFor(pending_.protocolVersion) : mapForGroup(activeGroup_)).count;
}

void Poller::recordGroups(Error error, uint32_t nowMs) {
    for (size_t index = 0; index < PollGroupCount; ++index) {
        if (!fullCycle_ && index != static_cast<size_t>(activeGroup_)) continue;
        auto& group = groups_[index];
        ++group.completedCycles;
        ++group.errorCounts[static_cast<size_t>(error)];
        group.lastError = error;
        group.valid = error == Error::None;
        if (group.valid) {
            group.timeMs = nowMs;
            ++group.sequence;
            ++group.successfulCycles;
        } else {
            ++group.failedCycles;
            if (error == Error::Timeout) ++group.timeoutCount;
        }
    }
}

bool Poller::chooseCycle(uint32_t nowMs) {
    fullCycle_ = !splitRatesActive() || needFull_;
    if (fullCycle_) {
        if (!needFull_ && nowMs - cycleEndMs_ < intervalMs_) return false;
        // Initial or recovery full reads use the existing complete map.
        if (!splitRatesActive() && nowMs - cycleEndMs_ < intervalMs_) return false;
        pending_ = Snapshot{};
        for (size_t i = 0; i < PollGroupCount; ++i) groupLastStart_[i] = nowMs;
        return true;
    }
    bool due = false;
    uint32_t maxOverdue = 0;
    for (size_t index = 0; index < PollGroupCount; ++index) {
        const uint32_t elapsed = nowMs - groupLastStart_[index];
        if (elapsed < groupIntervalMs[index]) continue;
        const uint32_t overdue = elapsed - groupIntervalMs[index];
        if (!due || overdue > maxOverdue) {
            activeGroup_ = static_cast<PollGroup>(index);
            maxOverdue = overdue;
            due = true;
        }
    }
    if (!due) return false;
    groupLastStart_[static_cast<size_t>(activeGroup_)] = nowMs;
    pending_ = snapshot_;
    return true;
}

bool Poller::adopt(const Snapshot& snapshot, uint32_t nowMs, uint32_t readDurationMs) {
    if (busy() || snapshot.model != 60062 ||
        (snapshot.protocolVersion != 7 && snapshot.protocolVersion != 8)) return false;
    snapshot_ = snapshot;
    hasSnapshot_ = true;
    initialized_ = true;
    snapshotTimeMs_ = nowMs;
    ++sequence_;
    detectedModel = snapshot.model;
    detectedFirmware = snapshot.firmwareVersion;
    detectedProtocol = snapshot.protocolVersion;
    cycleStartMs_ = nowMs - readDurationMs;
    cycleEndMs_ = lastActivityMs_ = nowMs;
    fullCycle_ = true;
    needFull_ = false;
    for (size_t i = 0; i < PollGroupCount; ++i) groupLastStart_[i] = nowMs;
    recordCycle(Error::None, nowMs);
    recordGroups(Error::None, nowMs);
    failed_ = false;
    lastError_ = Error::None;
    exceptionCode_ = 0;
    return true;
}

void Poller::recordCycle(Error error, uint32_t nowMs) {
    const uint32_t duration = nowMs - cycleStartMs_;
    diagnostics_.lastCycleDurationMs = duration;
    diagnostics_.lastCycleEndedMs = nowMs;
    if (diagnostics_.completedCycles == 0 || duration < diagnostics_.minCycleDurationMs)
        diagnostics_.minCycleDurationMs = duration;
    if (diagnostics_.completedCycles == 0 || duration > diagnostics_.maxCycleDurationMs)
        diagnostics_.maxCycleDurationMs = duration;
    ++diagnostics_.completedCycles;
    ++diagnostics_.errorCounts[static_cast<size_t>(error)];
    if (error == Error::None) {
        ++diagnostics_.successfulCycles;
    } else {
        ++diagnostics_.failedCycles;
    }
}

void Poller::fail(Error error, uint32_t nowMs, uint8_t exception) {
    failedRegister = activeFirst();
    ++failures;
    diagnostics_.lastFailure = error;
    diagnostics_.lastFailedRegister = failedRegister;
    diagnostics_.lastFailureExceptionCode = exception;
    diagnostics_.lastFailureMs = nowMs;
    recordCycle(error, nowMs);
    recordGroups(error, nowMs);
    if (fullCycle_ || error == Error::UnsupportedDevice) {
        needFull_ = true;
        for (auto& group : groups_) group.valid = false;
    }
    lastError_ = error;
    exceptionCode_ = exception;
    stage_ = Stage::Idle;
    failed_ = true;
    cycleEndMs_ = nowMs;
    lastActivityMs_ = nowMs;
    frameSize_ = 0;
}

void Poller::startRequest(uint32_t nowMs) {
    uint8_t request[8];
    if (!makeReadRequest(address_, activeFirst(), activeCount(), request)) {
        fail(Error::Address, nowMs);
        return;
    }
    if (!transport_.send(request, sizeof(request))) {
        fail(Error::Transport, nowMs);
        return;
    }
    requestMs_ = nowMs;
    frameSize_ = 0;
    stage_ = Stage::Reading;
}

Error Poller::decodeBlock(const uint16_t* words) {
    switch (activeFirst()) {
    case 0:
        detectedModel = words[0];
        detectedFirmware = words[3];
        if (words[0] != 60062 || (!fullCycle_ &&
            (words[0] != snapshot_.model || pair(words + 1) != snapshot_.serial ||
             words[3] != snapshot_.firmwareVersion))) return Error::UnsupportedDevice;
        pending_.model = words[0];
        pending_.serial = pair(words + 1);
        pending_.firmwareVersion = words[3];
        break;
    case 512:
        detectedProtocol = words[1];
        // Both variants must identify as UniSoft. V7 uses only standard measurements.
        if (words[0] != 0x1234 || (words[1] != 7 && words[1] != 8)) return Error::UnsupportedDevice;
        if (!fullCycle_ && words[1] != snapshot_.protocolVersion) return Error::UnsupportedDevice;
        pending_.protocolVersion = words[1];
        break;
    case 4:
        if (words[0] > 1 || words[1] > 32767) return Error::InvalidData;
        pending_.temperatureC = static_cast<int16_t>(words[0] ? -int32_t(words[1]) : words[1]);
        break;
    case 8:
        pending_.setVoltageMv = uint32_t(words[0]) * 10u;
        pending_.setCurrentMa = words[1];
        pending_.outputVoltageMv = uint32_t(words[2]) * 10u;
        pending_.outputCurrentMa = words[3];
        if (!powerMw(words + 4, pending_.outputPowerMw)) return Error::InvalidData;
        pending_.inputVoltageMv = uint32_t(words[6]) * 10u;
        break;
    case 16:
        if (words[0] > 3 || words[1] > 1 || words[2] > 1) return Error::InvalidData;
        pending_.stateRaw = words[0];
        pending_.protectionState = static_cast<uint8_t>(words[0]);
        pending_.constantCurrent = words[1] != 0;
        pending_.outputEnabled = words[2] != 0;
        break;
    case 515:
        if (!fullCycle_ && words[0] != snapshot_.firmwareExtension) return Error::UnsupportedDevice;
        pending_.firmwareExtension = words[0];
        if (!fullCycle_) break;
        pending_.setVoltageMv = uint32_t(words[1]) * 10u;
        pending_.setCurrentMa = words[2];
        pending_.inputVoltageMv = uint32_t(words[3]) * 10u;
        pending_.outputVoltageMv = uint32_t(words[4]) * 10u;
        pending_.outputCurrentMa = words[5];
        if (!powerMw(words + 6, pending_.outputPowerMw)) return Error::InvalidData;
        break;
    case 516:
        pending_.setVoltageMv = uint32_t(words[0]) * 10u;
        pending_.setCurrentMa = words[1];
        pending_.inputVoltageMv = uint32_t(words[2]) * 10u;
        break;
    case 519:
        pending_.outputVoltageMv = uint32_t(words[0]) * 10u;
        pending_.outputCurrentMa = words[1];
        if (!powerMw(words + 2, pending_.outputPowerMw)) return Error::InvalidData;
        break;
    case 525:
        pending_.stateRaw = words[0];
        pending_.protectionState = static_cast<uint8_t>(words[0] & 0x0f);
        pending_.outputEnabled = (words[0] & 0x100u) != 0;
        pending_.constantCurrent = (words[0] & 0x200u) != 0;
        // Preserve the raw state, including any undocumented bits.
        if (pending_.protectionState > 8) return Error::InvalidData;
        break;
    case 527:
        pending_.temperatureC = static_cast<int16_t>(
            words[0] < 0x8000u ? int32_t(words[0]) : int32_t(words[0]) - 65536);
        pending_.externalTemperatureC = static_cast<int16_t>(
            words[1] < 0x8000u ? int32_t(words[1]) : int32_t(words[1]) - 65536);
        pending_.externalTemperatureRead = true;
        pending_.externalTemperatureInRange =
            pending_.externalTemperatureC >= -10 && pending_.externalTemperatureC <= 100;
        break;
    case 538:
        pending_.ovpMv = uint32_t(words[0]) * 10u;
        pending_.ocpMa = words[1];
        if (!powerMw(words + 2, pending_.oppMw)) return Error::InvalidData;
        pending_.orpRaw = words[4];
        pending_.uvpMv = uint32_t(words[5]) * 10u;
        pending_.ucpMa = words[6];
        pending_.ucptRaw = words[7];
        break;
    default:
        return Error::InvalidData;
    }
    return Error::None;
}

void Poller::tick(uint32_t nowMs) {
    if (!initialized_) {
        initialized_ = true;
        lastActivityMs_ = nowMs;
        cycleEndMs_ = nowMs - intervalMs_;
    }

    // Any bytes first observed at or beyond the deadline cannot reliably be
    // attributed to this request. End the attempt before draining those bytes.
    if (stage_ == Stage::Reading && nowMs - requestMs_ >= timeoutMs_) {
        const size_t expected = frameSize_ >= 2 && frame_[1] == (readFunction | 0x80)
            ? 5u : 5u + 2u * activeCount();
        fail(frameSize_ && frameSize_ < expected ? Error::Length : Error::Timeout, nowMs);
    }

    // Bound receive work per tick, including unexpected traffic between requests.
    for (size_t i = 0; i < 64; ++i) {
        int value = transport_.receive();
        if (value < 0) break;
        lastActivityMs_ = nowMs;
        if (stage_ != Stage::Reading) continue;
        if (value > 255 || frameSize_ == sizeof(frame_)) {
            fail(Error::Length, nowMs);
            continue;
        }
        frame_[frameSize_++] = static_cast<uint8_t>(value);
    }

    if (stage_ == Stage::Reading) {
        // Wait for RTU silence to reject extra bytes and never split one frame
        // into a valid prefix plus garbage.
        const bool quiet = nowMs - lastActivityMs_ >= quietMs_;
        if (frameSize_ && quiet) {
            uint16_t words[8] = {};
            uint8_t exception = 0;
            const size_t expected = frameSize_ >= 2 && frame_[1] == (readFunction | 0x80) ? 5u :
                5u + 2u * activeCount();
            Error error;
            if (frameSize_ < expected) {
                error = Error::Length;
            } else {
                error = parseReadResponse(frame_, frameSize_, address_,
                                          activeCount(), words, exception);
            }
            if (error == Error::None) error = decodeBlock(words);
            if (error != Error::None) {
                fail(error, nowMs, exception);
                return;
            }
            if (++block_ == activeBlockCount()) {
                snapshot_ = pending_;
                hasSnapshot_ = true;
                if (fullCycle_ || activeGroup_ == PollGroup::Fast) {
                    snapshotTimeMs_ = nowMs;
                    ++sequence_;
                }
                if (fullCycle_) needFull_ = false;
                recordCycle(Error::None, nowMs);
                recordGroups(Error::None, nowMs);
                stage_ = Stage::Idle;
                cycleEndMs_ = nowMs;
                failed_ = false;
                lastError_ = Error::None;
                exceptionCode_ = 0;
            } else {
                stage_ = Stage::BetweenReads;
            }
            return;
        }
        return;
    }

    if (nowMs - lastActivityMs_ < quietMs_) return;

    if (stage_ == Stage::Idle) {
        // After failure, require at least a full extra response window before
        // transmitting again. Modbus RTU has no transaction identifier.
        if ((failed_ && nowMs - cycleEndMs_ < timeoutMs_) || !chooseCycle(nowMs)) return;
        cycleStartMs_ = nowMs;
        block_ = 0;
    }
    startRequest(nowMs);
}

} // namespace riden
