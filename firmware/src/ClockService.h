#pragma once
#include <Arduino.h>

namespace riden {
void clockBegin();
void clockTick();
String clockJson();
bool clockConfigure(const String& server, const String& zone);
bool clockSetUtc(uint32_t seconds);
}
