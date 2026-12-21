#pragma once
#include <ArduinoJson.h>
#include "SetpointLoad.h"

namespace riden {
namespace control {

// Parse a flat settings command with strict syntax, exact member count and
// the common confirmation and replay fields. Callers validate their own fields.
inline bool parseSettingsCommand(const char* body, size_t length, JsonDocument& doc, size_t expectedFields) {
  return !deserializeJson(doc, body, length, DeserializationOption::NestingLimit(1)) &&
    doc.is<JsonObject>() && doc.size() == expectedFields &&
    CommandShape{}.matches(body, length, expectedFields, 0) &&
    doc["confirm"].is<bool>() && doc["confirm"].as<bool>() &&
    doc["epoch"].is<const char*>() && doc["revision"].is<uint32_t>() &&
    doc["request_id"].is<uint32_t>();
}

} // namespace control
} // namespace riden
