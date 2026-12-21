#pragma once
constexpr int WL_CONNECTED = 3;
struct FakeWiFi {
  int link = WL_CONNECTED;
  int status() const { return link; }
};
extern FakeWiFi WiFi;
