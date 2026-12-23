#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h>
#include <WebServer.h>
#include <WiFi.h>

#include "captive_portal.h"

class NetworkService {
 public:
  void begin();
  void loop();
  bool wifiConnected() const;
  bool mqttConnected();
  bool mqttConfigured() const;
  const char* ip() const { return ip_; }
  const char* hostname() const { return hostname_; }
  const char* root() const { return root_; }
  const char* deviceId() const { return deviceId_; }
  bool publishBle(const char* topic, const char* payload) {
    return mqtt_.publish(topic, payload, true);
  }
  bool takeReboot();
  void requestReboot() { reboot_ = true; }
  void publishTelemetry();
  void publishAlert();  // retained <id>/alert {locked, message}
  void forgetWifi();
  // Captive-portal login status: 0 idle, 1 online, 2 login ok, 3 failed.
  int portalState() const { return (int)captive().state(); }
  // Temporarily free the MQTT-over-TLS session's mbedTLS buffers so an
  // HTTPS fetch can do its handshake on this RAM-tight chip.
  void tlsBorrow();
  void tlsRelease();
  // Re-apply settings().wifiMode and reconnect (called from the WIFI page).
  void applyWifiMode();
  bool wifiRadioOn() const { return !wifiOff_; }
  void setWifiRadio(bool on);
  // Home Wi-Fi (slot 0) talks directly to the LAN broker; every other
  // network uses the secured remote tunnel. Home builds are always direct.
  bool directMqtt() const;

 private:
  void startAp();
  void stopAp();
  void onStaReady();
  void wifiBeginSlot(uint8_t slot);
  int nextAutoSlot(uint8_t current) const;
  void doWifiScan();
  void publishWifi();
  void connectMqtt();
  void publishDiscovery();
  void publishStates(bool force = false);
  void publishRing();
  void publishBacklight();
  void onMqtt(char* topic, uint8_t* payload, unsigned int length);
  void handleCmd(const char* cmd, const char* body);
  void sendSetup();
  void sendStatus();
  void appendRingForm(String& page);
  String nightStatus();
  void handleSave();
  void handleRing();
  void handleUpdate();
  void handleApi();
  void refreshLatest();
  void installFirmware();
  void publishFirmwareUpdate();
  void sendUpdatePage(const char* heading, const char* message);
  bool publish(const char* topic, const char* payload, bool retain);
  void addDevice(JsonDocument& doc);
  static void mqttTrampoline(char* topic, uint8_t* payload, unsigned int length);

  static NetworkService* instance_;

  WiFiClient wifiClient_;
  WiFiClientSecure mqttTlsClient_;  // used when the MQTT port is 8883
  PubSubClient mqtt_;
  WebServer server_{80};
  DNSServer dns_;

  char deviceId_[20] = {};
  char hostname_[20] = {};
  char root_[40] = {};
  char statusTopic_[48] = {};
  char cmdFilter_[48] = {};
  char ip_[16] = "--";

  bool staReady_ = false;
  bool wifiOff_ = false;
  bool apOn_ = false;
  bool reboot_ = false;
  bool discoverySent_ = false;
  bool haBirth_ = false;
  bool updateKnown_ = false;
  bool installRequested_ = false;
  bool updating_ = false;
  int tlsBorrowed_ = 0;  // nesting counter: main loop reconnects at 0
  uint32_t lastMqttTryMs_ = 0;
  uint32_t lastStateMs_ = 0;
  uint32_t lastResyncMs_ = 0;
  uint32_t lastDiscoveryMs_ = 0;
  uint32_t wifiDownSince_ = 0;
  uint32_t wifiRetryMs_ = 0;
  uint8_t wifiSlot_ = 0;         // 0 = preferred (wifiSsid2), 1 = fallback (wifiSsid)
  bool wifiLocked_ = false;      // preferred failed: stay on the fallback until reboot/apply
  bool wifiScanRequest_ = false;
  uint32_t wifiTryAtMs_ = 0;
  uint32_t wifiNoMqttSince_ = 0;
  uint32_t mqttDownSince_ = 0;
  uint32_t gatewayDownSince_ = 0;
  uint32_t lastUpdateCheckMs_ = 0;
  uint32_t updateReadyMs_ = 0;
  char latestVersion_[24] = {};
  char updateNote_[120] = {};
  uint8_t publishedBacklight_ = 255;
};

NetworkService& network();
