#include "ControlPolicy.h"

namespace riden {
namespace control {
namespace {

bool allowed(Role role, Action action) {
    return role == Role::Write && (action == Action::Set ||
        action == Action::Enable || action == Action::Disable || action == Action::Reconcile);
}


bool sameDevice(const State& a, const State& b) {
    return a.model == b.model && a.protocol == b.protocol && a.serial == b.serial;
}

bool sameLimits(const State& a, const State& b) {
    return a.ovpMv == b.ovpMv && a.ocpMa == b.ocpMa && a.oppMw == b.oppMw;
}

bool sameSettings(const State& a, const State& b) {
    return a.voltageMv == b.voltageMv && a.currentMa == b.currentMa;
}

// mV * mA has the dimension of microwatts, compared exactly without truncation.
bool withinPower(uint32_t voltageMv, uint32_t currentMa, uint32_t maxPowerMw) {
    return !maxPowerMw || uint64_t(voltageMv) * currentMa <= uint64_t(maxPowerMw) * 1000u;
}

// Timers use uint32_t milliseconds. A difference of half the timer range or
// more is ambiguous (or a backward timestamp) and cannot establish ordering.
bool timeAtOrAfter(uint32_t candidate, uint32_t reference) {
    return candidate - reference < 0x80000000u;
}

bool safeProtections(const State& state) {
    return state.protectionState == 0 && state.ovpMv && state.ocpMa;
}

bool newerSample(const State& candidate, const State& reference) {
    if (candidate.sampleSequence || reference.sampleSequence)
        return candidate.sampleSequence > reference.sampleSequence;
    return candidate.revision > reference.revision ||
           (candidate.revision == reference.revision &&
            candidate.sampledAtMs != reference.sampledAtMs &&
            timeAtOrAfter(candidate.sampledAtMs, reference.sampledAtMs));
}

bool safeSettings(uint32_t voltageMv, uint32_t currentMa, const State& state,
                  const Limits& limits) {
    return voltageMv <= MaxVoltageMv && currentMa <= MaxCurrentMa &&
           (!limits.maxVoltageMv || voltageMv <= limits.maxVoltageMv) &&
           (!limits.maxCurrentMa || currentMa <= limits.maxCurrentMa) &&
           voltageMv <= state.ovpMv && currentMa <= state.ocpMa &&
           withinPower(voltageMv, currentMa, limits.maxPowerMw) &&
           withinPower(voltageMv, currentMa, limits.assemblyPowerMw) &&
           withinPower(voltageMv, currentMa, state.oppMw);
}

} // namespace

bool sameControlState(const State& a, const State& b) {
    return sameDevice(a, b) && sameLimits(a, b) && sameSettings(a, b) &&
           a.outputEnabled == b.outputEnabled && a.protectionState == b.protectionState;
}

ControlPolicy::ControlPolicy(uint64_t epoch, const Limits& limits)
    : epoch_(epoch), limits_(limits), phase_(Phase::Idle), highestRequestId_(0),
      highestRevision_(0), submittedAtMs_(0), dispatchedAtMs_(0),
      lastObserved_{}, before_{},
      verified_{}, uncertainObservation_{}, verifiedSet_(false), uncertain_(false), queuedConflict_(false), pending_{}, lastAudit_{},
      lastCompletion_{} {
    lastAudit_.result = Result::NoPending;
    lastCompletion_.result = Result::NoPending;
}

Result ControlPolicy::observe(const State& state, uint32_t nowMs) {
    if (phase_ == Phase::Queued && (!state.valid || !sameControlState(state, before_)))
        queuedConflict_ = true;
    if (!state.valid || nowMs - state.sampledAtMs >= FreshnessMs || !state.revision) {
        verifiedSet_ = false;
        return Result::Stale;
    }
    if (state.model != 60062 || state.protocol != 8 || !state.serial) {
        verifiedSet_ = false;
        return Result::Unsupported;
    }
    if (highestRevision_ && (!sameDevice(state, lastObserved_) ||
        state.revision < highestRevision_ ||
        !timeAtOrAfter(state.sampledAtMs, lastObserved_.sampledAtMs) ||
        (state.revision == highestRevision_ &&
         !sameControlState(state, lastObserved_)) ||
        (lastObserved_.sampleSequence &&
         (state.sampleSequence < lastObserved_.sampleSequence ||
          (state.sampleSequence == lastObserved_.sampleSequence &&
           (state.revision != highestRevision_ || state.sampledAtMs != lastObserved_.sampledAtMs)))))) {
        verifiedSet_ = false;
        return Result::Conflict;
    }
    if (highestRevision_ && state.sampledAtMs - lastObserved_.sampledAtMs >= FreshnessMs) {
        verifiedSet_ = false;
        if (phase_ == Phase::Queued) queuedConflict_ = true;
    }
    if (verifiedSet_ && !sameControlState(state, verified_)) verifiedSet_ = false;
    highestRevision_ = state.revision;
    lastObserved_ = state;
    return Result::Accepted;
}

Result ControlPolicy::validate(const Request& request, const State& state) const {
    // All output-off commands require explicit permission but do not depend on
    // limits or whether the power supply reports an active protection trip.
    if (request.action == Action::Disable) {
        if (!request.explicitEnable || request.voltageMv || request.currentMa ||
            (request.loadId && request.loadId != limits_.loadId)) return Result::Invalid;
        return Result::Accepted;
    }
    if (request.action == Action::Reconcile) {
        if (!request.explicitEnable || request.voltageMv || request.currentMa ||
            request.loadId != limits_.loadId) return Result::Invalid;
        if (!uncertain_ || !newerSample(state, uncertainObservation_)) return Result::Conflict;
        if (state.outputEnabled || state.protectionState != 0) return Result::Unsafe;
        return Result::Accepted;
    }
    if (uncertain_) return Result::Uncertain;
    if (request.loadId != limits_.loadId) return Result::Unsafe;
    if (request.voltageMv % 10 || (request.action == Action::Set && request.explicitEnable))
        return Result::Invalid;
    if (!safeProtections(state) || state.outputEnabled ||
        !safeSettings(request.voltageMv, request.currentMa, state, limits_)) return Result::Unsafe;
    if (request.action == Action::Enable) {
        if (!request.explicitEnable || !request.voltageMv || !request.currentMa)
            return Result::Invalid;
        if (!verifiedSet_ || !sameControlState(state, verified_) ||
            request.voltageMv != state.voltageMv || request.currentMa != state.currentMa)
            return Result::Conflict;
    }
    return Result::Accepted;
}

Result ControlPolicy::record(const Request& request, Result result, uint64_t revision,
                             uint32_t nowMs) {
    lastAudit_ = Audit{request.requestId, request.action, result, nowMs, request.role,
                       request.loadId, request.voltageMv, request.currentMa,
                       request.epoch, revision};
    return result;
}

Result ControlPolicy::finish(Result result, uint64_t revision, uint32_t nowMs) {
    phase_ = Phase::Idle;
    record(pending_, result, revision, nowMs);
    lastCompletion_ = lastAudit_;
    return result;
}

Result ControlPolicy::markUncertain(uint64_t revision, uint32_t nowMs) {
    uncertain_ = true;
    uncertainObservation_ = lastObserved_;
    verifiedSet_ = false;
    return finish(Result::Uncertain, revision, nowMs);
}

Result ControlPolicy::submit(const Request& request, const State& state, uint32_t nowMs) {
    if (request.action == Action::Memory)
        return record(request, Result::Unsupported, state.revision, nowMs);
    if (!allowed(request.role, request.action))
        return record(request, Result::Unauthorized, state.revision, nowMs);
    if (!epoch_ || request.epoch != epoch_ || !request.requestId ||
        request.requestId <= highestRequestId_)
        return record(request, Result::Replay, state.revision, nowMs);

    // Every authenticated command ID is single-use, including Busy and rejection.
    highestRequestId_ = request.requestId;
    expire(nowMs);
    if (pending()) return record(request, Result::Busy, state.revision, nowMs);
    Result result = observe(state, nowMs);
    if (result != Result::Accepted) return record(request, result, state.revision, nowMs);
    if (request.expectedRevision != state.revision)
        return record(request, Result::Conflict, state.revision, nowMs);
    result = validate(request, state);
    if (result != Result::Accepted) return record(request, result, state.revision, nowMs);

    pending_ = request;
    submittedAtMs_ = nowMs;
    before_ = state;
    if (request.action == Action::Reconcile) {
        uncertain_ = false;
        verifiedSet_ = false;
        return finish(Result::Applied, state.revision, nowMs);
    }
    if (request.action == Action::Disable && !state.outputEnabled) {
        verifiedSet_ = false;
        return finish(Result::Applied, state.revision, nowMs);
    }
    if (request.action == Action::Set || request.action == Action::Disable)
        verifiedSet_ = false;
    queuedConflict_ = false;
    phase_ = Phase::Queued;
    return record(request, Result::Accepted, state.revision, nowMs);
}

Result ControlPolicy::dispatch(const State& state, uint32_t nowMs) {
    if (phase_ == Phase::Idle) return Result::NoPending;
    if (phase_ == Phase::Dispatched) return Result::Busy;
    if (nowMs - submittedAtMs_ >= FreshnessMs)
        return finish(Result::Stale, state.revision, nowMs);
    Result result = observe(state, nowMs);
    if (result != Result::Accepted) return finish(result, state.revision, nowMs);
    if (queuedConflict_ || !sameControlState(state, before_)) {
        verifiedSet_ = false;
        return finish(Result::Conflict, state.revision, nowMs);
    }
    result = validate(pending_, state);
    if (result != Result::Accepted) return finish(result, state.revision, nowMs);
    before_ = state;
    phase_ = Phase::Dispatched;
    dispatchedAtMs_ = nowMs;
    return record(pending_, Result::Accepted, state.revision, nowMs);
}

Result ControlPolicy::complete(Dispatch acknowledgement, const State& state, uint32_t nowMs) {
    if (phase_ != Phase::Dispatched) return Result::NoPending;
    const Result observed = observe(state, nowMs);
    if (acknowledgement == Dispatch::Unknown || observed != Result::Accepted ||
        nowMs - dispatchedAtMs_ >= FreshnessMs ||
        !newerSample(state, before_) ||
        !timeAtOrAfter(state.sampledAtMs, dispatchedAtMs_))
        return markUncertain(state.revision, nowMs);

    if (acknowledgement == Dispatch::Rejected) {
        if (!sameControlState(state, before_)) return markUncertain(state.revision, nowMs);
        return finish(Result::Rejected, state.revision, nowMs);
    }
    if (acknowledgement != Dispatch::Acknowledged || !sameDevice(state, before_) ||
        !sameLimits(state, before_)) return markUncertain(state.revision, nowMs);

    switch (pending_.action) {
    case Action::Set:
        if (state.outputEnabled || state.voltageMv != pending_.voltageMv ||
            state.currentMa != pending_.currentMa ||
            !safeProtections(state) ||
            !safeSettings(state.voltageMv, state.currentMa, state, limits_))
            return markUncertain(state.revision, nowMs);
        verified_ = state;
        verifiedSet_ = true;
        break;
    case Action::Enable:
        if (!state.outputEnabled || !sameSettings(state, before_) ||
            !safeProtections(state) ||
            !safeSettings(state.voltageMv, state.currentMa, state, limits_))
            return markUncertain(state.revision, nowMs);
        verifiedSet_ = false;
        break;
    case Action::Disable:
        if (state.outputEnabled || !sameSettings(state, before_))
            return markUncertain(state.revision, nowMs);
        verifiedSet_ = false;
        break;
    default:
        return markUncertain(state.revision, nowMs);
    }
    return finish(Result::Applied, state.revision, nowMs);
}

Result ControlPolicy::cancelQueued(Result reason, uint32_t nowMs) {
    if (phase_ == Phase::Idle) return Result::NoPending;
    if (phase_ == Phase::Dispatched) return markUncertain(highestRevision_, nowMs);
    return finish(reason, highestRevision_, nowMs);
}

Result ControlPolicy::expire(uint32_t nowMs) {
    if (phase_ == Phase::Idle) return Result::NoPending;
    if (phase_ == Phase::Queued && nowMs - submittedAtMs_ >= FreshnessMs)
        return finish(Result::Stale, highestRevision_, nowMs);
    if (phase_ == Phase::Dispatched && nowMs - dispatchedAtMs_ >= FreshnessMs)
        return markUncertain(highestRevision_, nowMs);
    return Result::Busy;
}

} // namespace control
} // namespace riden
