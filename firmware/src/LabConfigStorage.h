#pragma once

#include "NetworkConfig.h"

namespace riden {
struct LabConfigRecord {
  uint32_t magic, flags, checksum;
};
constexpr uint32_t LabConfigMagic = 0x524c5031;
constexpr char LabConfigCurrent[] = "/protocols";
constexpr char LabConfigTemp[] = "/protocols-tmp";

inline LabConfigRecord makeLabConfig(bool scpi, bool modbus) {
  LabConfigRecord record{LabConfigMagic, uint32_t(scpi) | (uint32_t(modbus) << 1), 0};
  record.checksum = networkChecksum(&record, offsetof(LabConfigRecord, checksum));
  return record;
}

inline bool validLabConfig(const LabConfigRecord& record) {
  return record.magic == LabConfigMagic && record.flags <= 3 &&
         record.checksum == networkChecksum(&record, offsetof(LabConfigRecord, checksum));
}

template <typename FS>
bool readLabConfigRecord(FS& fs, const char* path, LabConfigRecord& record) {
  auto file = fs.open(path, "r");
  return file && file.size() == sizeof(record) &&
      file.read(reinterpret_cast<uint8_t*>(&record), sizeof(record)) == sizeof(record) &&
      validLabConfig(record);
}

template <typename FS>
bool loadLabConfigRecord(FS& fs, bool& scpi, bool& modbus) {
  scpi = modbus = false;
  // A pending update can include a request to stop an unauthenticated service.
  // Never fall back to the older enabled value after an interrupted transaction.
  if (fs.exists(LabConfigTemp)) return false;
  if (!fs.exists(LabConfigCurrent)) return true;
  LabConfigRecord record{};
  if (!readLabConfigRecord(fs, LabConfigCurrent, record)) return false;
  scpi = record.flags & 1;
  modbus = record.flags & 2;
  return true;
}

template <typename FS>
bool storeLabConfigRecord(FS& fs, bool scpi, bool modbus) {
  const auto desired = makeLabConfig(scpi, modbus);
  LabConfigRecord check{};
  if (!fs.exists(LabConfigTemp) && readLabConfigRecord(fs, LabConfigCurrent, check) &&
      check.flags == desired.flags) return true;
  auto file = fs.open(LabConfigTemp, "w");
  const bool written = file &&
      file.write(reinterpret_cast<const uint8_t*>(&desired), sizeof(desired)) == sizeof(desired);
  if (file) file.close();
  if (written && readLabConfigRecord(fs, LabConfigTemp, check) && check.flags == desired.flags &&
      fs.rename(LabConfigTemp, LabConfigCurrent) &&
      readLabConfigRecord(fs, LabConfigCurrent, check) && check.flags == desired.flags)
    return true;
  // Keep the pending record as an interruption marker; remove a potentially
  // stale committed record as well, even after unsuccessful verification.
  fs.remove(LabConfigCurrent);
  return false;
}

} // namespace riden
