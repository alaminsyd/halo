#pragma once

#include <stdint.h>

// Persisted setup. Temperature unit values match the ESPHome select options.
enum TempUnit : uint8_t { TEMP_F = 0, TEMP_C = 1, TEMP_K = 2 };

struct Settings {
  char deviceName[48];    // HA discovery name; empty = "Halo Air Quality Sensor"
  char wifiSsid[33];
  char wifiPass[65];
  char wifiSsid2[33];  // preferred network (home Wi-Fi); wifiSsid is the mobile hotspot
  char wifiPass2[65];
  char wifiSsid3[33];  // hotel Wi-Fi SSID (office builds only)
  char wifiPass3[65];
  char wifiSsid4[33];  // custom network entered on the touch UI
  char wifiPass4[65];
  uint8_t wifiMode;    // 0 = auto, 1 = home only, 2 = hotspot only, 3 = hotel only, 4 = custom only
  char mqttHost[64];    // local broker (LAN), used on home Wi-Fi (slot 0)
  uint16_t mqttPort;
  char mqttUser[33];
  char mqttPass[65];
  char remoteMqttHost[64];  // remote broker (public IP/hostname), other slots
  uint16_t remoteMqttPort;
  char remoteMqttUser[33];
  char remoteMqttPass[65];
  char tz[48];
  uint8_t tempUnit;
  bool clock24h;
  float sen55TempOffset;
  float sen55HumOffset;
  float no2Offset;
  float tempBias;
  float humBias;
  float gasBias[7];
  bool co2Asc;
  bool startupBlink;
  bool ringOn;  // last ring-light power state, restored at boot
  uint8_t ringBrightness;  // last ring-light brightness (0-255), restored at boot
  bool batteryFitted;  // SY6970: keep the battery path and charging on
  uint8_t backlight;
  bool historyEnabled;
  uint16_t historyIntervalS;
  float historyDays;
  bool pageRotation;
  uint16_t pageIntervalS;
  bool nightMode;
  float nightLat;  // NAN = estimate from the timezone
  float nightLon;
  char place[48];  // "City, Region" from the lookup; the weather screen shows the city. Empty = use the timezone name
  uint16_t nightStartMin;  // minutes after local midnight; 0xFFFF = follow sunset/sunrise
  uint16_t nightEndMin;
  bool bleEnabled;       // BLE advertisement/service (broadcast on)
  bool bleProxyEnabled;  // BLE scanning + GATT proxy polling
  char bleProxyMacs[48];  // comma-separated MACs the BLE proxy GATT-polls
  char portalUser[33];    // captive-portal login (hotel Wi-Fi), empty = skip
  char portalPass[33];

  void defaults();
  void load();
  void save() const;

  const char* tempUnitName() const;
  void setTempUnitName(const char* name);
};

Settings& settings();
