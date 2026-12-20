#pragma once
#ifndef RIDEN_WRITE_TEST
#error ControlLab requires the isolated emulator
#endif
// Shared boot self-test for the host and the ESP simulator. Never uses Serial.
#include "ControlController.h"
#include "RidenWriteSession.h"

namespace lab {

using namespace riden;
using namespace riden::control;


class SimulatorPort : public ControlTransport {
public:
    SimulatorTransport sim;
    WriteSession session{sim};
    Snapshot snapshot{};
    uint32_t clock = 0;

    uint32_t nowMs() const override { return clock; }
    bool read(State& state) override {
        ++clock;
        if (!session.read(snapshot)) return false;
        state = State{0, 0, true, snapshot.outputEnabled, snapshot.model,
                      snapshot.protocolVersion, snapshot.protectionState,
                      snapshot.setVoltageMv, snapshot.setCurrentMa,
                      snapshot.ovpMv, snapshot.ocpMa, snapshot.oppMw, snapshot.serial, 0};
        return true;
    }
    Dispatch execute(Action action, uint32_t voltageMv, uint32_t currentMa,
                     const State& before) override {
        if (before.voltageMv != snapshot.setVoltageMv || before.currentMa != snapshot.setCurrentMa)
            return Dispatch::Rejected;
        WriteAction writeAction;
        switch (action) {
        case Action::Set: writeAction = WriteAction::Set; break;
        case Action::Enable: writeAction = WriteAction::Enable; break;
        case Action::Disable: writeAction = WriteAction::Disable; break;
        default: return Dispatch::Rejected;
        }
        switch (session.execute(writeAction, voltageMv, currentMa, snapshot)) {
        case WriteOutcome::Acknowledged: return Dispatch::Acknowledged;
        case WriteOutcome::Rejected: return Dispatch::Rejected;
        default: return Dispatch::Unknown;
        }
    }
};

constexpr uint64_t Epoch = 19;
const ClientIdentity client{1, Role::Write, true};
const Limits simulatedLoad{};

inline Request makeRequest(const ControlController& controller, Action action, uint64_t id) {
    const bool setpoint = action == Action::Set || action == Action::Enable;
    return Request{Epoch, id, controller.state().revision, Role::ReadOnly, action,
                   simulatedLoad.loadId, setpoint ? 10000u : 0u, setpoint ? 1000u : 0u,
                   action != Action::Set};
}

inline bool run() {
    SimulatorPort port;
    ControlController controller(port, Epoch, simulatedLoad);
    if (!(controller.registerClient(client.id, client.role))) return false;
    port.sim.loseStartupProtocolRead();
    if (!(controller.refresh() == Result::Stale)) return false;
    if (!(controller.refresh() == Result::Accepted && port.sim.writes() == 0)) return false;
    if (!(controller.submit(client, makeRequest(controller, Action::Set, 1)) == Result::Accepted)) return false;
    port.sim.fault(SimulatorTransport::WriteFault::Lost, 2);
    if (!(controller.process() == Result::Uncertain && port.sim.writes() == 2)) return false;
    if (!(controller.state().valid && !controller.state().outputEnabled)) return false;
    if (!(controller.submit(client, makeRequest(controller, Action::Enable, 2)) == Result::Uncertain)) return false;
    if (!(controller.process() == Result::NoPending && port.sim.writes() == 2)) return false;
    if (!(controller.refresh() == Result::Accepted)) return false;
    if (!(controller.submit(client, makeRequest(controller, Action::Reconcile, 3)) == Result::Applied)) return false;
    if (!(controller.submit(client, makeRequest(controller, Action::Set, 4)) == Result::Accepted)) return false;
    if (!(controller.process() == Result::Applied)) return false;
    if (!(controller.submit(client, makeRequest(controller, Action::Enable, 5)) == Result::Accepted)) return false;
    if (!(controller.process() == Result::Applied && controller.state().outputEnabled)) return false;
    if (!(controller.submit(client, makeRequest(controller, Action::Disable, 6)) == Result::Accepted)) return false;
    if (!(controller.process() == Result::Applied && !controller.state().outputEnabled)) return false;
    if (!(controller.submit(client, makeRequest(controller, Action::Set, 7)) == Result::Accepted)) return false;
    const auto writes = port.sim.writes();
    controller.setOtaActive(true);
    if (!(controller.process() == Result::NoPending && port.sim.writes() == writes)) return false;
    return true;
}
} // namespace lab
