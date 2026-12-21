#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#define F(s) s
class String : public std::string {
public:
  using std::string::string;
  String() = default;
  explicit String(uint32_t n) : std::string(std::to_string(n)) {}
  explicit String(unsigned long long n) : std::string(std::to_string(n)) {}
  void toCharArray(char* out, unsigned count) const {
    std::strncpy(out, c_str(), count);
    out[count-1] = '\0';
  }
};
uint32_t millis();
void setTZ(const char* zone);
