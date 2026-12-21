#pragma once
#include <algorithm>
#include <cstdint>
#include <cctype>
#include <functional>
#include <string>
#include <vector>

#define F(x) x
constexpr int HTTP_GET = 1;
struct String : std::string {
    using std::string::string;
    String() = default;
    String(const std::string& value) : std::string(value) {}
    bool isEmpty() const { return empty(); }
    bool startsWith(const std::string& value) const { return find(value) == 0; }
    bool endsWith(const std::string& value) const {
        return size() >= value.size() && compare(size() - value.size(), value.size(), value) == 0;
    }
    String substring(size_t start, size_t end = npos) const { return substr(start, end - start); }
    int indexOf(char c) const {
        auto i = find(c);
        return i == npos ? -1 : int(i);
    }
    bool concat(char c) { push_back(c); return true; }
    void trim() {
        const auto first = find_first_not_of(' ');
        if (first == npos) { clear(); return; }
        erase(find_last_not_of(' ') + 1);
        erase(0, first);
    }
    void toLowerCase() {
        for (auto& c : *this) c = char(std::tolower(static_cast<unsigned char>(c)));
    }
};
inline String operator+(const std::string& value, size_t number) {
    return value + std::to_string(number);
}
extern uint32_t clockMs;
inline uint32_t millis() { return clockMs; }
inline void yield() { ++clockMs; }

struct WiFiClient {
    std::string input, output;
    size_t cursor = 0;
    bool live = true;
    explicit WiFiClient(std::string request) : input(std::move(request)) {}
    bool connected() { return live; }
    int available() { return int(input.size() - cursor); }
    int read(uint8_t* data, size_t count) {
        count = std::min(count, size_t(available()));
        std::copy_n(input.begin() + cursor, count, data);
        cursor += count;
        return int(count);
    }
    void print(const std::string& value) { output += value; }
    void print(size_t value) { output += std::to_string(value); }
    void flush(unsigned) {}
};
struct FakeESP {
    size_t capacity = 8192;
    bool restarted = false;
    size_t getFreeSketchSpace() { return capacity; }
    void restart() { restarted = true; }
};
extern FakeESP ESP;

struct ESP8266WebServer {
    enum ClientFuture { CLIENT_REQUEST_CAN_CONTINUE, CLIENT_MUST_STOP };
    using ContentTypeFunction = String (*)(const String&);
    std::function<ClientFuture(const String&, const String&, WiFiClient*, ContentTypeFunction)> hook;
    void addHook(decltype(hook) value) { hook = std::move(value); }
    std::function<void()> status;
    void on(const char*, int, std::function<void()> value) { status = std::move(value); }
    void sendHeader(const char*, const char*) {}
    void send(int, const char*, const String&) {}
};
