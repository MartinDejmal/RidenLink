#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace riden {
struct NetworkConfig {
  uint32_t magic;
  char ssid[33];
  char password[65];
  char hostname[33];
  uint32_t checksum;
};
constexpr uint32_t NetworkMagic = 0x524c4e32;
inline uint32_t networkChecksum(const void* bytes, size_t count) {
  const auto* data = static_cast<const uint8_t*>(bytes);
  uint32_t value = 2166136261u;
  for (size_t i = 0; i < count; ++i) value = (value ^ data[i])*16777619u;
  return value;
}
inline bool validHostname(const char* name) {
  if (!name) return false;
  const size_t n = strlen(name);
  if (!n || n > 32 || name[0] == '-' || name[n-1] == '-') return false;
  for (size_t i = 0; i < n; ++i) {
    const char c = name[i];
    if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '-') return false;
  }
  return true;
}
inline bool makeNetwork(NetworkConfig& result, const char* ssid, const char* password, const char* hostname) {
  if (!ssid || !password || !hostname || !*ssid || strlen(ssid)>32 || !validHostname(hostname)) return false;
  const size_t n = strlen(password);
  if (n != 0 && (n < 8 || n > 64)) return false;
  if (n == 64) for (size_t i = 0; i < n; ++i) {
    const char c = password[i];
    if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f') && !(c >= 'A' && c <= 'F')) return false;
  }
  result = {};
  result.magic = NetworkMagic;
  strcpy(result.ssid, ssid);
  strcpy(result.password, password);
  strcpy(result.hostname, hostname);
  result.checksum = networkChecksum(&result, offsetof(NetworkConfig, checksum));
  return true;
}
inline bool validNetwork(const NetworkConfig& record) {
  NetworkConfig validated{};
  return record.magic == NetworkMagic && !record.ssid[32] && !record.password[64] && !record.hostname[32] &&
      record.checksum == networkChecksum(&record, offsetof(NetworkConfig, checksum)) &&
      makeNetwork(validated, record.ssid, record.password, record.hostname);
}
}
