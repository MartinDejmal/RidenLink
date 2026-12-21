#include "SetpointLoad.h"
#include <cassert>
#include <cstring>
#include <limits>

using namespace riden::control;

#ifdef TEST_ARDUINOJSON
#include <ArduinoJson.h>
#include "SettingsCommand.h"
static bool read(const char* body) {
  DynamicJsonDocument doc(512);
  LoadLimits load{};
  return !deserializeJson(doc, body, DeserializationOption::NestingLimit(2)) &&
    CommandShape{}.matches(body, std::strlen(body), doc.size(), 3) &&
    readLoad(doc["load"].as<JsonObjectConst>(), load);
}
static bool settings(const char* body, size_t count) {
  DynamicJsonDocument doc(1024);
  return parseSettingsCommand(body, strlen(body), doc, count);
}
#endif

static bool shape(const char* body, size_t rootFields, size_t loadFields = 0) {
  return CommandShape{}.matches(body, std::strlen(body), rootFields, loadFields);
}

int main() {
#ifdef TEST_ARDUINOJSON
  assert(settings(R"({"confirm":true,"epoch":"0123456789abcdef","revision":2,"request_id":1,"previous_ovp_mv":7000,"previous_ocp_ma":3000,"previous_opp_mw":0,"ovp_mv":10000,"ocp_ma":3000,"opp_mw":25000})", 10));
  assert(settings(R"({"confirm":true,"epoch":"0123456789abcdef","revision":2,"request_id":1,"previous_voltage_mv":5000,"previous_current_ma":1000,"previous_ovp_mv":7000,"previous_ocp_ma":3000,"previous_opp_mw":0,"voltage_mv":5000,"current_ma":2000,"ovp_mv":10000,"ocp_ma":3000,"opp_mw":25000})", 14));
  assert(!settings(R"({"confirm":false,"epoch":"abc","revision":2,"request_id":1})", 4));
  assert(!settings(R"({"confirm":1,"epoch":"abc","revision":2,"request_id":1})", 4));
  assert(!settings(R"({"confirm":true,"epoch":"abc","revision":2,"request_id":1,"request_id":2})", 4));
  assert(!settings(R"({"confirm":true,"epoch":"abc","revision":2,"request_id":4294967296})", 4));
  assert(!settings(R"({"confirm":true,"epoch":"abc","revision":2,"request_id":1} {})", 4));
  assert(!settings(R"({"confirm":true,"epoch":"abc","revision":2,"request_id":1e0})", 4));
  assert(!settings(R"({"confirm":true,"epoch":"abc","revision":2,"request_id":1,"extra":2})", 4));
  assert(read(R"({"load":{"max_voltage_mv":12000,"max_current_ma":2000,"max_power_mw":5000}})"));
  assert(read(R"({"action":"set","epoch":"0123456789abcdef","revision":4294967295,"request_id":4294967295,"confirm":true,"voltage_mv":4294967295,"current_ma":4294967295,"load":{"max_voltage_mv":4294967295,"max_current_ma":4294967295,"max_power_mw":4294967295}})"));
  assert(read(R"({"load":{"max_voltage_mv":4294967295,"max_current_ma":4294967295,"max_power_mw":4294967295}})"));
  assert(!read(R"({"load":{"max_voltage_mv":4294967296,"max_current_ma":2000,"max_power_mw":5000}})"));
  assert(!read(R"({"load":{"max_voltage_mv":true,"max_current_ma":2000,"max_power_mw":5000}})"));
  assert(!read(R"({"load":{"max_voltage_mv":"12000","max_current_ma":2000,"max_power_mw":5000}})"));
  assert(!read(R"({"load":{"max_voltage_mv":0,"max_current_ma":2000,"max_power_mw":5000}})"));
  assert(!read(R"({"load":{"max_voltage_mv":null,"max_current_ma":2000,"max_power_mw":5000}})"));
  assert(!read(R"({"load":{"max_voltage_mv":12000,"max_current_ma":2000,"extra":5000}})"));
  assert(!read(R"({"load":{"max_voltage_mv":12000,"max_voltage_mv":99999,"max_current_ma":2000,"max_power_mw":5000}})"));
  assert(!read(R"({"load":{"max_voltage_mv":12000,"max_current_ma":2000}})"));
  assert(!read(R"({"load":{"max_voltage_mv":12000,"max_current_ma":2000,"max_power_mw":5000,"extra":1}})"));
  assert(!read(R"({"load":null})"));
#endif
  const LoadLimits limit{5000, 1000, 4000};
  assert(limit.allows(4000, 1000));
  assert(limit.allows(5000, 800));
  assert(!limit.allows(5001, 0));
  assert(!limit.allows(0, 1001));
  assert(!limit.allows(4001, 1000));
  assert(limit.allows(0, 0));
  const LoadLimits fractional{1001, 1001, 1000};
  assert(!fractional.allows(1001, 1000));
  const LoadLimits fractionalOne{1001, 1001, 1001};
  assert(fractionalOne.allows(1001, 1000));
  const LoadLimits one{5000, 5000, 1};
  assert(one.allows(1000, 1));
  assert(!one.allows(1001, 1)); // 1.001 mW
  const uint32_t max = std::numeric_limits<uint32_t>::max();
  const LoadLimits largest{max, max, max};
  assert(largest.allows(max, 1000));
  assert(!largest.allows(max, 1001));
  assert(!largest.allows(max, max));
  assert((!LoadLimits{0,1,1}.allows(0,0)));
  assert((!LoadLimits{1,0,1}.allows(0,0)));
  assert((!LoadLimits{1,1,0}.allows(0,0)));

  assert(shape(R"({"action":"set","epoch":"abc","revision":1,"request_id":2,"confirm":true,"voltage_mv":0,"current_ma":1})", 7));
  assert(shape(R"({"load":{"max_voltage_mv":12000,"max_current_ma":2000,"max_power_mw":5000},"action":"set"})", 2, 3));
  assert(shape(" \n{\"l\\u006fad\":{\"a\":1,\"b\":2,\"c\":3}}\r\n", 1, 3));
  assert(!shape(R"({"load":{"a":1,"b":2,"c":3},"load":null})", 1, 3));
  assert(!shape(R"({"load":{"a":1,"a":2,"b":3,"c":4}})", 1, 3));
  assert(!shape(R"({"load":{"a":1,"b":2,"c":3}} {})", 1, 3));
  assert(!shape(R"({"load":{"a":1,"b":2,"c":3},"other":{"a":1}})", 2, 3));
  assert(!shape(R"({"load":{"a":+1,"b":2,"c":3}})", 1, 3));
  assert(!shape(R"({"load":{"a":01,"b":2,"c":3}})", 1, 3));
  assert(!shape(R"({"load":{"a":1.0,"b":2,"c":3}})", 1, 3));
  assert(!shape(R"({"load":{"a":1e0,"b":2,"c":3}})", 1, 3));
  assert(!shape(R"({"load":{"a":-1,"b":2,"c":3}})", 1, 3));
  assert(!shape(R"({"load":[1,2,3]})", 1, 3));
  assert(!shape(R"({"load":{"a":{},"b":2,"c":3}})", 1, 3));
  assert(!shape("{\"load\\u0000\":{\"a\":1,\"b\":2,\"c\":3}}", 1, 3));
  assert(!shape("{\"load\\uD800\":{\"a\":1,\"b\":2,\"c\":3}}", 1, 3));
  assert(!shape(R"({"load":{"a":1,"b":2,"c":3},})", 1, 3));
  assert(!shape("{'load':{'a':1,'b':2,'c':3}}", 1, 3));
  assert(!CommandShape{}.matches("{}\0{}", 5, 0, 0));
}
