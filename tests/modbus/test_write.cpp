#include "RidenWriteSession.h"
#include <assert.h>
#include <stdio.h>

using namespace riden;

void testFault(SimulatorTransport::WriteFault fault, WriteOutcome outcome, unsigned after = 1) {
    SimulatorTransport sim;
    WriteSession session(sim);
    Snapshot before{}, afterState{};
    assert(session.read(before));
    sim.fault(fault, after);
    assert(session.execute(WriteAction::Set, 10000, 1000, before) == outcome);
    assert(sim.writes() == after);
    assert(session.read(afterState));
    assert(!afterState.outputEnabled);
    if (after == 2) {
        assert(afterState.setVoltageMv == 10000);
        assert(afterState.setCurrentMa == 1500);
    }
}

static SimulatorTransport* clockSimulator;
static uint32_t clockNow;
static uint32_t millisCallback() { return clockNow; }
static void yieldCallback() { clockSimulator->advance(++clockNow); }

void testTransportCallbacks() {
    SimulatorTransport sim;
    clockSimulator = &sim;
    clockNow = UINT32_MAX - 100;
    sim.advance(clockNow);
    WriteSession session(static_cast<Transport&>(sim), millisCallback, yieldCallback);
    Snapshot state{};
    sim.protections(6000, 6000, 0); // disabled OPP
    assert(session.read(state));
    assert(session.execute(WriteAction::Set, 35000, 4500, state) == WriteOutcome::Acknowledged);
    assert(session.read(state) && state.setVoltageMv == 35000 && state.setCurrentMa == 4500);
    assert(session.execute(WriteAction::Set, 60010, 4500, state) == WriteOutcome::Rejected);
    sim.protections(6000, 6000, 1000);
    assert(session.read(state));
    assert(session.execute(WriteAction::Enable, 35000, 4500, state) == WriteOutcome::Rejected);
    assert(sim.writes() == 2);
    sim.protections(6000, 6000, 0);
    assert(session.read(state));
    sim.fault(SimulatorTransport::WriteFault::Late);
    assert(session.execute(WriteAction::Set, 36000, 4500, state) == WriteOutcome::Unknown);
    assert(session.read(state) && state.setVoltageMv == 36000 && sim.writes() == 3);
    Poller poller(sim);
    assert(poller.readyForHandoff(clockNow));
    assert(poller.adopt(state, clockNow, 40));
    assert(poller.hasSnapshot() && poller.sequence() == 1 && poller.snapshotTimeMs() == clockNow);
    assert(poller.diagnostics().successfulCycles == 1 && poller.diagnostics().lastCycleDurationMs == 40);
    assert(!poller.readyForHandoff(clockNow));
    assert(poller.readyForHandoff(clockNow + 5));
}

int main() {
    testTransportCallbacks();
    SimulatorTransport sim;
    WriteSession session(sim);
    Snapshot state{};
    sim.loseStartupProtocolRead();
    assert(!session.read(state));
    assert(session.lastReadError() == Error::Timeout && session.lastFailedRegister() == 512);
    assert(session.read(state));
    assert(!state.outputEnabled && sim.writes() == 0);
    assert(session.execute(WriteAction::Set, 11001, 1000, state) == WriteOutcome::Rejected);
    assert(sim.writes() == 0);
    sim.panel(1200, 1300, false);
    assert(session.execute(WriteAction::Set, 11000, 1000, state) == WriteOutcome::Rejected);
    assert(sim.writes() == 0);
    assert(session.read(state));
    assert(session.execute(WriteAction::Set, 11000, 1100, state) == WriteOutcome::Acknowledged);
    assert(sim.writes() == 2 && session.read(state));
    assert(state.setVoltageMv == 11000 && state.setCurrentMa == 1100 && !state.outputEnabled);
    assert(session.execute(WriteAction::Enable, 11000, 1100, state) == WriteOutcome::Acknowledged);
    assert(session.read(state) && state.outputEnabled);
    assert(session.execute(WriteAction::Set, 9000, 900, state) == WriteOutcome::Rejected);
    assert(session.execute(WriteAction::Disable, 0, 0, state) == WriteOutcome::Acknowledged);
    assert(session.read(state) && !state.outputEnabled && sim.writes() == 4);
    assert(session.execute(WriteAction::Disable, 0, 0, state) == WriteOutcome::Acknowledged);
    assert(sim.writes() == 4);

    SimulatorTransport legacy(1, 7);
    WriteSession legacySession(legacy);
    assert(legacySession.read(state));
    assert(legacySession.execute(WriteAction::Disable, 0, 0, state) == WriteOutcome::Rejected);
    assert(legacy.writes() == 0);

    // Published RD6006 FC06 example, independently checks the echoed frame.
    const uint8_t onExample[] = {1, 6, 0, 0x12, 0, 1, 0xe8, 0x0f};
    SimulatorTransport vectorSim;
    assert(vectorSim.send(onExample, sizeof(onExample)));
    for (uint8_t expectedByte : onExample) assert(vectorSim.receive() == expectedByte);
    assert(vectorSim.receive() == -1);

    // Increasing U while decreasing I writes the decrease first. A rejection
    // of the second command leaves that partial result, with output still OFF.
    SimulatorTransport orderedSim;
    WriteSession ordered(orderedSim);
    assert(ordered.read(state));
    orderedSim.fault(SimulatorTransport::WriteFault::Reject, 2);
    assert(ordered.execute(WriteAction::Set, 20000, 1000, state) == WriteOutcome::Unknown);
    assert(orderedSim.writes() == 2 && ordered.read(state));
    assert(state.setVoltageMv == 12500 && state.setCurrentMa == 1000 && !state.outputEnabled);

    using Fault = SimulatorTransport::WriteFault;
    testFault(Fault::Reject, WriteOutcome::Rejected);
    testFault(Fault::Reject, WriteOutcome::Unknown, 2);
    testFault(Fault::Lost, WriteOutcome::Unknown);
    testFault(Fault::Late, WriteOutcome::Unknown);
    testFault(Fault::WrongEcho, WriteOutcome::Unknown);
    testFault(Fault::Corrupt, WriteOutcome::Unknown);
    testFault(Fault::Ignore, WriteOutcome::Unknown);
    testFault(Fault::Extra, WriteOutcome::Unknown);
    testFault(Fault::Truncated, WriteOutcome::Unknown);
    testFault(Fault::WrongAddress, WriteOutcome::Unknown);
    testFault(Fault::WrongFunction, WriteOutcome::Unknown);
    puts("Riden write transport simulator passed");
}
