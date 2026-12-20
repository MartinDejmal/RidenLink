// Host-only RD6006 state machine. Deliberately has no transport.
#include <ControlPolicy.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>

using namespace riden::control;

static const char* label(Result r) {
    switch (r) {
    case Result::Applied: return "applied";
    case Result::Unauthorized: return "unauthorized";
    case Result::Invalid: return "invalid";
    case Result::Stale: return "stale";
    case Result::Conflict: return "conflict";
    case Result::Busy: return "busy";
    case Result::Replay: return "replay";
    case Result::Unsafe: return "unsafe";
    case Result::Unsupported: return "unsupported";
    case Result::Uncertain: return "uncertain";
    case Result::Rejected: return "rejected";
    case Result::NoPending: return "none";
    default: return "pending";
    }
}

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    const auto start = std::chrono::steady_clock::now();
    const uint64_t epoch = std::strtoull(argv[1], nullptr, 10);
    const Limits fixture{1, 12000, 2000, 10000, 10000};
    ControlPolicy policy(epoch, fixture);
    State device{1, 0, true, false, 60062, 8, 0, 3300, 100, 12000, 2000, 10000, 1, 0};
    std::string role, action;
    Request q{};
    uint64_t lastId = 0;
    while (std::cin >> role >> action >> q.epoch >> q.requestId >> q.expectedRevision
           >> q.loadId >> q.voltageMv >> q.currentMa) {
        const auto elapsed = std::chrono::steady_clock::now() - start;
        const uint32_t now = uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
        // Fresh samples keep the same revision unless control values change.
        if (action == "status") {
            ++device.sampleSequence;
            device.sampledAtMs = now;
        }
        const char* outcome = "status";
        if (action != "status") {
            q.role = role == "write" ? Role::Write : Role::ReadOnly;
            if (action == "set") q.action = Action::Set;
            else if (action == "on") q.action = Action::Enable;
            else if (action == "off") q.action = Action::Disable;
            else return 2;
            q.explicitEnable = action != "set";
            Result result = policy.submit(q, device, now);
            if (result != Result::Unauthorized && result != Result::Replay)
                lastId = q.requestId;
            if (result == Result::Accepted) result = policy.dispatch(device, now);
            if (result == Result::Accepted) {
                const State before = device;
                if (q.action == Action::Set) {
                    device.voltageMv = q.voltageMv;
                    device.currentMa = q.currentMa;
                } else {
                    device.outputEnabled = q.action == Action::Enable;
                }
                if (before.voltageMv != device.voltageMv || before.currentMa != device.currentMa ||
                    before.outputEnabled != device.outputEnabled) ++device.revision;
                ++device.sampleSequence;
                device.sampledAtMs = now;
                result = policy.complete(Dispatch::Acknowledged, device, now);
            }
            outcome = label(result);
        }
        const Audit& audit = policy.lastAudit();
        std::cout << "{\"result\":\"" << outcome << "\",\"epoch\":" << epoch
                  << ",\"revision\":" << device.revision << ",\"last_id\":" << lastId
                  << ",\"voltage_mv\":" << device.voltageMv << ",\"current_ma\":" << device.currentMa
                  << ",\"output\":" << (device.outputEnabled ? "true" : "false")
                  << ",\"load_id\":" << fixture.loadId << ",\"max_voltage_mv\":" << fixture.maxVoltageMv
                  << ",\"max_current_ma\":" << fixture.maxCurrentMa << ",\"max_power_mw\":" << fixture.maxPowerMw
                  << ",\"last_request_id\":" << audit.requestId
                  << ",\"last_result\":\"" << label(audit.result) << "\"}" << std::endl;
    }
}
