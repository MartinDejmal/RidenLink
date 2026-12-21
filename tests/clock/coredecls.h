#pragma once
#include <functional>
using BoolCB = std::function<void(bool)>;
void settimeofday_cb(BoolCB callback);
