#include "NetworkConfig.h"
#include <cassert>
#include <string>

int main() {
  using namespace riden;
  NetworkConfig c{};
  assert(makeNetwork(c, "SSID", "password123", "ridenlink"));
  assert(validNetwork(c));
  assert(!makeNetwork(c, "", "password123", "ridenlink"));
  assert(!makeNetwork(c, "SSID", "short", "ridenlink"));
  assert(!makeNetwork(c, "SSID", "password123", "-ridenlink"));
  assert(!makeNetwork(c, "SSID", "password123", "ridenlink-"));
  assert(!makeNetwork(c, "SSID", "password123", "RidenLink"));
  assert(!makeNetwork(c, "SSID", "password123", "localhost.local"));
  assert(!makeNetwork(c, std::string(33, 'a').c_str(), "password123", "ridenlink"));
  assert(makeNetwork(c, std::string(32, 'a').c_str(), std::string(64, '0').c_str(), std::string(32, 'a').c_str()));
  assert(validNetwork(c));
  assert(!makeNetwork(c, "SSID", std::string(64, 'g').c_str(), "ridenlink"));
  assert(!makeNetwork(c, "SSID", std::string(65, '1').c_str(), "ridenlink"));
  assert(makeNetwork(c, "SSID", "", "ridenlink"));
  assert(validNetwork(c));
  c.hostname[0] = 'x';
  assert(!validNetwork(c));
  c.checksum = networkChecksum(&c, offsetof(NetworkConfig, checksum));
  assert(validNetwork(c));
  c.ssid[32] = 'a';
  c.checksum = networkChecksum(&c, offsetof(NetworkConfig, checksum));
  assert(!validNetwork(c));
}
