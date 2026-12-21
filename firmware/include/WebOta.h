#pragma once
#include <ESP8266WebServer.h>

namespace riden {
using WebOtaAuthorize = bool (*)(const String&, const String&, const String&,
                                 const String&, const String&);
void webOtaBegin(ESP8266WebServer& server, WebOtaAuthorize authorize, bool (*safe)());
void webOtaHandle();
}
