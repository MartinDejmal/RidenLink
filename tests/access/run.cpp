#include "Access.cpp"
#include <cstdio>

using riden::Access;
using riden::authFS;
constexpr char initial[]="first-fixture";
constexpr char changed[]="second-fixture";
struct Session { String cookie, csrf; };

struct Board {
  ESP8266WebServer server;
  Access access{server};
  Board() { access.begin(initial); }
  void request(int method,String route,String body,int expected,Session session={}) {
    server.headers={{"Origin","http://192.0.2.10"},{"Content-Type","application/json"}};
    if (!session.cookie.empty()) {
      server.headers["Cookie"]=session.cookie;
      server.headers["X-CSRF-Token"]=session.csrf;
    }
    auto wire=std::make_shared<String>();
    server.socket.wire=wire;
    server.code=0;
    server.persistent=true;
    server.body=body;
    server.response.clear();
    server.routes.at({method,route.startsWith("/") ? route : "/api/v1/auth/"+route})();
    if (!server.code && route=="login") {
      assert(!server.socket.connected());
      access.serviceLogin(true);
      assert(wire->empty());
      // An unrelated HTTP client must not inherit the login or receive its reply.
      auto unrelated=std::make_shared<String>();
      server.socket.wire=unrelated;
      server.headers.clear();
      assert(!access.identity().authenticated());
      for(int i=0;i<500 && wire->empty();i++) access.serviceLogin(true);
      assert(unrelated->empty() && wire->startsWith("HTTP/1.1 "));
      server.code=std::stoi(wire->substr(9,3));
      const size_t split=wire->find("\r\n\r\n");
      assert(split!=String::npos && wire->find("Connection: close\r\n")!=String::npos);
      server.result=wire->substr(split+4);
      assert(std::stoul(wire->substr(wire->find("Content-Length: ")+16))==server.result.length());
      for(String key: {"Cache-Control","Set-Cookie"}) {
        const auto start=wire->find(key+": ");
        if(start==String::npos) continue;
        auto value=start+key.size()+2;
        server.response[key]=wire->substr(value,wire->find("\r\n",value)-value);
      }
    }
    if(server.code!=expected)
      fprintf(stderr,"%s: expected %d, received %d\n",route.c_str(),expected,server.code);
    assert(server.code==expected && !server.persistent);
    assert(server.response.at("Cache-Control")=="no-store");
  }
  String field(const char* name) {
    DynamicJsonDocument doc(2048);
    assert(!deserializeJson(doc,server.result.c_str()));
    assert(doc[name].is<const char*>());
    return doc[name].as<const char*>();
  }
  Session login(String password,int expected=200) {
    clockMs+=3100;
    request(HTTP_POST,"login","{\"password\":\""+password+"\"}",expected);
    if(expected!=200) return {};
    assert(field("identity")=="admin");
    auto cookie=server.response.at("Set-Cookie");
    return {cookie.substr(0,cookie.find(';')),field("csrf")};
  }
  void change(Session session,String old,String next,int expected) {
    request(HTTP_POST,"password","{\"current_password\":\""+old+
            "\",\"new_password\":\""+next+"\"}",expected,session);
  }
  void identity(Session session,const char* expected) {
    request(HTTP_GET,"session","",200,session);
    assert(field("identity")==expected);
  }
};

#include "SetpointLoad.h"

Board* labBoard = nullptr;
bool persistedScpi = false, persistedModbus = false, labStoreFailure = false;
bool labVerifiedOff = true, labOtaBusy = false;
namespace riden {
bool otaBusy() { return labOtaBusy; }
}
bool verifiedOff() { return labVerifiedOff; }
bool loadLabConfig(bool& scpi, bool& modbus) {
  scpi = persistedScpi;
  modbus = persistedModbus;
  return true;
}
bool storeLabConfig(bool scpi, bool modbus) {
  if (labStoreFailure) return false;
  persistedScpi = scpi;
  persistedModbus = modbus;
  return true;
}
void noStore() {
  labBoard->server.keepAlive(false);
  labBoard->server.sendHeader("Cache-Control", "no-store");
}
#define RIDEN_BAUD 0
#define server (labBoard->server)
#define permissions (labBoard->access)
#include "LabConfig.h"
#undef permissions
#undef server
#undef RIDEN_BAUD

void labDiagnostics(JsonDocument& doc) {
  doc["scpi_listening"] = false;
  doc["modbus_listening"] = false;
}
void testLabRoutes(Board& board, Session admin) {
  labBoard = &board;
  labConfigBegin();
  labConfigRoutes();
  const char* path = "/api/v1/protocols";
  const char* enable = R"({"scpi":true,"modbus_tcp":true,"previous_scpi":false,"previous_modbus_tcp":false,"confirm":true})";
  const char* disable = R"({"scpi":false,"modbus_tcp":false,"previous_scpi":true,"previous_modbus_tcp":true,"confirm":true})";
  board.request(HTTP_GET, path, "", 401);
  board.request(HTTP_GET, path, "", 200, admin);
  assert(!labScpiEnabled() && !labModbusEnabled());
  board.request(HTTP_PUT, path, enable, 401);
  board.request(HTTP_PUT, path, enable, 403, {admin.cookie, "wrong"});
  board.request(HTTP_PUT, path, R"({"scpi":true,"modbus_tcp":true,"previous_scpi":false,"previous_modbus_tcp":false,"confirm":false})", 400, admin);
  board.request(HTTP_PUT, path, R"({"scpi":true,"modbus_tcp":true,"previous_scpi":false,"previous_modbus_tcp":false,"confirm":true,"confirm":true})", 400, admin);
  labVerifiedOff = false;
  board.request(HTTP_PUT, path, enable, 409, admin);
  board.request(HTTP_GET, path, "", 200, admin);
  labVerifiedOff = true;
  labOtaBusy = true;
  board.request(HTTP_PUT, path, enable, 409, admin);
  labOtaBusy = false;
  board.request(HTTP_PUT, path, enable, 200, admin);
  assert(labScpiEnabled() && labModbusEnabled());
  labConfigBegin();
  assert(labScpiEnabled() && labModbusEnabled());
  board.request(HTTP_PUT, path, enable, 409, admin);
  labStoreFailure = true;
  board.request(HTTP_PUT, path, disable, 503, admin);
  assert(!labScpiEnabled() && !labModbusEnabled() && !labStorageOk);
  labStoreFailure = false;
  board.request(HTTP_PUT, path, enable, 200, admin);
  board.request(HTTP_PUT, path, disable, 200, admin);
  assert(!labScpiEnabled() && !labModbusEnabled() && labStorageOk);
  labBoard = nullptr;
}
int main() {
  ESP.erased=false;
  Board occupied;
  assert(!occupied.access.ready() && !authFS.mounted);
  ESP.erased=true;
  WiFi.mode=WIFI_OFF;
  Board board;
  assert(!board.access.ready() && !authFS.mounted);
  WiFi.mode=1;
  Session a=board.login(initial), b=board.login(initial);
  const char* origin = "http://192.0.2.10";
  const char* host = "192.0.2.10";
  assert(board.access.authorizeUpload(a.cookie, origin, host, a.csrf, ""));
  assert(!board.access.authorizeUpload(a.cookie, origin, host, b.csrf, ""));
  assert(!board.access.authorizeUpload(a.cookie, origin, host, a.csrf, "Bearer invalid"));
  assert(!board.access.authorizeUpload(a.cookie, "", host, a.csrf, ""));
  assert(!board.access.authorizeUpload(a.cookie, "http://example.org", "example.org", a.csrf, ""));
  assert(!board.access.authorizeUpload("", origin, host, a.csrf, ""));
  board.access.setHostname("bench");
  assert(board.access.authorizeUpload(a.cookie, "http://bench.local", "bench.local", a.csrf, ""));
  board.access.setHostname("ridenlink");
  assert(board.access.defaultPassword());
  board.change({a.cookie,"wrong"},initial,changed,403);
  board.change(a,"wrong",changed,401);
  board.change(a,initial,"short",400);
  board.identity(b,"admin");
  board.request(HTTP_POST,"keys",R"({"name":"fixture","scope":"read"})",201,a);
  String token=board.field("key"), id=board.field("id");
  board.change(a,initial,changed,200);
  assert(!board.access.defaultPassword());
  board.identity(a,"invalid");
  board.identity(b,"invalid");
  board.login(initial,401);
  Session c=board.login(changed);
  board.change(c,changed,initial,400);

  Board restarted;
  assert(restarted.access.ready() && !restarted.access.defaultPassword());
  restarted.identity(c,"invalid");
  restarted.login(initial,401);
  auto owner=restarted.login(changed);
  restarted.server.headers={{"Authorization","Bearer "+token}};
  assert(restarted.access.identity().kind==riden::AccessKind::ReadKey);
  authFS.failRename="/access-b";
  restarted.request(HTTP_DELETE,"keys","{\"id\":\""+id+"\"}",503,owner);
  assert(!restarted.access.ready());
  authFS.failRename="";
  Board repaired;
  assert(repaired.access.ready() && authFS.files.at("/access-a")==authFS.files.at("/access-b"));
  repaired.server.headers={{"Authorization","Bearer "+token}};
  assert(!repaired.access.identity().authenticated());

  clockMs=UINT32_MAX-4000;
  auto nearWrap=repaired.login(changed);
  clockMs+=4*60*60*1000-1;
  repaired.identity(nearWrap,"admin");
  ++clockMs;
  repaired.identity(nearWrap,"invalid");

  // At most one deferred login. Aborted clients must not consume session slots.
  auto startLogin=[&]() {
    clockMs+=3100;
    auto wire=std::make_shared<String>();
    repaired.server.socket.wire=wire;
    repaired.server.headers={{"Origin","http://192.0.2.10"},{"Content-Type","application/json"}};
    repaired.server.body=String("{\"password\":\"")+changed+"\"}";
    repaired.server.routes.at({HTTP_POST,"/api/v1/auth/login"})();
    assert(!repaired.server.socket.connected());
    return wire;
  };
  auto cancelled=startLogin();
  clockMs+=3100;
  repaired.request(HTTP_POST,"login","{}",429);
  repaired.access.serviceLogin(false);
  assert(cancelled->empty());
  auto late=startLogin();
  clockMs+=7000;
  repaired.access.serviceLogin(true);
  assert(late->empty());

  // Check capacity, revocation and cookie/bearer separation with fresh sessions.
  auto admin=repaired.login(changed);
  for(int i=1;i<4;i++) repaired.login(changed);
  repaired.login(changed,429);
  repaired.request(HTTP_POST,"logout","",200,admin);
  admin=repaired.login(changed);
  for(int i=0;i<8;i++) {
    auto body="{\"name\":\"key"+std::to_string(i)+"\",\"scope\":\"write\"}";
    repaired.request(HTTP_POST,"keys",body,201,admin);
  }
  String writeKey=repaired.field("key"), writeId=repaired.field("id");
  repaired.request(HTTP_POST,"keys",R"({"name":"extra","scope":"write"})",409,admin);
  repaired.server.headers={{"Authorization","Bearer "+writeKey}};
  auto writer=repaired.access.identity();
  assert(writer.canWrite() && repaired.access.isActive(writer.id));
  repaired.server.headers["Cookie"]=admin.cookie;
  assert(!repaired.access.identity().authenticated());
  auto changedDuringLogin=startLogin();
  repaired.request(HTTP_DELETE,"keys","{\"id\":\""+writeId+"\"}",200,admin);
  repaired.access.serviceLogin(true);
  assert(changedDuringLogin->startsWith("HTTP/1.1 409 Conflict"));
  assert(changedDuringLogin->find("Set-Cookie")==String::npos);
  assert(!repaired.access.isActive(writer.id));
  repaired.server.headers={{"Authorization","Bearer "+writeKey}};
  assert(!repaired.access.identity().authenticated());

  testLabRoutes(repaired, admin);
  authFS.files.at("/access-b").front()^=1;
  Board damaged;
  assert(!damaged.access.ready());
  damaged.login(initial,503);
  damaged.login(changed,503);
  puts("PASS password change, sessions, reboot, key revocation, interrupted save, expiry and damaged storage");
}
