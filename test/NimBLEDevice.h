#pragma once

#include <cstdint>
#include <string>
#include <vector>

#define NIMBLE_MAX_CONNECTIONS 1
#define BLE_HS_IO_NO_INPUT_OUTPUT 3
#define ESP_PWR_LVL_P9 9

struct NimBLEUUID {
  std::string uuid;
  NimBLEUUID(const char* u = "") : uuid(u ? u : "") {}
  bool equals(const NimBLEUUID& o) const { return uuid == o.uuid; }
};

struct NimBLEAddress {
  std::string addr;
  NimBLEAddress(const std::string& a = "") : addr(a) {}
  std::string toString() const { return addr; }
};

struct NimBLEAdvertisedDevice {
  std::string name;
  NimBLEAddress addr;
  int rssi = -55;
  uint16_t appearance = 0x03C4;
  bool advertisesHid = true;

  std::string getName() const { return name; }
  NimBLEAddress getAddress() const { return addr; }
  int getRSSI() const { return rssi; }
  uint16_t getAppearance() const { return appearance; }
  bool isAdvertisingService(const NimBLEUUID& u) const { return advertisesHid && u.uuid == "1812"; }
};

struct NimBLEScanResults {};

class NimBLEClientCallbacks {
public:
  virtual ~NimBLEClientCallbacks() = default;
  virtual void onConnect(class NimBLEClient*) {}
  virtual void onDisconnect(class NimBLEClient*) {}
  virtual uint32_t onPassKeyRequest() { return 0; }
  virtual bool onConfirmPIN(uint32_t) { return true; }
};

class NimBLEAdvertisedDeviceCallbacks {
public:
  virtual ~NimBLEAdvertisedDeviceCallbacks() = default;
  virtual void onResult(NimBLEAdvertisedDevice*) {}
};

struct NimBLERemoteCharacteristic {
  NimBLEUUID uuid;
  bool notifyCap = true;
  bool readCap = true;
  uint8_t mockVal = 85;
  NimBLEUUID getUUID() const { return uuid; }
  bool canNotify() const { return notifyCap; }
  bool canRead() const { return readCap; }
  bool subscribe(bool, void (*)(NimBLERemoteCharacteristic*, uint8_t*, size_t, bool), bool) { return true; }
  template <typename T> T readValue() const { return (T)mockVal; }
};

struct NimBLERemoteService {
  std::vector<NimBLERemoteCharacteristic*> chars;
  const std::vector<NimBLERemoteCharacteristic*>* getCharacteristics(bool) { return &chars; }
  NimBLERemoteCharacteristic* getCharacteristic(const NimBLEUUID& u) {
    for (auto* c : chars) if (c->uuid.equals(u)) return c;
    return nullptr;
  }
};

class NimBLEClient {
public:
  NimBLEAddress peerAddr;
  bool connState = false;
  bool connectShouldFail = false;
  bool secureShouldFail = false;
  NimBLEClientCallbacks* cbs = nullptr;
  NimBLERemoteService hidSvc;
  NimBLERemoteService batSvc;
  NimBLERemoteCharacteristic reportChar{NimBLEUUID("2A4D"), true, false, 0};
  NimBLERemoteCharacteristic batChar{NimBLEUUID("2A19"), false, true, 75};

  NimBLEClient() {
    hidSvc.chars.push_back(&reportChar);
    batSvc.chars.push_back(&batChar);
  }
  void setClientCallbacks(NimBLEClientCallbacks* c, bool) { cbs = c; }
  void setConnectionParams(uint16_t, uint16_t, uint16_t, uint16_t) {}
  void updateConnParams(uint16_t, uint16_t, uint16_t, uint16_t) {}
  void setConnectTimeout(uint8_t) {}
  bool isConnected() const { return connState; }
  bool connect(NimBLEAdvertisedDevice* dev) {
    if (connectShouldFail) return false;
    peerAddr = dev->getAddress();
    connState = true;
    if (cbs) cbs->onConnect(this);
    return true;
  }
  bool secureConnection() { return !secureShouldFail; }
  void disconnect() {
    connState = false;
    if (cbs) cbs->onDisconnect(this);
  }
  NimBLERemoteService* getService(const NimBLEUUID& u) {
    if (u.uuid == "1812") return &hidSvc;
    if (u.uuid == "180F") return &batSvc;
    return nullptr;
  }
};

struct NimBLEScan {
  bool running = false;
  NimBLEAdvertisedDeviceCallbacks* cbs = nullptr;
  void clearResults() {}
  void setAdvertisedDeviceCallbacks(NimBLEAdvertisedDeviceCallbacks* c, bool) { cbs = c; }
  void setInterval(uint16_t) {}
  void setWindow(uint16_t) {}
  void setActiveScan(bool) {}
  void start(uint32_t, void (*)(NimBLEScanResults), bool) { running = true; }
  void stop() { running = false; }
};

class NimBLEDevice {
public:
  static bool& initialized() { static bool v = false; return v; }
  static int& bondsDeletedCount() { static int v = 0; return v; }
  static NimBLEScan& scanObj() { static NimBLEScan v; return v; }
  static std::vector<NimBLEClient*>& clients() { static std::vector<NimBLEClient*> v; return v; }

  static void resetMock() {
    for (auto* c : clients()) delete c;
    clients().clear();
    initialized() = false;
    bondsDeletedCount() = 0;
    scanObj().running = false;
  }
  static void init(const std::string&) { initialized() = true; }
  static void setSecurityAuth(bool, bool, bool) {}
  static void setSecurityIOCap(uint8_t) {}
  static void setPower(int) {}
  static void deleteAllBonds() { bondsDeletedCount()++; }
  static NimBLEScan* getScan() { return &scanObj(); }
  static size_t getClientListSize() { return clients().size(); }
  static std::vector<NimBLEClient*>* getClientList() { return &clients(); }
  static NimBLEClient* getClientByPeerAddress(const NimBLEAddress& a) {
    for (auto* c : clients()) if (c->peerAddr.addr == a.addr) return c;
    return nullptr;
  }
  static NimBLEClient* getDisconnectedClient() {
    for (auto* c : clients()) if (!c->isConnected()) return c;
    return nullptr;
  }
  static NimBLEClient* createClient() {
    if (clients().size() >= NIMBLE_MAX_CONNECTIONS) return nullptr;
    auto* c = new NimBLEClient();
    clients().push_back(c);
    return c;
  }
  static void deleteClient(NimBLEClient* c) {
    for (auto it = clients().begin(); it != clients().end(); ++it) {
      if (*it == c) {
        delete *it;
        clients().erase(it);
        return;
      }
    }
  }
};
