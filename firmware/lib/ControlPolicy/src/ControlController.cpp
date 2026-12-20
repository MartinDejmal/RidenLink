#include "ControlController.h"

namespace riden {
namespace control {

ControlController::ControlController(ControlTransport& transport, uint64_t epoch,
                                     const Limits& limits, AuditSink sink)
    : transport_(transport), policy_(epoch, limits), epoch_(epoch), sink_(sink),
      clients_{}, state_{}, revision_(0), sampleSequence_(0), sequence_(0), pendingClient_(0),
      pendingRequest_{}, otaActive_(false), lastAudit_{}, lastCompletion_{} {
    lastAudit_.result = Result::NoPending;
    lastCompletion_.result = Result::NoPending;
}

ControlController::Client* ControlController::findClient(uint64_t id) {
    if (!id) return nullptr;
    for (auto& client : clients_) if (client.id == id) return &client;
    return nullptr;
}

bool ControlController::registerClient(uint64_t id, Role role) {
    if (!id || (role != Role::ReadOnly && role != Role::Write)) return false;
    if (const Client* existing = findClient(id)) return existing->role == role;
    for (auto& client : clients_) {
        if (!client.id) {
            client = Client{id, 0, role};
            return true;
        }
    }
    return false;
}

bool ControlController::revokeClient(uint64_t id) {
    Client* client = findClient(id);
    if (!client) return false;
    if (policy_.pending() && pendingClient_ == id)
        finish(policy_.cancelQueued(Result::Unauthorized, transport_.nowMs()));
    policy_.invalidateVerified();
    *client = Client{};
    return true;
}

void ControlController::revokeAll() {
    if (policy_.pending())
        finish(policy_.cancelQueued(Result::Unauthorized, transport_.nowMs()));
    for (auto& client : clients_) client = Client{};
    policy_.invalidateVerified();
}

uint64_t ControlController::lastRequestId(uint64_t clientId) const {
    for (const auto& client : clients_)
        if (client.id && client.id == clientId) return client.lastRequest;
    return 0;
}

Result ControlController::observe(const State& sample) {
    const uint32_t now = transport_.nowMs();
    if (otaActive_ || !sample.valid || now - sample.sampledAtMs >= FreshnessMs ||
        sampleSequence_ == UINT64_MAX) {
        state_.valid = false;
        policy_.observe(state_, now);
        return Result::Stale;
    }
    const bool changed = !revision_ || !sameControlState(sample, state_);
    if (changed && revision_ == UINT64_MAX) {
        state_.valid = false;
        policy_.observe(state_, now);
        return Result::Stale;
    }
    State observed = sample;
    observed.revision = changed ? revision_ + 1 : revision_;
    observed.sampleSequence = ++sampleSequence_;
    const Result result = policy_.observe(observed, now);
    if (result == Result::Accepted) {
        revision_ = observed.revision;
        state_ = observed;
    } else {
        state_.valid = false;
    }
    return result;
}

Result ControlController::refresh() {
    State sample{};
    const uint32_t startedAt = transport_.nowMs();
    if (!otaActive_ && transport_.read(sample) &&
        transport_.nowMs() - startedAt < FreshnessMs)
        sample.sampledAtMs = transport_.nowMs();
    else
        sample.valid = false;
    return observe(sample);
}

Result ControlController::record(uint64_t id, const Request& request, Result result, Role role) {
    lastAudit_ = ControllerAudit{id, request.requestId, request.epoch, state_.revision,
                                 request.action, role, result, transport_.nowMs(),
                                 request.loadId, request.voltageMv, request.currentMa};
    if (sink_) sink_(lastAudit_);
    return result;
}

Result ControlController::finish(Result result) {
    record(pendingClient_, pendingRequest_, result, pendingRequest_.role);
    lastCompletion_ = lastAudit_;
    pendingClient_ = 0;
    return result;
}

Result ControlController::submit(const ClientIdentity& identity, const Request& request) {
    Client* client = findClient(identity.id);
    if (!identity.authenticated || !client || client->role != identity.role)
        return record(0, request, Result::Unauthorized, Role::ReadOnly);
    if (!epoch_ || request.epoch != epoch_ || !request.requestId ||
        request.requestId <= client->lastRequest || sequence_ == UINT64_MAX)
        return record(client->id, request, Result::Replay, client->role);
    client->lastRequest = request.requestId;
    if (otaActive_) return record(client->id, request, Result::Busy, client->role);

    if (policy_.pending()) {
        const Result expired = policy_.expire(transport_.nowMs());
        if (expired != Result::Busy) finish(expired);
    }
    Request internal = request;
    internal.role = client->role;
    internal.requestId = ++sequence_;
    const Result result = policy_.submit(internal, state_, transport_.nowMs());
    if (result == Result::Accepted || result == Result::Applied) {
        pendingClient_ = client->id;
        pendingRequest_ = request;
        pendingRequest_.role = client->role;
        if (result == Result::Applied) return finish(result);
    }
    return record(client->id, request, result, client->role);
}

Result ControlController::process() {
    if (!policy_.pending()) return Result::NoPending;
    const Result expired = policy_.expire(transport_.nowMs());
    if (expired != Result::Busy) return finish(expired);
    const Result readResult = refresh();
    if (readResult != Result::Accepted) {
        policy_.cancelQueued(readResult, transport_.nowMs());
        return finish(readResult);
    }
    const Result permission = policy_.dispatch(state_, transport_.nowMs());
    if (permission != Result::Accepted) return finish(permission);

    const State before = state_;
    const Dispatch acknowledgement = transport_.execute(pendingRequest_.action,
        pendingRequest_.voltageMv, pendingRequest_.currentMa, before);
    // Always perform a separate read, even after a timeout or unknown outcome.
    refresh();
    return finish(policy_.complete(acknowledgement, state_, transport_.nowMs()));
}

void ControlController::setOtaActive(bool active) {
    otaActive_ = active;
    if (active) {
        if (policy_.pending()) finish(policy_.cancelQueued(Result::Busy, transport_.nowMs()));
        state_.valid = false;
        policy_.observe(state_, transport_.nowMs());
    }
}

} // namespace control
} // namespace riden
