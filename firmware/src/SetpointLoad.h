#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace riden {
namespace control {

struct LoadLimits {
  uint32_t voltageMv, currentMa, powerMw;

  bool allows(uint32_t mv, uint32_t ma) const {
    return voltageMv && currentMa && powerMw && mv <= voltageMv && ma <= currentMa &&
      uint64_t(mv) * ma <= uint64_t(powerMw) * 1000u;
  }
};

// Object is ArduinoJson's JsonObjectConst; the template keeps the shape and
// arithmetic helper usable by standalone policy tests without ArduinoJson.
template <typename Object>
bool readLoad(Object obj, LoadLimits& load) {
  if (obj.size()!=3 || !obj["max_voltage_mv"].template is<uint32_t>() ||
      !obj["max_current_ma"].template is<uint32_t>() || !obj["max_power_mw"].template is<uint32_t>())
    return false;
  load = {obj["max_voltage_mv"].template as<uint32_t>(),obj["max_current_ma"].template as<uint32_t>(),
    obj["max_power_mw"].template as<uint32_t>()};
  return load.voltageMv && load.currentMa && load.powerMw;
}

// ArduinoJson accepts non-standard tokens, ignores trailing content after an
// object and merges duplicate keys. Check the restricted JSON command grammar
// and count members before trusting the deserialized object sizes.
class CommandShape {
 public:
  bool matches(const char* body, size_t length, size_t rootFields, size_t loadFields) {
    cursor_ = body;
    end_ = body + length;
    nestedCount_ = 0;
    nestedFields_ = 0;
    size_t fields = 0;
    if (!object(fields, true)) return false;
    space();
    return cursor_ == end_ && fields == rootFields &&
      nestedCount_ == (loadFields ? 1u : 0u) && nestedFields_ == loadFields;
  }

 private:
  const char* cursor_ = nullptr;
  const char* end_ = nullptr;
  size_t nestedCount_ = 0, nestedFields_ = 0;

  char peek() const { return cursor_ == end_ ? '\0' : *cursor_; }
  void space() {
    while (peek() == ' ' || peek() == '\r' || peek() == '\n' || peek() == '\t') ++cursor_;
  }
  bool take(char c) {
    if (cursor_ == end_ || *cursor_ != c) return false;
    ++cursor_;
    return true;
  }
  bool literal(const char* value) {
    const size_t length = strlen(value);
    if (size_t(end_ - cursor_) < length || memcmp(cursor_, value, length)) return false;
    cursor_ += length;
    return true;
  }
  static bool digit(char c) { return c >= '0' && c <= '9'; }
  static bool hex(char c) {
    return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
  }
  bool string() {
    if (!take('"')) return false;
    while (cursor_ != end_) {
      const unsigned char c = static_cast<unsigned char>(*cursor_++);
      if (c == '"') return true;
      if (c < 0x20) return false;
      if (c != '\\') continue;
      if (take('u')) {
        // All command strings use ASCII. Reject NUL and non-ASCII escapes,
        // including isolated UTF-16 surrogates which a parser might skip.
        if (end_ - cursor_ < 4 || memcmp(cursor_, "00", 2) ||
            cursor_[2] < '0' || cursor_[2] > '7' || !memcmp(cursor_, "0000", 4)) return false;
        for (unsigned i = 0; i < 4; ++i) if (!hex(*cursor_++)) return false;
      } else {
        if (cursor_ == end_ || !*cursor_ || !strchr("\"\\/bfnrt", *cursor_)) return false;
        ++cursor_;
      }
    }
    return false;
  }
  bool value(bool root) {
    space();
    if (peek() == '{') {
      if (!root || ++nestedCount_ != 1) return false;
      return object(nestedFields_, false);
    }
    if (peek() == '"') return string();
    if (literal("true") || literal("false") || literal("null")) return true;
    // All command numeric fields are unsigned integers (no signs, fraction,
    // exponent or leading zero). ArduinoJson checks the uint32 range later.
    if (take('0')) return true;
    if (!digit(peek())) return false;
    while (digit(peek())) ++cursor_;
    return true;
  }
  bool object(size_t& fields, bool root) {
    space();
    if (!take('{')) return false;
    space();
    if (take('}')) return true;
    do {
      space();
      if (!string()) return false;
      space();
      if (!take(':') || !value(root)) return false;
      ++fields;
      space();
      if (take('}')) return true;
    } while (take(','));
    return false;
  }
};

} // namespace control
} // namespace riden
