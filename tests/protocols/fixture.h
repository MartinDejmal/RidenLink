#pragma once
#include "LabProtocols.h"

inline lab::Cache fixtureCache() {
    lab::Cache cache{};
    cache.version = "0.9.0-rc1";
    auto& s = cache.snapshot;
    s.model = 60062;
    s.serial = 0x1234abcd;
    s.firmwareVersion = 142;
    s.protocolVersion = 8;
    s.firmwareExtension = 0x7001;
    s.setVoltageMv = 12500;
    s.setCurrentMa = 1500;
    s.inputVoltageMv = 48000;
    s.outputVoltageMv = 12340;
    s.outputCurrentMa = 1234;
    s.outputPowerMw = 15230;
    s.stateRaw = 0x0100;
    s.outputEnabled = true;
    s.temperatureC = -2;
    s.externalTemperatureC = 24;
    s.externalTemperatureRead = true;
    s.externalTemperatureInRange = true;
    s.ovpMv = 62000;
    s.ocpMa = 6200;
    s.oppMw = 360000;
    cache.fastFresh = cache.settingsFresh = cache.slowFresh = true;
    return cache;
}
