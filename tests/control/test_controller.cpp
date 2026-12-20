#include "ControlController.h"
#include <assert.h>
#include <initializer_list>

using namespace riden::control;

namespace {
constexpr uint64_t Epoch = 123;
const Limits load{9, 12000, 2000, 18000, 18000};
const ClientIdentity setter{1, Role::Write, true};
const ClientIdentity output{2, Role::Write, true};
const ClientIdentity admin{3, Role::Write, true};
const ClientIdentity reader{4, Role::ReadOnly, true};

class FakeTransport : public ControlTransport {
public:
    State device{0, 0, true, false, 60062, 8, 0, 1000, 300, 12000, 2000, 18000, 1234, 0};
    uint32_t clock = 100, delay = 0;
    unsigned reads = 0, writes = 0;
    bool failRead = false;
    Dispatch outcome = Dispatch::Acknowledged;

    uint32_t nowMs() const override { return clock; }
    bool read(State& sample) override {
        ++reads;
        ++clock;
        sample = device;
        return !failRead;
    }
    Dispatch execute(Action action, uint32_t voltageMv, uint32_t currentMa,
                     const State& before) override {
        assert(before.voltageMv == device.voltageMv && before.currentMa == device.currentMa);
        ++writes;
        clock += delay;
        if (outcome != Dispatch::Rejected) {
            if (action == Action::Set) {
                device.voltageMv = voltageMv;
                device.currentMa = currentMa;
            } else {
                assert(action == Action::Enable || action == Action::Disable);
                device.outputEnabled = action == Action::Enable;
            }
        }
        return outcome;
    }
};

Request request(Action action, uint64_t id, const ControlController& controller) {
    const bool setpoint = action == Action::Set || action == Action::Enable;
    return Request{Epoch, id, controller.state().revision, Role::Write, action,
                   load.loadId, setpoint ? 9000u : 0u, setpoint ? 1000u : 0u,
                   action != Action::Set};
}

void setup(ControlController& controller) {
    for (const auto& client : {setter, output, admin, reader})
        assert(controller.registerClient(client.id, client.role));
    assert(controller.refresh() == Result::Accepted);
}

void permissionsAndQueue() {
    FakeTransport port;
    ControlController controller(port, Epoch, load);
    setup(controller);
    auto req = request(Action::Set, 1, controller);
    assert(controller.submit(reader, req) == Result::Unauthorized);
    auto insecure = setter;
    insecure.authenticated = false;
    assert(controller.submit(insecure, req) == Result::Unauthorized);
    auto forged = reader;
    forged.role = Role::Write;
    assert(controller.submit(forged, req) == Result::Unauthorized);
    assert(controller.submit(setter, req) == Result::Accepted);
    assert(controller.submit(admin, req) == Result::Busy);
    assert(controller.process() == Result::Applied);
    assert(port.reads == 3 && port.writes == 1);
    assert(controller.lastCompletionAudit().clientId == setter.id);
    assert(controller.lastCompletionAudit().requestId == 1);
    assert(controller.lastCompletionAudit().role == Role::Write);
    assert(controller.submit(admin, req) == Result::Replay);
    assert(controller.submit(setter, req) == Result::Replay);
    req = request(Action::Enable, 1, controller);
    assert(controller.submit(setter, req) == Result::Replay);
    assert(controller.submit(output, req) == Result::Accepted);
    assert(controller.process() == Result::Applied && port.device.outputEnabled);
    assert(controller.submit(output, request(Action::Disable, 2, controller)) == Result::Accepted);
    assert(controller.process() == Result::Applied && !port.device.outputEnabled);
    auto wrongEpoch = request(Action::Set, 8, controller);
    ++wrongEpoch.epoch;
    assert(controller.submit(setter, wrongEpoch) == Result::Replay);
}

void conflictsAndOta() {
    FakeTransport port;
    ControlController controller(port, Epoch, load);
    setup(controller);
    auto req = request(Action::Set, 1, controller);
    assert(controller.submit(admin, req) == Result::Accepted);
    port.device.currentMa += 1;
    assert(controller.process() == Result::Conflict && port.writes == 0);
    req = request(Action::Set, 2, controller);
    assert(controller.submit(admin, req) == Result::Accepted);
    controller.setOtaActive(true);
    assert(!controller.pending() && !controller.state().valid);
    assert(controller.submit(admin, request(Action::Set, 3, controller)) == Result::Busy);
    assert(controller.process() == Result::NoPending && port.writes == 0);
    controller.setOtaActive(false);
    assert(controller.submit(admin, request(Action::Set, 4, controller)) == Result::Stale);
    assert(controller.refresh() == Result::Accepted);
    req = request(Action::Set, 5, controller);
    assert(controller.submit(admin, req) == Result::Accepted);
    port.failRead = true;
    assert(controller.process() == Result::Stale && port.writes == 0);
    port.failRead = false;
    assert(controller.refresh() == Result::Accepted);
    assert(controller.submit(admin, request(Action::Set, 6, controller)) == Result::Accepted);
    ++port.device.currentMa;
    assert(controller.refresh() == Result::Accepted);
    --port.device.currentMa;
    assert(controller.process() == Result::Conflict && port.writes == 0);
}

void stableRevisionAndRevocation() {
    FakeTransport port;
    ControlController controller(port, Epoch, Limits{});
    setup(controller);
    const auto revision = controller.state().revision;
    const auto sequence = controller.state().sampleSequence;
    State sample = port.device;
    sample.sampledAtMs = port.nowMs();
    assert(controller.observe(sample) == Result::Accepted && port.reads == 1);
    assert(controller.state().revision == revision);
    assert(controller.state().sampleSequence > sequence);
    assert(controller.registerClient(admin.id, admin.role));
    auto command = request(Action::Set, 1, controller);
    command.loadId = 0;
    command.voltageMv = port.device.voltageMv;
    command.currentMa = port.device.currentMa;
    assert(controller.submit(admin, command) == Result::Accepted);
    assert(controller.process() == Result::Applied && controller.verified());
    assert(controller.state().revision == revision && port.writes == 1);
    assert(controller.lastRequestId(admin.id) == 1);

    command.requestId = 2;
    command.action = Action::Enable;
    command.explicitEnable = true;
    assert(controller.submit(admin, command) == Result::Accepted);
    assert(controller.revokeClient(admin.id));
    assert(!controller.verified() && !controller.pending());
    assert(controller.lastCompletionAudit().result == Result::Unauthorized);
    assert(controller.process() == Result::NoPending && port.writes == 1);
    assert(controller.submit(admin, command) == Result::Unauthorized);
    assert(controller.registerClient(admin.id, admin.role));

    command.requestId = 3;
    command.action = Action::Set;
    command.explicitEnable = false;
    assert(controller.submit(admin, command) == Result::Accepted);
    controller.revokeAll();
    assert(!controller.pending() && !controller.verified());
    assert(controller.submit(admin, command) == Result::Unauthorized);
}

void uncertainAndRestart() {
    FakeTransport port;
    ControlController controller(port, Epoch, load);
    setup(controller);
    assert(controller.submit(admin, request(Action::Set, 1, controller)) == Result::Accepted);
    port.outcome = Dispatch::Unknown;
    assert(controller.process() == Result::Uncertain && port.writes == 1 && port.reads == 3);
    assert(controller.state().voltageMv == 9000 && controller.uncertain());
    assert(controller.submit(admin, request(Action::Set, 2, controller)) == Result::Uncertain);
    assert(controller.refresh() == Result::Accepted);
    assert(controller.submit(admin, request(Action::Reconcile, 3, controller)) == Result::Applied);
    assert(!controller.uncertain());
    assert(controller.submit(output, request(Action::Enable, 1, controller)) == Result::Conflict);
    port.outcome = Dispatch::Acknowledged;
    assert(controller.submit(admin, request(Action::Set, 4, controller)) == Result::Accepted);
    port.delay = FreshnessMs;
    assert(controller.process() == Result::Uncertain && port.writes == 2);
    ControlController restarted(port, Epoch + 1, load);
    setup(restarted);
    assert(restarted.submit(admin, request(Action::Set, 5, restarted)) == Result::Replay);
    assert(restarted.process() == Result::NoPending && port.writes == 2);
}
}

int main() {
    permissionsAndQueue();
    conflictsAndOta();
    uncertainAndRestart();
    stableRevisionAndRevocation();
}
