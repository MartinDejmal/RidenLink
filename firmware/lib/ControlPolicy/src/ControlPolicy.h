#pragma once

#include <stdint.h>

namespace riden {
namespace control {

constexpr uint32_t MaxVoltageMv = 60000;
constexpr uint32_t MaxCurrentMa = 6000;
constexpr uint32_t FreshnessMs = 3000;

enum class Role { ReadOnly, Write };
enum class Action { Set, Enable, Disable, Memory, Reconcile };
enum class Result {
    Accepted, Applied, Unauthorized, Invalid, Stale, Conflict, Busy, Replay,
    Unsafe, Unsupported, Uncertain, Rejected, NoPending
};
enum class Dispatch { Acknowledged, Rejected, Unknown };

// Zero denotes an optional profile limit that is not configured.
struct Limits {
    uint32_t loadId, maxVoltageMv, maxCurrentMa, maxPowerMw, assemblyPowerMw;
};

struct State {
    uint64_t revision;
    uint32_t sampledAtMs;
    bool valid, outputEnabled;
    uint16_t model, protocol;
    uint8_t protectionState;
    uint32_t voltageMv, currentMa, ovpMv, ocpMa, oppMw;
    uint32_t serial;
    uint64_t sampleSequence; // Increases for each independent successful read.
};

// Compares only the values affecting control, independent of sample freshness.
bool sameControlState(const State& a, const State& b);

struct Request {
    uint64_t epoch, requestId, expectedRevision;
    Role role;
    Action action;
    uint32_t loadId, voltageMv, currentMa;
    // Explicit, action-bound confirmation. Required for Enable, Disable, Reconcile.
    bool explicitEnable;
};

struct Audit {
    uint64_t requestId;
    Action action;
    Result result;
    uint32_t atMs;
    Role role;
    uint32_t loadId, voltageMv, currentMa;
    uint64_t epoch, observedRevision;
};

// A single-owner, in-memory command model. No device or network operations.
// The caller supplies authoritative observations, role and a fresh boot epoch.
class ControlPolicy {
public:
    ControlPolicy(uint64_t epoch, const Limits& limits);
    Result submit(const Request& request, const State& observed, uint32_t nowMs);
    Result dispatch(const State& immediatelyBefore, uint32_t nowMs);
    Result complete(Dispatch acknowledgement, const State& observed, uint32_t nowMs);
    Result expire(uint32_t nowMs);
    Result observe(const State& observed, uint32_t nowMs);
    Result cancelQueued(Result reason, uint32_t nowMs);

    bool pending() const { return phase_ != Phase::Idle; }
    const Request& pendingRequest() const { return pending_; }
    const Audit& lastAudit() const { return lastAudit_; }
    const Audit& lastCompletionAudit() const { return lastCompletion_; }
    bool verified() const { return verifiedSet_; }
    void invalidateVerified() { verifiedSet_ = false; }
    bool uncertain() const { return uncertain_; }

private:
    enum class Phase { Idle, Queued, Dispatched };
    Result validate(const Request& request, const State& observed) const;
    Result record(const Request& request, Result result, uint64_t revision, uint32_t nowMs);
    Result finish(Result result, uint64_t revision, uint32_t nowMs);
    Result markUncertain(uint64_t revision, uint32_t nowMs);

    const uint64_t epoch_;
    const Limits limits_;
    Phase phase_;
    uint64_t highestRequestId_, highestRevision_;
    uint32_t submittedAtMs_, dispatchedAtMs_;
    State lastObserved_, before_, verified_, uncertainObservation_;
    bool verifiedSet_, uncertain_, queuedConflict_;
    Request pending_;
    Audit lastAudit_, lastCompletion_;
};

} // namespace control
} // namespace riden
