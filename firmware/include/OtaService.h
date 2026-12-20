#pragma once

namespace riden {

// Configure once in setup(); the listener starts when Wi-Fi has an address.
void otaBegin(const char* hostname);

// Call on every pass through loop(), including when Wi-Fi is disconnected.
void otaHandle();

// True while an authenticated update is being processed.
bool otaBusy();

// True when the signed OTA service has been configured and Wi-Fi is connected.
bool otaReady();

}  // namespace riden
