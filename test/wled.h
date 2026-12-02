#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

// Minimal Arduino String mock
class String {
public:
  std::string s;
  String() = default;
  String(const char* c) : s(c ? c : "") {}
  String(const std::string& st) : s(st) {}
  String(int v) : s(std::to_string(v)) {}
  String(unsigned int v) : s(std::to_string(v)) {}
  String(long v) : s(std::to_string(v)) {}
  String(unsigned long v) : s(std::to_string(v)) {}
  String(uint8_t v) : s(std::to_string(v)) {}
  String(uint16_t v) : s(std::to_string(v)) {}
  const char* c_str() const { return s.c_str(); }
  size_t length() const { return s.size(); }
  void toLowerCase() {
    for (auto& ch : s) ch = (char)tolower((unsigned char)ch);
  }
  int indexOf(const char* sub) const {
    auto pos = s.find(sub);
    return pos == std::string::npos ? -1 : (int)pos;
  }
  bool equalsIgnoreCase(const String& o) const {
    if (s.size() != o.s.size()) return false;
    for (size_t i = 0; i < s.size(); i++) {
      if (tolower((unsigned char)s[i]) != tolower((unsigned char)o.s[i])) return false;
    }
    return true;
  }
  bool equalsIgnoreCase(const char* o) const { return equalsIgnoreCase(String(o)); }
  String operator+(const String& o) const { return String(s + o.s); }
  String operator+(const char* o) const { return String(s + (o ? o : "")); }
  String& operator+=(const String& o) { s += o.s; return *this; }
  String& operator+=(const char* o) { if (o) s += o; return *this; }
  bool operator==(const String& o) const { return s == o.s; }
};
inline String operator+(const char* a, const String& b) { return String(std::string(a ? a : "") + b.s); }

using std::min;
using std::max;

template <typename T, typename Lo, typename Hi>
inline T constrain(T v, Lo lo, Hi hi) {
  if (v < (T)lo) return (T)lo;
  if (v > (T)hi) return (T)hi;
  return v;
}

inline long map(long x, long in_min, long in_max, long out_min, long out_max) {
  if (in_max == in_min) return out_min;
  return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

static uint32_t g_mockMillis = 0;
inline uint32_t millis() { return g_mockMillis; }
inline long random(long lo, long hi) {
  if (hi <= lo) return lo;
  return lo + (std::rand() % (hi - lo));
}

inline uint8_t beatsin8_t(uint8_t, uint8_t lo, uint8_t hi) { return (uint8_t)((lo + hi) / 2); }
inline constexpr uint32_t RGBW32(uint8_t r, uint8_t g, uint8_t b, uint8_t w) {
  return ((uint32_t)w << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

struct CRGB { uint8_t r = 0, g = 0, b = 0; };
struct CHSV {
  uint8_t h, s, v;
  CHSV(uint8_t hh, uint8_t ss, uint8_t vv) : h(hh), s(ss), v(vv) {}
  operator CRGB() const { return CRGB{h, s, v}; }
};

using BaseType_t = int;
#define pdPASS 1
static int g_mockTasksSpawned = 0;
inline void vTaskDelete(void*) {}
inline BaseType_t xTaskCreatePinnedToCore(void (*fn)(void*), const char*, uint32_t, void* param, int, void*, int) {
  g_mockTasksSpawned++;
  fn(param);
  return pdPASS;
}

struct MockWiFi {
  bool sleepEnabled = false;
  void setSleep(bool en) { sleepEnabled = en; }
};
static MockWiFi WiFi;
#define WIFI_PS_MIN_MODEM 1
static int g_mockWifiPs = 0;
inline void esp_wifi_set_ps(int ps) { g_mockWifiPs = ps; }

// Minimal ArduinoJson v6 mock supporting nested JsonObject conversion
struct JsonObject;
struct JsonArray;

struct JsonData {
  bool isNullVal = true;
  bool boolVal = false;
  int64_t intVal = 0;
  String strVal;
  std::map<std::string, std::shared_ptr<JsonData>> children;
  std::vector<std::shared_ptr<JsonData>> arrItems;
};

struct JsonArray;

struct JsonObject {
  std::shared_ptr<JsonData> data;
  JsonObject(std::shared_ptr<JsonData> d = std::make_shared<JsonData>()) : data(d) {
    if (data && data->isNullVal) data->isNullVal = false;
  }
  static JsonObject makeNull() {
    auto d = std::make_shared<JsonData>();
    d->isNullVal = true;
    JsonObject o;
    o.data = d;
    return o;
  }
  bool isNull() const { return !data || data->isNullVal; }
  bool containsKey(const char* k) const { return data && data->children.count(k) > 0 && !data->children[k]->isNullVal; }
  struct Proxy {
    std::shared_ptr<JsonData> node;
    bool isNull() const { return !node || node->isNullVal; }
    bool operator|(bool def) const { return isNull() ? def : node->boolVal; }
    operator JsonObject() const {
      if (isNull()) return JsonObject::makeNull();
      JsonObject o;
      o.data = node;
      return o;
    }
    template <typename T> T as() const;
    Proxy& operator=(bool v) { node->isNullVal = false; node->boolVal = v; node->intVal = v ? 1 : 0; return *this; }
    Proxy& operator=(int v) { node->isNullVal = false; node->intVal = v; node->boolVal = (v != 0); return *this; }
    Proxy& operator=(long v) { node->isNullVal = false; node->intVal = v; node->boolVal = (v != 0); return *this; }
    Proxy& operator=(unsigned int v) { node->isNullVal = false; node->intVal = v; node->boolVal = (v != 0); return *this; }
    Proxy& operator=(unsigned long v) { node->isNullVal = false; node->intVal = v; node->boolVal = (v != 0); return *this; }
    Proxy& operator=(uint16_t v) { node->isNullVal = false; node->intVal = v; node->boolVal = (v != 0); return *this; }
    Proxy& operator=(uint8_t v) { node->isNullVal = false; node->intVal = v; node->boolVal = (v != 0); return *this; }
    Proxy& operator=(const char* v) { node->isNullVal = false; node->strVal = v ? v : ""; return *this; }
    Proxy& operator=(const String& v) { node->isNullVal = false; node->strVal = v; return *this; }
  };
  Proxy operator[](const char* k) {
    if (!data->children.count(k)) {
      auto d = std::make_shared<JsonData>();
      d->isNullVal = true;
      data->children[k] = d;
    }
    return Proxy{data->children[k]};
  }
  JsonObject createNestedObject(const char* k) {
    auto d = std::make_shared<JsonData>();
    d->isNullVal = false;
    data->children[k] = d;
    JsonObject o;
    o.data = d;
    return o;
  }
  JsonArray createNestedArray(const char* k);
  JsonArray createNestedArray(const String& k);
};

template <> inline bool JsonObject::Proxy::as<bool>() const { return node->boolVal; }
template <> inline String JsonObject::Proxy::as<String>() const { return node->strVal; }
template <> inline int JsonObject::Proxy::as<int>() const { return (int)node->intVal; }

struct JsonArray {
  std::shared_ptr<JsonData> data;
  void add(const String& v) {
    auto d = std::make_shared<JsonData>();
    d->isNullVal = false;
    d->strVal = v;
    data->arrItems.push_back(d);
  }
  void add(const char* v) { add(String(v)); }
  JsonObject createNestedObject() {
    auto d = std::make_shared<JsonData>();
    d->isNullVal = false;
    data->arrItems.push_back(d);
    JsonObject o;
    o.data = d;
    return o;
  }
};

inline JsonArray JsonObject::createNestedArray(const char* k) {
  auto d = std::make_shared<JsonData>();
  d->isNullVal = false;
  data->children[k] = d;
  return JsonArray{d};
}
inline JsonArray JsonObject::createNestedArray(const String& k) {
  return createNestedArray(k.c_str());
}

template <typename T>
inline void getJsonValue(const JsonObject::Proxy& v, T& out) {
  if (!v.isNull()) out = (T)v.node->intVal;
}
inline void getJsonValue(const JsonObject::Proxy& v, bool& out) {
  if (!v.isNull()) out = v.node->boolVal;
}
inline void getJsonValue(const JsonObject::Proxy& v, String& out) {
  if (!v.isNull()) out = v.node->strVal;
}

#define FX_MODE_STATIC 0
#define CALL_MODE_DIRECT_CHANGE 1
#define USERMOD_ID_UNSPECIFIED 0

static bool noWifiSleep = true;
static bool configNeedsWrite = false;
static bool nightlightActive = false;
static uint8_t bri = 128;
static uint8_t effectCurrent = 0;
static uint8_t effectPalette = 0;
static uint8_t effectSpeed = 128;
static uint8_t effectIntensity = 128;
static uint8_t currentPreset = 1;
static bool g_powerOn = true;
static int g_colorUpdatedCalls = 0;
static int g_applyPresetLast = -1;

inline void toggleOnOff() { g_powerOn = !g_powerOn; }
inline void applyPreset(uint8_t p) { currentPreset = p; g_applyPresetLast = p; }
inline void colorUpdated(uint8_t) { g_colorUpdatedCalls++; }
inline size_t getPaletteCount() { return 72; }

struct Segment {
  uint8_t mode = 0;
  uint8_t palette = 0;
  uint8_t speed = 128;
  uint8_t intensity = 128;
  uint32_t colors[3] = {0, 0, 0};
  Segment& setMode(uint8_t m) { mode = m; return *this; }
  Segment& setPalette(uint8_t p) { palette = p; return *this; }
  Segment& setColor(uint8_t slot, uint32_t c) { if (slot < 3) colors[slot] = c; return *this; }
  uint32_t color_from_palette(uint16_t idx, bool, bool, uint8_t, uint8_t pbri = 255) const {
    return RGBW32((uint8_t)((idx + 40) & 0xFF), (uint8_t)(pbri / 2), (uint8_t)(255 - (idx & 0xFF)), 0);
  }
};

struct MockStrip {
  bool isMatrix = true;
  bool updating = false;
  int triggerCount = 0;
  uint32_t fb[8][32] = {{0}};
  uint32_t linear[256] = {0};
  Segment mainSeg;

  bool isUpdating() const { return updating; }
  void trigger() { triggerCount++; }
  uint16_t getLengthTotal() const { return 256; }
  uint8_t getModeCount() const { return 180; }
  Segment& getMainSegment() { return mainSeg; }
  void setPixelColorXY(uint16_t x, uint16_t y, uint32_t c) {
    if (x < 32 && y < 8) fb[y][x] = c;
  }
  void setPixelColor(uint16_t idx, uint32_t c) {
    if (idx < 256) linear[idx] = c;
  }
};
static MockStrip strip;

class Usermod {
public:
  virtual ~Usermod() = default;
  virtual void setup() {}
  virtual void loop() {}
  virtual void handleOverlayDraw() {}
  virtual void addToJsonInfo(JsonObject&) {}
  virtual void addToJsonState(JsonObject&) {}
  virtual void readFromJsonState(JsonObject&) {}
  virtual void addToConfig(JsonObject&) {}
  virtual bool readFromConfig(JsonObject&) { return false; }
  virtual uint16_t getId() { return 0; }
};
