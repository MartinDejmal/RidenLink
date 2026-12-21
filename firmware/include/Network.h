#pragma once
void networkBegin();
void networkHandle();
const char* networkHostname();
const char* networkSsid();
const char* networkState();
bool networkSetupActive();
bool networkTestActive();
bool networkChangeQueued();
void networkResponseSent();
bool networkChange(const char* ssid, const char* password, const char* hostname);

bool loadLabConfig(bool& scpi, bool& modbus);
bool storeLabConfig(bool scpi, bool modbus);
