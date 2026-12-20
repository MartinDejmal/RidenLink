#pragma once

#include "ControlPolicy.h"

namespace riden {
namespace control {

// Only the limited set/output transport is accessible to this controller.
class ControlTransport {
public:
    virtual ~ControlTransport() = default;
    virtual uint32_t nowMs() const = 0;
    virtual bool read(State& state) = 0;
    virtual Dispatch execute(Action action, uint32_t voltageMv, uint32_t currentMa,
                             const State& before) = 0;
};

// Supplied only by authenticated server-side code, never parsed from a request.
struct ClientIdentity {
    uint64_t id;
    Role role;
    bool authenticated;
};

struct ControllerAudit {
    uint64_t clientId, requestId, epoch, revision;
    Action action;
    Role role;
    Result result;
    uint32_t atMs, loadId, voltageMv, currentMa;
};

using AuditSink = void (*)(const ControllerAudit&);

// Single owner (e.g. ESP loop); transport calls are synchronous and must return
// within bounded time. Never call concurrently from HTTP and OTA handlers.
class ControlController {
public:
    ControlController(ControlTransport& transport, uint64_t epoch, const Limits& limits,
                      AuditSink sink = nullptr);
    bool registerClient(uint64_t id, Role role);
    bool revokeClient(uint64_t id);
    void revokeAll();
    uint64_t lastRequestId(uint64_t clientId) const;
    Result observe(const State& sample);
    Result refresh();
    Result submit(const ClientIdentity& identity, const Request& request);
    Result process();
    void setOtaActive(bool active);
    bool verified() const { return !otaActive_ && state_.valid &&
        transport_.nowMs() - state_.sampledAtMs < FreshnessMs && policy_.verified(); }
    bool pending() const { return policy_.pending(); }
    bool uncertain() const { return policy_.uncertain(); }
    bool otaActive() const { return otaActive_; }
    uint64_t epoch() const { return epoch_; }
    const State& state() const { return state_; }
    const ControllerAudit& lastAudit() const { return lastAudit_; }
    const ControllerAudit& lastCompletionAudit() const { return lastCompletion_; }

private:
    struct Client { uint64_t id, lastRequest; Role role; };
    static constexpr unsigned ClientCapacity = 12;  // 8 keys and 4 web sessions
    Client* findClient(uint64_t id);
    Result record(uint64_t id, const Request& request, Result result, Role role);
    Result finish(Result result);

    ControlTransport& transport_;
    ControlPolicy policy_;
    const uint64_t epoch_;
    AuditSink sink_;
    Client clients_[ClientCapacity];
    State state_;
    uint64_t revision_, sampleSequence_, sequence_, pendingClient_;
    Request pendingRequest_;
    bool otaActive_;
    ControllerAudit lastAudit_, lastCompletion_;
};

} // namespace control
} // namespace riden
