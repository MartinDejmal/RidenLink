#pragma once
// Host-only adapters. No network sockets, device access or real credentials.
#include <algorithm>
#include <cassert>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

struct String : std::string {
  using std::string::string;
  bool reserve(size_t n) { std::string::reserve(n); return true; }
  String(const std::string& value) : std::string(value) {}
  bool startsWith(const std::string& prefix) const { return find(prefix) == 0; }
  bool endsWith(const std::string& suffix) const {
    return size() >= suffix.size() && compare(size()-suffix.size(),suffix.size(),suffix)==0;
  }
  String substring(size_t start, size_t end=npos) const { return substr(start,end-start); }
  int indexOf(char c, size_t start=0) const {
    auto i=find(c,start);
    return i==npos ? -1 : int(i);
  }
  void remove(size_t start) { erase(start); }
  void trim() {
    erase(0,find_first_not_of(" \t\r\n"));
    erase(find_last_not_of(" \t\r\n")+1);
  }
  void toLowerCase() { for (char& c:*this) c=char(std::tolower((unsigned char)c)); }
  bool equalsIgnoreCase(String other) const {
    String value=*this;
    value.toLowerCase();
    other.toLowerCase();
    return value==other;
  }
  size_t write(uint8_t c) { push_back(char(c)); return 1; }
  size_t write(const uint8_t* buf, size_t n) { append((const char*)buf,n); return n; }
};

uint32_t clockMs=0;
uint32_t millis() { return clockMs; }
void yield() {}
constexpr int WIFI_OFF=0, HTTP_GET=1, HTTP_POST=2, HTTP_DELETE=3, HTTP_PUT=4;
struct {
  int mode=1;
  int getMode() const { return mode; }
  const auto& localIP() const { return *this; }
  String toString() const { return "192.0.2.10"; }
} WiFi;
struct {
  std::mt19937 generator{7};
  void random(uint8_t* ptr,size_t n) { while(n--) *ptr++=uint8_t(generator()); }
  bool erased=true;
  bool flashRead(uint32_t, uint32_t* p, size_t size) {
    memset(p,erased ? 0xff : 0,size);
    return true;
  }
} ESP;

struct WiFiClient {
  std::shared_ptr<String> wire;
  bool connected() { return bool(wire); }
  void setTimeout(unsigned) {}
  size_t write(const uint8_t* bytes,size_t length) { return wire->write(bytes,length); }
  void stop(unsigned) { wire.reset(); }
};
struct ESP8266WebServer {
  WiFiClient socket;
  WiFiClient& client() { return socket; }
  std::map<std::pair<int,String>,std::function<void()>> routes;
  std::map<String,String> headers, response;
  String body, result;
  int code=0;
  bool persistent=true;
  void keepAlive(bool enabled) { persistent=enabled; }
  void collectHeaders(const char**,size_t) {}
  void on(String path,int method,std::function<void()> handler) { routes[{method,path}]=handler; }
  String hostHeader() { return WiFi.toString(); }
  String header(String name) { return hasHeader(name) ? headers.at(name) : String(); }
  bool hasHeader(String name) { return headers.count(name)>0; }
  String arg(const char*) { return body; }
  void sendHeader(String name,String value) { response[name]=value; }
  void send(int status,const char*,String data) { code=status; result=data; }
};

constexpr uint32_t FS_PHYS_SIZE=1024*1024, FS_PHYS_ADDR=0, FS_PHYS_PAGE=256, FS_PHYS_BLOCK=8192;
namespace littlefs_impl { struct LittleFSImpl { LittleFSImpl(int,int,int,int,int) {} }; }
using FSImplPtr=std::unique_ptr<littlefs_impl::LittleFSImpl>;
struct LittleFSConfig { explicit LittleFSConfig(bool automatic) { assert(!automatic); } };
using Bytes=std::vector<uint8_t>;
struct File {
  Bytes* data;
  explicit operator bool() const { return data!=nullptr; }
  size_t size() const { return data->size(); }
  size_t read(uint8_t* ptr,size_t n) {
    assert(n==size());
    memcpy(ptr,data->data(),n);
    return n;
  }
  size_t write(const uint8_t* ptr,size_t n) { data->assign(ptr,ptr+n); return n; }
  void close() {}
};
struct FS {
  std::map<String,Bytes> files;
  bool mounted=false;
  String failRename;
  explicit FS(FSImplPtr) {}
  void setConfig(LittleFSConfig) {}
  bool begin() const { return mounted; }
  bool format() {
    assert(ESP.erased);
    ESP.erased=false;
    files.clear();
    return mounted=true;
  }
  File open(String path,String mode) {
    if(mode=="r" && !files.count(path)) return {nullptr};
    return {&files[path]};
  }
  bool rename(String from,String to) {
    if(to==failRename) return false;
    files[to]=files.at(from);
    files.erase(from);
    return true;
  }
};
