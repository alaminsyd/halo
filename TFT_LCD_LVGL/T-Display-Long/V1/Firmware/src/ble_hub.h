#pragma once

#include <stdint.h>

#include "readings.h"

// BLE side of HALO, two roles in one Bluedroid stack:
//  1. Peripheral: GATT service aa9ecd19-... with every reading plus an
//     advertised packed snapshot (ESPHome proxies / HA Bluetooth).
//  2. Proxy: continuous scan whose advertisements are published over MQTT
//     (halo/<id>/ble), and a GATT client that polls the characteristics of
//     settings().bleProxyMacs and publishes them to halo/<id>/ble/<mac>.
// The HA custom integration halo_ble_proxy injects the forwarded
// advertisements into HA's Bluetooth manager and turns the characteristic
// topics into sensors.
class BleHub {
 public:
  void begin();
  void poll();
  void apply();  // reconcile the running adapter with the setting
  bool advertising() const { return advOn_; }
  bool scanning() const { return scanOn_; }
  // Distinct MACs seen by the proxy scan and retained in the snapshot slots.
  int discoveredCount() const;

  struct SeenDevice {
    char mac[18];
    char name[32];
    int rssi;
    uint32_t seenMs;
  };
  static constexpr int kSeenMax = 256;
  // Copy the currently retained scan slots into out (most-recent first).
  int seenDevices(SeenDevice* out, int maxOut) const;
  // Copy up to maxOut slots starting at recency offset `start` (0 = newest).
  int seenDevicesRange(int start, int maxOut, SeenDevice* out) const;
  void ensureSlots();
  void loadHistPersist();
  void saveHistPersist();
  struct SeenHistory {
    uint32_t firstSeenMs;
    uint8_t count;
    uint8_t head;
    int8_t rssi[24];
  };
  // Full slot details (including raw advertisement bytes) for one MAC.
  bool seenDeviceInfo(const char* mac, SeenDevice* out, uint8_t* rawOut, uint8_t* rawLenOut,
                      SeenHistory* histOut = nullptr) const;

 private:
  void startStack();
  void startAdv();
  void pushReadings(const Readings& r);
  void startScan();
  void publishAdvChunk();
  void gattStep();

  bool stackUp_ = false;
  bool advOn_ = false;
  bool scanOn_ = false;
  uint32_t lastPushMs_ = 0;
  uint32_t lastSeenMs_ = 0;
  uint32_t lastAdvSnapMs_ = 0;
  uint32_t lastChunkMs_ = 0;
  uint32_t snapTs_ = 0;
  int snapCursor_ = 0;
  int snapPart_ = 0;
  int prevChunks_ = 0;
  bool snapActive_ = false;
  bool legacyCleared_ = false;
  bool histLoaded_ = false;
  uint32_t lastHistSaveMs_ = 0;
  uint8_t histBank_ = 1;
  uint32_t lastGattTryMs_ = 0;
  int gattNext_ = 0;
  void* server_ = nullptr;  // BLEServer*
  void* svc_ = nullptr;     // BLEService*
  void* adv_ = nullptr;     // BLEAdvertising*
  void* scan_ = nullptr;    // BLEScan*
  void* client_ = nullptr;  // BLEClient*
  void* chr_[21] = {};      // BLECharacteristic*, 19 values + snapshot + status
};

BleHub& ble();