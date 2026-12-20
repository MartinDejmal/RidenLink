#include "ControlPolicy.h"

#include <assert.h>
#include <stdio.h>

using namespace riden::control;

namespace {

const uint64_t epoch = 41;
const Limits load{9, 12000, 2000, 18000, 18000};

State initial(uint32_t now = 100) {
    return State{1, now, true, false, 60062, 8, 0,
                 1000, 300, 12000, 2000, 18000, 1234, 0};
}

Request command(Action action, uint64_t id, const State& observed,
                Role role = Role::Write) {
    return Request{epoch, id, observed.revision, role, action, load.loadId,
                   action == Action::Set || action == Action::Enable ? 9000u : 0u,
                   action == Action::Set || action == Action::Enable ? 1000u : 0u,
                   action != Action::Set};
}

void next(State& state, uint32_t now) {
    ++state.revision;
    state.sampledAtMs = now;
}

// A fake device changes its memory only after dispatch is permitted.
void applySimulatedCommand(const Request& request, State& device, uint32_t now) {
    if (request.action == Action::Set) {
        device.voltageMv = request.voltageMv;
        device.currentMa = request.currentMa;
    } else if (request.action == Action::Enable) {
        device.outputEnabled = true;
    } else if (request.action == Action::Disable) {
        device.outputEnabled = false;
    } else {
        assert(false);
    }
    next(device, now);
}

void execute(ControlPolicy& policy, const Request& request, State& device, uint32_t now) {
    assert(policy.submit(request, device, now) == Result::Accepted && policy.pending());
    next(device, now + 1);
    assert(policy.dispatch(device, now + 1) == Result::Accepted);
    assert(policy.dispatch(device, now + 1) == Result::Busy);
    applySimulatedCommand(request, device, now + 2);
    assert(policy.complete(Dispatch::Acknowledged, device, now + 2) == Result::Applied);
    assert(!policy.pending() && policy.lastCompletionAudit().requestId == request.requestId);
}

void expectSet(const Limits& caps, State observed, Request req, Result expected) {
    ControlPolicy policy(epoch, caps);
    assert(policy.submit(req, observed, observed.sampledAtMs) == expected);
    assert(policy.pending() == (expected == Result::Accepted));
}

void testPermissionsAndLimits() {
    const State observed = initial();
    Request req = command(Action::Set, 1, observed, Role::ReadOnly);
    expectSet(load, observed, req, Result::Unauthorized);
    req.role = Role::Write;
    expectSet(load, observed, req, Result::Accepted);

    req.voltageMv = 12000;
    req.currentMa = 1500; // 18 W exactly
    expectSet(load, observed, req, Result::Accepted);
    ++req.currentMa;
    expectSet(load, observed, req, Result::Unsafe);
    req.currentMa = 1;
    req.voltageMv = 12010;
    expectSet(load, observed, req, Result::Unsafe);
    req.voltageMv = 1000;
    req.currentMa = 2001;
    expectSet(load, observed, req, Result::Unsafe);
    req.voltageMv = 1001;
    req.currentMa = 100;
    expectSet(load, observed, req, Result::Invalid);

    req.voltageMv = 10000;
    req.currentMa = 1000; // 10 W exactly
    State lowerOpp = observed;
    lowerOpp.oppMw = 10000;
    expectSet(load, lowerOpp, req, Result::Accepted);
    ++req.currentMa;
    expectSet(load, lowerOpp, req, Result::Unsafe);

    req.voltageMv = 1000;
    req.currentMa = 100;
    expectSet(Limits{9, 12000, 2000, 0, 18000}, observed, req, Result::Accepted);
    expectSet(Limits{9, 12000, 2000, 18000, 0}, observed, req, Result::Accepted);
    expectSet(Limits{0, 12000, 2000, 18000, 18000}, observed, req, Result::Unsafe);
    expectSet(Limits{9, 0, 2000, 18000, 18000}, observed, req, Result::Accepted);
    expectSet(Limits{9, 12000, 0, 18000, 18000}, observed, req, Result::Accepted);
    req.loadId = 8;
    expectSet(load, observed, req, Result::Unsafe);
    req.loadId = 9;

    State changed = observed;
    changed.ovpMv = 0;
    expectSet(load, changed, req, Result::Unsafe);
    changed = observed;
    changed.ocpMa = 0;
    expectSet(load, changed, req, Result::Unsafe);
    changed = observed;
    changed.oppMw = 0;
    expectSet(load, changed, req, Result::Accepted);
    changed = observed;
    changed.ovpMv = 12010;
    expectSet(load, changed, req, Result::Accepted);
    changed = observed;
    changed.ocpMa = 2001;
    expectSet(load, changed, req, Result::Accepted);
    changed = observed;
    changed.oppMw = 18001;
    expectSet(load, changed, req, Result::Accepted);
    changed = observed;
    changed.outputEnabled = true;
    expectSet(load, changed, req, Result::Unsafe);
    changed = observed;
    for (uint8_t code = 1; code <= 8; ++code) {
        changed.protectionState = code;
        expectSet(load, changed, req, Result::Unsafe);
    }
    changed = observed;
    changed.protocol = 7; // Missing active protection limits.
    expectSet(load, changed, req, Result::Unsupported);
    changed = observed;
    changed.serial = 0;
    expectSet(load, changed, req, Result::Unsupported);

    State nominal = observed;
    nominal.ovpMv = 61000;
    nominal.ocpMa = 6100;
    nominal.oppMw = 0;
    req.loadId = 0;
    req.voltageMv = 60000;
    req.currentMa = 6000;
    expectSet(Limits{}, nominal, req, Result::Accepted);
    req.voltageMv += 10;
    expectSet(Limits{}, nominal, req, Result::Unsafe);
    req.voltageMv = 60000;
    ++req.currentMa;
    expectSet(Limits{}, nominal, req, Result::Unsafe);
    req.loadId = 9;

    // Independent assembly limits apply even with a higher-rated load.
    const Limits highRated{9, 60000, 6000, 120000, 56000}; // fictitious 56 W assembly cap
    changed = observed;
    changed.ovpMv = 28000;
    changed.ocpMa = 4000;
    changed.oppMw = 56000;
    req.voltageMv = 28000;
    req.currentMa = 2000;
    expectSet(highRated, changed, req, Result::Accepted); // exactly 56 W
    ++req.currentMa;
    expectSet(highRated, changed, req, Result::Unsafe);
    req.currentMa = 4000;
    expectSet(highRated, changed, req, Result::Unsafe); // 112 W is not inferred
    req.currentMa = 1;
    req.voltageMv = 60010;
    changed.ovpMv = 61000;
    expectSet(highRated, changed, req, Result::Unsafe); // nominal U cap
    req.voltageMv = 1000;
    req.currentMa = 6001;
    changed.ocpMa = 6100;
    expectSet(highRated, changed, req, Result::Unsafe); // nominal I cap
    req.currentMa = 1;
    changed.oppMw = 56001;
    expectSet(highRated, changed, req, Result::Accepted); // profile and OPP cap settings independently

    // A missing optional assembly cap still allows a verified Set and Disable.
    const Limits missingAssembly{9, 12000, 2000, 18000, 0};
    ControlPolicy missing(epoch, missingAssembly);
    State powered = observed;
    Request enable = command(Action::Enable, 1, powered);
    assert(missing.submit(enable, powered, 100) == Result::Conflict);
    powered.outputEnabled = true;
    next(powered, 101);
    execute(missing, command(Action::Disable, 2, powered), powered, 101);
    assert(!powered.outputEnabled);

    // No implicit rounding of fractional microwatts. A 1-mW cap is crossed.
    const Limits lowPower{9, 1000, 100, 1, 1};
    changed.ovpMv = 1000;
    changed.ocpMa = 100;
    changed.oppMw = 1;
    req.voltageMv = 10;
    req.currentMa = 100;
    expectSet(lowPower, changed, req, Result::Accepted);
    req.voltageMv = 20;
    req.currentMa = 51;
    expectSet(lowPower, changed, req, Result::Unsafe);
}

void testSequenceAndReplay() {
    ControlPolicy policy(epoch, load);
    State device = initial();
    Request enable = command(Action::Enable, 1, device, Role::Write);
    assert(policy.submit(enable, device, 100) == Result::Conflict);
    Request set = command(Action::Set, 2, device, Role::Write);
    execute(policy, set, device, 101);
    assert(!device.outputEnabled && device.voltageMv == 9000 && device.currentMa == 1000);
    assert(policy.submit(set, device, 104) == Result::Replay);
    enable = command(Action::Enable, 3, device, Role::ReadOnly);
    assert(policy.submit(enable, device, 104) == Result::Unauthorized);
    enable.role = Role::Write;
    enable.explicitEnable = false;
    assert(policy.submit(enable, device, 104) == Result::Invalid);
    enable.requestId = 4;
    enable.explicitEnable = true;
    ++enable.currentMa;
    assert(policy.submit(enable, device, 104) == Result::Conflict);
    enable = command(Action::Enable, 5, device, Role::Write);
    execute(policy, enable, device, 104);
    assert(device.outputEnabled);

    const Request disable = command(Action::Disable, 6, device, Role::Write);
    execute(policy, disable, device, 107);
    assert(!device.outputEnabled);
    assert(policy.submit(command(Action::Enable, 7, device), device, 110) == Result::Conflict);
    assert(policy.submit(command(Action::Disable, 8, device), device, 110) == Result::Applied);
    assert(!policy.pending());
    assert(policy.submit(command(Action::Memory, 9, device), device, 111) == Result::Unsupported);
    assert(policy.complete(Dispatch::Acknowledged, device, 111) == Result::NoPending);
}

void testConcurrencyAndConflict() {
    State device = initial();
    ControlPolicy policy(epoch, load);
    const Request set = command(Action::Set, 1, device);
    assert(policy.submit(set, device, 100) == Result::Accepted);
    Request concurrent = command(Action::Set, 2, device);
    assert(policy.submit(concurrent, device, 101) == Result::Busy);
    assert(policy.lastAudit().requestId == 2 && policy.pendingRequest().requestId == 1);
    assert(policy.complete(Dispatch::Acknowledged, device, 101) == Result::NoPending);
    // A front-panel change after acceptance cancels the queued command.
    device.currentMa = 350;
    next(device, 102);
    assert(policy.dispatch(device, 102) == Result::Conflict);
    assert(!policy.pending() && policy.lastCompletionAudit().requestId == 1);
    assert(policy.lastCompletionAudit().result == Result::Conflict);
    assert(policy.submit(concurrent, device, 103) == Result::Replay);
    // New ID but stale expectedRevision.
    concurrent.requestId = 3;
    assert(policy.submit(concurrent, device, 103) == Result::Conflict);
    concurrent = command(Action::Set, 4, device);
    execute(policy, concurrent, device, 103);
    // A changed OVP after verified Set invalidates permission to enable.
    device.ovpMv -= 10;
    next(device, 106);
    assert(policy.submit(command(Action::Enable, 5, device), device, 106) == Result::Conflict);
    // A contradictory payload under the same observation revision is invalid.
    State contradictory = device;
    ++contradictory.currentMa;
    assert(policy.submit(command(Action::Set, 6, contradictory), contradictory, 106) == Result::Conflict);
    State replacement = device;
    ++replacement.serial;
    next(replacement, 107);
    assert(policy.submit(command(Action::Set, 7, replacement), replacement, 107) == Result::Conflict);
}

void testUncertaintyAndRecovery() {
    State device = initial();
    ControlPolicy policy(epoch, load);
    Request set = command(Action::Set, 1, device);
    assert(policy.submit(set, device, 100) == Result::Accepted);
    assert(policy.dispatch(device, 100) == Result::Accepted);
    applySimulatedCommand(set, device, 101);
    // Even matching readback cannot establish the result of an unknown ACK.
    assert(policy.complete(Dispatch::Unknown, device, 101) == Result::Uncertain);
    assert(policy.uncertain() && !policy.pending());
    assert(policy.submit(set, device, 102) == Result::Replay);
    assert(policy.submit(command(Action::Set, 2, device), device, 102) == Result::Uncertain);
    assert(policy.submit(command(Action::Enable, 3, device), device, 102) == Result::Uncertain);
    assert(policy.submit(command(Action::Reconcile, 4, device), device, 102) == Result::Conflict);
    next(device, 103);
    assert(policy.submit(command(Action::Reconcile, 5, device, Role::ReadOnly), device, 103)
           == Result::Unauthorized);
    assert(policy.submit(command(Action::Reconcile, 5, device), device, 103) == Result::Applied);
    assert(!policy.uncertain());
    assert(policy.submit(command(Action::Enable, 6, device), device, 104) == Result::Conflict);

    set = command(Action::Set, 7, device);
    assert(policy.submit(set, device, 104) == Result::Accepted);
    assert(policy.dispatch(device, 104) == Result::Accepted);
    next(device, 105);
    assert(policy.complete(Dispatch::Rejected, device, 105) == Result::Rejected);
    assert(!policy.uncertain());
    set = command(Action::Set, 8, device);
    assert(policy.submit(set, device, 106) == Result::Accepted);
    assert(policy.dispatch(device, 106) == Result::Accepted);
    applySimulatedCommand(set, device, 107);
    ++device.currentMa; // Partial/contradictory readback.
    assert(policy.complete(Dispatch::Acknowledged, device, 107) == Result::Uncertain);

    // A protective trip and unknown result never stop an explicit off command.
    device.outputEnabled = true;
    device.protectionState = 2;
    next(device, 108);
    const Request disable = command(Action::Disable, 9, device);
    execute(policy, disable, device, 108);
    assert(!device.outputEnabled && policy.uncertain());
    next(device, 111);
    assert(policy.submit(command(Action::Reconcile, 10, device), device, 111) == Result::Unsafe);
    device.protectionState = 0;
    next(device, 112);
    assert(policy.submit(command(Action::Reconcile, 11, device), device, 112) == Result::Applied);
}

void testFreshnessAndRestart() {
    State device = initial(0);
    ControlPolicy model(epoch, load);
    Request set = command(Action::Set, 1, device);
    assert(model.submit(set, device, FreshnessMs) == Result::Stale);
    set.requestId = 2;
    assert(model.submit(set, device, FreshnessMs - 1) == Result::Accepted);
    assert(model.expire(2 * FreshnessMs - 1) == Result::Stale);
    next(device, 6000);
    set = command(Action::Set, 3, device);
    assert(model.submit(set, device, 6000) == Result::Accepted);
    assert(model.dispatch(device, 6000) == Result::Accepted);
    assert(model.expire(9000) == Result::Uncertain);
    assert(model.uncertain() && !model.pending());
    assert(model.complete(Dispatch::Acknowledged, device, 9001) == Result::NoPending);

    // Restart changes epoch, forgets the queue and requires a newly verified Set.
    ControlPolicy restarted(epoch + 1, load);
    assert(!restarted.pending());
    assert(restarted.submit(set, device, 6001) == Result::Replay);
    Request staleEnable = command(Action::Enable, 1, device);
    staleEnable.epoch = epoch + 1;
    assert(restarted.submit(staleEnable, device, 6001) == Result::Conflict);

    State wrapping = initial(UINT32_MAX - 1000);
    ControlPolicy rollover(epoch, load);
    set = command(Action::Set, 1, wrapping);
    assert(rollover.submit(set, wrapping, UINT32_MAX - 5) == Result::Accepted);
    assert(rollover.dispatch(wrapping, 5) == Result::Accepted);
    applySimulatedCommand(set, wrapping, 7);
    assert(rollover.complete(Dispatch::Acknowledged, wrapping, 7) == Result::Applied);

    ControlPolicy lateComplete(epoch, load);
    State clock = initial(0);
    set = command(Action::Set, 1, clock);
    assert(lateComplete.submit(set, clock, 0) == Result::Accepted);
    assert(lateComplete.dispatch(clock, 0) == Result::Accepted);
    applySimulatedCommand(set, clock, 3001);
    assert(lateComplete.complete(Dispatch::Acknowledged, clock, 3001) == Result::Uncertain);
}

void testObservationTimeOrdering() {
    // A higher revision cannot make an earlier timestamp authoritative.
    State device = initial(1000);
    ControlPolicy backward(epoch, load);
    Request set = command(Action::Set, 1, device);
    assert(backward.submit(set, device, 1000) == Result::Accepted);
    next(device, 999);
    assert(backward.dispatch(device, 1001) == Result::Conflict);

    // A fresh revision with matching readback, but sampled before dispatch,
    // cannot confirm a command even if newer than the earlier observation.
    device = initial(1000);
    ControlPolicy oldReply(epoch, load);
    set = command(Action::Set, 1, device);
    assert(oldReply.submit(set, device, 1000) == Result::Accepted);
    assert(oldReply.dispatch(device, 1100) == Result::Accepted);
    applySimulatedCommand(set, device, 1050);
    assert(oldReply.complete(Dispatch::Acknowledged, device, 1101) == Result::Uncertain);
    assert(oldReply.uncertain());

    // The same constraint holds across the millisecond timer wrap.
    device = initial(UINT32_MAX - 10);
    ControlPolicy wrappedOldReply(epoch, load);
    set = command(Action::Set, 1, device);
    assert(wrappedOldReply.submit(set, device, UINT32_MAX - 8) == Result::Accepted);
    assert(wrappedOldReply.dispatch(device, 5) == Result::Accepted);
    applySimulatedCommand(set, device, UINT32_MAX - 1);
    assert(wrappedOldReply.complete(Dispatch::Acknowledged, device, 7) == Result::Uncertain);

    // A genuinely newer revision in the same millisecond is valid: hardware
    // readback and dispatch can have the same timestamp at this resolution.
    device = initial(1000);
    ControlPolicy sameMillisecond(epoch, load);
    set = command(Action::Set, 1, device);
    assert(sameMillisecond.submit(set, device, 1000) == Result::Accepted);
    assert(sameMillisecond.dispatch(device, 1000) == Result::Accepted);
    applySimulatedCommand(set, device, 1000);
    assert(sameMillisecond.complete(Dispatch::Acknowledged, device, 1000) == Result::Applied);
}

} // namespace

int main() {
    testPermissionsAndLimits();
    testSequenceAndReplay();
    testConcurrencyAndConflict();
    testUncertaintyAndRecovery();
    testFreshnessAndRestart();
    testObservationTimeOrdering();
    puts("RD6006 isolated control policy: OK");
}
