#include <Arduino.h>
#include <EEPROM.h>
#include <ESP8266WiFi.h>
#include "Network.h"
#include "riden_build.h"

namespace {
struct Network {
  uint32_t magic;
  char ssid[33];
  char password[64];
  uint32_t checksum;
};
constexpr uint32_t marker = 0x524c4e31;
uint32_t checksum(const Network& c) {
  // Accidental corruption check only.
  const auto* data = reinterpret_cast<const uint8_t*>(&c);
  uint32_t value = 2166136261u;
  for (size_t i = 0; i < offsetof(Network, checksum); ++i) value = (value ^ data[i])*16777619u;
  return value;
}
bool valid(const Network& c) {
  return c.magic == marker && c.checksum == checksum(c) &&
         c.ssid[0] && !c.ssid[32] && !c.password[63] && strlen(c.password) >= 8;
}
bool configured = false;
uint32_t lastRetry = 0;
void connectTo(const Network& c) {
  WiFi.mode(WIFI_STA);
  WiFi.hostname("ridenlink");
  WiFi.setAutoReconnect(true);
  WiFi.begin(c.ssid, c.password);
  configured = true;
  lastRetry = millis();
}

#if RIDEN_BENCH
void command(char* line) {
  if (!strcmp(line, "RL?")) {
    Serial.printf("RL1 %s %06x %s\n", RIDEN_VERSION, ESP.getChipId(), WiFi.localIP().toString().c_str());
    return;
  }
  if (strncmp(line, "RL1\t", 4)) return;
  char* name = line+4;
  char* pass = strchr(name,'\t');
  if (!pass) return;
  *pass++ = 0;
  if (!*name || strlen(name)>32 || strlen(pass)<8 || strlen(pass)>63 || strchr(pass,'\t')) return;
  Network c{};
  c.magic = marker;
  strcpy(c.ssid,name);
  strcpy(c.password,pass);
  c.checksum = checksum(c);
  EEPROM.put(0,c);
  if (!EEPROM.commit()) {
    Serial.println("RL1 SAVE FAILED");
    return;
  }
  Serial.println("RL1 SAVED");
  connectTo(c);
}
#endif
}
void networkBegin() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_OFF);
  EEPROM.begin(sizeof(Network));
  Network c{};
  EEPROM.get(0,c);
  if (valid(c)) connectTo(c);
}

void networkHandle() {
#if RIDEN_BENCH
  static char line[104];
  static size_t length = 0;
  for (int i=0; i<128 && Serial.available(); ++i) {
    const int ch = Serial.read();
    if (ch == '\n') {
      if (length < sizeof(line)) {
        line[length] = 0;
        command(line);
      }
      memset(line,0,sizeof(line));
      length = 0;
    } else if (ch <= 0 || ch == '\r') {
      length = sizeof(line);
    } else if (length < sizeof(line)) {
      line[length++] = char(ch);
    }
  }
#endif
  if (configured && WiFi.status()!=WL_CONNECTED && uint32_t(millis()-lastRetry)>30000) {
    lastRetry = millis();
    WiFi.reconnect();
  }
}
