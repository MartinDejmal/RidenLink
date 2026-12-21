#include <Arduino.h>
#include <flash_hal.h>
#include <bearssl/bearssl.h>
#include "Installation.h"
#include "riden_config.h"

namespace riden {
namespace {
constexpr uint32_t offset = 768 * 1024;
struct alignas(4) Record {
  char magic[8], admin[52], ota[52], setup[52];
  uint8_t digest[32];
};
static_assert(sizeof(Record) == 196, "device_config.py layout");
Record record{};
bool saved = false;
bool validField(const char* field) {
  size_t i = 0;
  while (i <= 48 && field[i]) {
    if (field[i] < '!' || field[i] > '~') return false;
    ++i;
  }
  return i >= 12 && i <= 48;
}
bool valid() {
  if (memcmp(record.magic, "RLBOOT01", 8) || !validField(record.admin) ||
      !validField(record.ota) || !validField(record.setup)) return false;
  br_sha256_context ctx;
  uint8_t hash[32];
  br_sha256_init(&ctx);
  br_sha256_update(&ctx, &record, offsetof(Record, digest));
  br_sha256_out(&ctx, hash);
  return memcmp(record.digest, hash, 32) == 0;
}
}

void loadInstallation() {
  const uint32_t address = FS_PHYS_ADDR + offset;
  if (address != 0x3C0000 || FS_PHYS_SIZE < offset + 4096 ||
      ESP.getFlashChipRealSize() != 4194304) return;
  auto read = [address]() {
    return ESP.flashRead(address, reinterpret_cast<uint32_t*>(&record), sizeof(record)) && valid();
  };
  saved = read();
  if (saved) return;
#ifdef RIDEN_PRIVATE_INSTALL
  // Only a private transition build may provision an entirely blank sector.
  // Never erase existing content, including an interrupted write.
  alignas(4) static const uint8_t initial[] PROGMEM = RIDEN_PRIVATE_INSTALL;
  static_assert(sizeof(initial) == sizeof(record), "invalid installation record");
  memcpy_P(&record, initial, sizeof(record));
  if (!valid()) { record = {}; return; }
  uint32_t block[32];
  for (uint32_t i = 0; i < 4096; i += sizeof(block)) {
    if (!ESP.flashRead(address + i, block, sizeof(block))) return;
    for (auto v : block) if (v != 0xffffffffu) return;
  }
  if (ESP.flashWrite(address, reinterpret_cast<uint32_t*>(&record), sizeof(record))) saved = read();
  if (!saved) memcpy_P(&record, initial, sizeof(record));
#else
  record = {};
#endif
}
bool installationSaved() { return saved; }
const char* setupPassword() { return record.setup; }
const char* adminPassword() { return record.admin; }
const char* servicePassword() { return record.ota; }
}
