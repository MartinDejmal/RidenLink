#pragma once
#include <ArduinoJson.h>
#include <ControlController.h>
#include <RidenWriteSession.h>
#include "Access.h"
#include "SetpointLoad.h"
#include "OtaService.h"

// Included only by the installed command builds. One synchronous owner of
// the serial bus. No HTTP, Wi-Fi event or OTA callback sends Modbus frames.
namespace device {
using namespace riden;
using namespace riden::control;
#ifdef RIDEN_WRITE_SETPOINTS
constexpr bool canSet = true;
#else
constexpr bool canSet = false;
#endif
#ifdef RIDEN_WRITE_OUTPUT
constexpr bool canOutput = true;
#else
constexpr bool canOutput = false;
#endif

State convert(const Snapshot& s, uint32_t at) {
  State state{};
  state.valid = s.firmwareVersion == 142 && s.firmwareExtension == 0x7001;
  state.sampledAtMs = at;
  state.model = s.model;
  state.serial = s.serial;
  state.protocol = s.protocolVersion;
  state.protectionState = s.protectionState;
  state.outputEnabled = s.outputEnabled;
  state.voltageMv = s.setVoltageMv;
  state.currentMa = s.setCurrentMa;
  state.ovpMv = s.ovpMv;
  state.ocpMa = s.ocpMa;
  state.oppMw = s.oppMw;
  return state;
}

class Port final : public ControlTransport {
 public:
  WriteSession session{transport, []()->uint32_t{return millis();}, [](){yield();}, RIDEN_UNIT};
  Snapshot latest{};
  Access* authority = nullptr;
  uint64_t clientId = 0;
  bool fresh = false;
  uint32_t duration = 0;
  uint32_t nowMs() const override { return millis(); }
  bool read(State& state) override {
    uint32_t start = millis();
    fresh = session.read(latest);
    duration = millis() - start;
    if (fresh) state = convert(latest, millis());
    return fresh;
  }
  Dispatch execute(Action action, uint32_t mv, uint32_t ma, const State& before) override {
    if (!authority || !authority->isActive(clientId) || !fresh || before.serial != latest.serial) return Dispatch::Rejected;
    WriteAction op;
    switch (action) {
      case Action::Set: op = WriteAction::Set; break;
      case Action::Enable: op = WriteAction::Enable; break;
      case Action::Disable: op = WriteAction::Disable; break;
      default: return Dispatch::Rejected;
    }
    fresh = false;
    switch (session.execute(op, mv, ma, latest)) {
      case WriteOutcome::Acknowledged:
        // UniSoft updates the output bit before its ADC registers settle.
        if (action == Action::Enable || action == Action::Disable) delay(450);
        return Dispatch::Acknowledged;
      case WriteOutcome::Rejected: return Dispatch::Rejected;
      default: return Dispatch::Unknown;
    }
  }
};
Port port;
ControlController* controller;
uint32_t generation;
uint64_t verifiedBy;
char epoch[17];
void rotateEpoch() {
  snprintf(epoch,sizeof(epoch),"%08x%08x",unsigned(os_random()),unsigned(os_random()));
  verifiedBy = 0;
}
void begin() {
  rotateEpoch();
  static ControlController instance(port, strtoull(epoch,nullptr,16), Limits{});
  controller = &instance;
}
void sync(Access& auth) {
  if (generation != auth.generation()) {
    generation = auth.generation();
    controller->revokeAll();
    rotateEpoch();
  }
}
bool valid() {
  const State& s = controller->state();
  return s.valid && poller.controlFresh(millis()) && millis()-s.sampledAtMs < FreshnessMs && !otaBusy();
}
bool settingAllowed() {
  const auto& s = controller->state();
  return canSet && !controller->uncertain() && !s.protectionState && s.ovpMv && s.ocpMa;
}
void append(String& out, Access& auth) {
  sync(auth);
  const auto who = auth.identity();
  if (!who.canWrite() || !valid()) return;
  const auto& s = controller->state();
  StaticJsonDocument<512> doc;
  doc["epoch"] = epoch;
  doc["revision"] = uint32_t(s.revision);
  doc["request_id"] = uint32_t(controller->lastRequestId(who.id)+1);
  doc["verified"] = verifiedBy == who.id && controller->verified();
  doc["uncertain"] = controller->uncertain();
  doc["setpoint"] = settingAllowed();
  doc["profile_set"] = settingAllowed();
  doc["output"] = canOutput;
  doc["enable"] = canOutput && settingAllowed();
  doc["max_voltage_mv"] = std::min(MaxVoltageMv,s.ovpMv);
  doc["max_current_ma"] = std::min(MaxCurrentMa,s.ocpMa);
  doc["opp_disabled"] = s.oppMw == 0;
  doc["max_power_mw"] = s.oppMw ? s.oppMw : MaxVoltageMv*MaxCurrentMa/1000;
  out += F(",\"control\":");
  serializeJson(doc,out);
}

const char* reason(Result result) {
  switch(result) {
    case Result::Stale: return "stale";
    case Result::Busy: return "busy";
    case Result::Replay: return "replay";
    case Result::Unsafe: return "unsafe";
    case Result::Uncertain: return "uncertain";
    case Result::Conflict: return "conflict";
    case Result::Invalid: return "invalid";
    case Result::Unauthorized: return "unauthorized";
    case Result::Unsupported: return "unsupported";
    default: return "rejected";
  }
}
// Short RAM audit. Metadata only, never log bodies, tokens or passwords.
struct Event { uint64_t id; uint32_t at, request; int status; const char *action, *outcome; };
Event events[12]{};
unsigned nextEvent = 0;
void logEvent(uint64_t id, uint32_t request, const char* action, int status, const char* outcome) {
  events[nextEvent] = {id, uint32_t(millis()), request, status, action, outcome};
  nextEvent = (nextEvent+1)%12;
}
void audit(ESP8266WebServer& web, Access& auth) {
  if (auth.identity().kind!=AccessKind::Admin) {
    web.send(403,"application/json","{\"error\":\"admin_required\"}");
    return;
  }
  String result = "[";
  result.reserve(1650);
  for(unsigned i=0;i<12;i++){
    const auto& e = events[(nextEvent+i)%12];
    if(!e.status) continue;
    if(result.length()>1) result+=',';
    char line[180];
    snprintf(line,sizeof(line),"{\"id\":\"%08x%08x\",\"at_ms\":%u,\"request_id\":%u,\"action\":\"%s\",\"status\":%d,\"result\":\"%s\"}",
      unsigned(e.id>>32),unsigned(e.id),unsigned(e.at),unsigned(e.request),e.action,e.status,e.outcome);
    result+=line;
  }
  result+=']';
  web.send(200,"application/json",result);
}
bool command(ESP8266WebServer& web, Access& auth, bool setpoint) {
  const auto who = auth.identity();
  const char* label = setpoint ? "set" : "output";
  uint32_t requestId = 0;
  auto fail = [&](int code,const char* why) {
    logEvent(who.id,requestId,label,code,why);
    web.send(code,"application/json",String("{\"error\":\"")+why+"\"}");
    return false;
  };
  if (!auth.requireWrite()) {
    logEvent(who.id,0,label,who.authenticated()?403:401,"denied");
    return false;
  }
  sync(auth);
  if (!who.canWrite() || !auth.isActive(who.id)) return fail(403,"denied");
  const String body = web.arg("plain");
  if (body.length()>384) return fail(413,"size");
  if (!web.header("Content-Type").startsWith("application/json")) return fail(415,"content_type");
  DynamicJsonDocument doc(512);
  if (deserializeJson(doc,body,DeserializationOption::NestingLimit(setpoint ? 2 : 1)) ||
      !doc.is<JsonObject>() || !doc["action"].is<const char*>() ||
      !doc["revision"].is<uint32_t>() || !doc["request_id"].is<uint32_t>() ||
      !doc["confirm"].is<bool>() || !doc["confirm"].as<bool>()) return fail(400,"invalid");
  Action action;
  if (setpoint && doc["action"]=="set") action = Action::Set;
  else if (!setpoint && doc["action"]=="on") action = Action::Enable;
  else if (!setpoint && doc["action"]=="off") action = Action::Disable;
  else if (!setpoint && doc["action"]=="reconcile") action = Action::Reconcile;
  else return fail(400,"action");
  label = setpoint ? "set" : action==Action::Enable ? "on" : action==Action::Disable ? "off" : "reconcile";
  requestId = doc["request_id"].as<uint32_t>();
  const bool withUI = setpoint || action==Action::Enable;
  const bool hasLoad = setpoint && doc.containsKey("load");
  if (doc.size() != (withUI ? 7u : 5u) + (hasLoad ? 1u : 0u) || (withUI &&
      (!doc["voltage_mv"].is<uint32_t>() || !doc["current_ma"].is<uint32_t>())))
    return fail(400,"fields");
  if (!CommandShape{}.matches(body.c_str(),body.length(),doc.size(),hasLoad ? 3u : 0u))
    return fail(400,"fields");
  LoadLimits load{};
  if (hasLoad && !readLoad(doc["load"].as<JsonObjectConst>(),load)) return fail(400,"fields");
  if ((withUI && !canSet) || (!setpoint && !canOutput && action!=Action::Reconcile))
    return fail(403,"control_disabled");
  if (doc["epoch"] != epoch || doc["request_id"].as<uint32_t>() != controller->lastRequestId(who.id)+1)
    return fail(409,"replay");
  if (action==Action::Enable && verifiedBy!=who.id) return fail(409,"set_required");
  if (!valid()) return fail(409,"stale");
  if (hasLoad && !load.allows(doc["voltage_mv"].as<uint32_t>(),doc["current_ma"].as<uint32_t>()))
    return fail(409,"unsafe");
  if (!controller->registerClient(who.id,Role::Write)) return fail(503,"busy");
  const Request request{controller->epoch(),doc["request_id"].as<uint32_t>(),
    doc["revision"].as<uint32_t>(),Role::Write,action,0,doc["voltage_mv"]|0u,
    doc["current_ma"]|0u,!setpoint};
  const ClientIdentity client{who.id,Role::Write,true};
  Result result = controller->submit(client,request);
  if (result==Result::Accepted) {
    if (!auth.isActive(who.id)) {
      controller->revokeClient(who.id);
      return fail(403,"revoked");
    }
    port.fresh = false;
    port.authority = &auth;
    port.clientId = who.id;
    result = controller->process();
    port.authority = nullptr;
    if (port.fresh && controller->state().valid)
      poller.adopt(port.latest,millis(),port.duration);
  }
  if (result!=Result::Applied) return fail(409,reason(result));
  logEvent(who.id,requestId,label,200,"applied");
  verifiedBy = setpoint ? who.id : 0;
  return true;
}
} // namespace device
