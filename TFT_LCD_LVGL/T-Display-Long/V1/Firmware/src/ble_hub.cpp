// BLE side of HALO: peripheral (GATT service + advertised snapshot) and
// proxy (continuous scan published over MQTT + GATT client polling
// settings().bleProxyMacs). See ble_hub.h for the topic layout.
#include "ble_hub.h"
#include <esp_heap_caps.h>

#include <BLEDevice.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "event_log.h"
#include "network_service.h"
#include "sensor_hub.h"
#include "settings.h"

namespace {
// HALO air service. Characteristic UUIDs share this base and differ only in
// the low 16 bits (0x0001..0x0015), so a scanner can tell them apart at a glance.
constexpr char kServiceUuid[] = "aa9ecd19-052a-4e1a-93a7-8fffba1db16a";
constexpr int kValueCount = 19;
constexpr int kSnapIndex = 19;  // index into chr_: packed snapshot, readable + notify
constexpr int kStatusIndex = 20;

std::string charUuid(int low) {
  char buf[37];
  snprintf(buf, sizeof(buf), "aa9ecd19-052a-4e1a-93a7-8fffba1d%04x", low);
  return std::string(buf);
}

#define GF(name) \
  float g_##name(const Readings& r) { return (float)r.name; }
GF(co2) GF(pm1) GF(pm25) GF(pm4) GF(pm10) GF(senTempC) GF(senHum)
GF(bmeTempC) GF(bmeHum) GF(bmePressureHpa) GF(voc) GF(nox) GF(aqi)
GF(co) GF(no2) GF(h2) GF(ch4) GF(ethanol) GF(nh3)
#undef GF

bool okCo2(const Readings& r) { return r.co2Ok; }
bool okSen(const Readings& r) { return r.senOk; }
bool okBme(const Readings& r) { return r.bmeOk; }
bool okMics(const Readings& r) { return r.micsOk; }
bool okNox(const Readings& r) { return r.noxOk; }
bool okAqi(const Readings& r) { return r.aqiOk; }

struct ValDef {
  float (*get)(const Readings&);
  float scale;
  bool signedValue;
  bool (*ok)(const Readings&);
};

// Order matches characteristic UUIDs 0x0001..0x0013. Scales: particles,
// temperatures and humidity carry one decimal; CO, NO2, H2, CH4, ethanol and
// NH3 follow the ESPHome ppm resolution; VOC/NOx indices and AQI are whole.
const ValDef kVals[kValueCount] = {
    {g_co2, 1.0f, false, okCo2},
    {g_pm1, 10.0f, false, okSen},
    {g_pm25, 10.0f, false, okSen},
    {g_pm4, 10.0f, false, okSen},
    {g_pm10, 10.0f, false, okSen},
    {g_senTempC, 10.0f, true, okSen},
    {g_senHum, 10.0f, false, okSen},
    {g_bmeTempC, 10.0f, true, okBme},
    {g_bmeHum, 10.0f, false, okBme},
    {g_bmePressureHpa, 10.0f, true, okBme},
    {g_voc, 1.0f, false, okSen},
    {g_nox, 1.0f, false, okNox},
    {g_aqi, 1.0f, false, okAqi},
    {g_co, 10.0f, false, okMics},
    {g_no2, 100.0f, false, okMics},
    {g_h2, 10.0f, false, okMics},
    {g_ch4, 10.0f, false, okMics},
    {g_ethanol, 100.0f, false, okMics},
    {g_nh3, 100.0f, false, okMics},
};

// halo-<mac3>, same shape as the network service hostname. Computed here so
// BLE can initialise before Wi-Fi (the BT controller aborts in
// coex_core_enable when it is enabled after Wi-Fi is already up).
void haloBleName(char out[20]) {
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(out, 20, "halo-%02x%02x%02x", mac[3], mac[4], mac[5]);
}

uint8_t statusBits(const Readings& r) {
  uint8_t b = 0;
  if (r.scdPresent) b |= 1;
  if (r.senPresent) b |= 2;
  if (r.bmePresent) b |= 4;
  if (r.micsPresent) b |= 8;
  if (r.micsReady) b |= 16;
  return b;
}

// 0xFFFF means "no reading": 65535 unsigned, -1 signed.
void putScaled(uint8_t* out, float value, float scale, bool signedValue, bool ok) {
  int32_t iv;
  if (!ok) {
    iv = -1;
  } else {
    float v = value * scale;
    iv = (int32_t)lroundf(v);
    if (signedValue) {
      if (iv > 32767) iv = 32767;
      if (iv < -32768) iv = -32768;
    } else {
      if (iv < 0) iv = 0;
      if (iv > 65535) iv = 65535;
    }
  }
  out[0] = (uint8_t)(iv & 0xFF);
  out[1] = (uint8_t)((iv >> 8) & 0xFF);
}

// Advertisement payload: 10 bytes, little-endian. CO2 ppm, PM2.5 x10,
// SEN temperature x10 C, SEN humidity x10 %, AQI, then the status bits.
void packSnapshot(const Readings& r, uint8_t out[10]) {
  putScaled(out, r.co2, 1.0f, false, r.co2Ok);
  putScaled(out + 2, r.pm25, 10.0f, false, r.senOk);
  putScaled(out + 4, r.senTempC, 10.0f, true, r.senOk);
  putScaled(out + 6, r.senHum, 10.0f, false, r.senOk);
  out[8] = r.aqiOk ? (uint8_t)(r.aqi > 255 ? 255 : r.aqi) : 255;
  out[9] = statusBits(r);
}

// Snapshot characteristic: every value in kVals order (2 bytes each, little-
// endian, same scaling) followed by the status byte. 39 bytes.
void packFull(const Readings& r, uint8_t out[39]) {
  for (int i = 0; i < kValueCount; i++) {
    const ValDef& d = kVals[i];
    putScaled(out + i * 2, d.get(r), d.scale, d.signedValue, d.ok(r));
  }
  out[38] = statusBits(r);
}

void toHex(const uint8_t* data, size_t len, char* out, size_t outSize) {
  static const char kDigits[] = "0123456789abcdef";
  size_t o = 0;
  for (size_t i = 0; i < len && o + 2 < outSize; i++) {
    out[o++] = kDigits[data[i] >> 4];
    out[o++] = kDigits[data[i] & 0xF];
  }
  out[o] = 0;
}

// ---- proxy side: scan slots --------------------------------------------
struct AdvSlot {
  char mac[18];
  char name[32];
  int rssi;
  uint8_t raw[32];
  uint8_t rawLen;
  uint32_t seenMs;
};
constexpr int kSlots = 16;
AdvSlot g_slots[kSlots];
int g_slotCount = 0;

// Cache the last advertised-device copy for GATT proxy targets. We can't use
// BLEScan::getResults(): setAdvertisedDeviceCallbacks(..., wantDuplicates=true)
// bypasses the library's result store, so getResults() stays empty.
struct TargetCache {
  char mac[18];
  BLEAdvertisedDevice dev;
  bool seen;
  uint32_t seenMs;
};
TargetCache g_targets[4];

class HaloScanCallback : public BLEAdvertisedDeviceCallbacks {
  void onResult(BLEAdvertisedDevice dev) override {
    const char* mac = dev.getAddress().toString().c_str();
    AdvSlot* slot = nullptr;
    for (int i = 0; i < g_slotCount; i++) {
      if (strcmp(g_slots[i].mac, mac) == 0) {
        slot = &g_slots[i];
        break;
      }
    }
    if (slot == nullptr) {
      if (g_slotCount < kSlots) {
        slot = &g_slots[g_slotCount++];
      } else {
        int oldest = 0;
        for (int i = 1; i < kSlots; i++) {
          if (g_slots[i].seenMs < g_slots[oldest].seenMs) oldest = i;
        }
        slot = &g_slots[oldest];
      }
      strncpy(slot->mac, mac, sizeof(slot->mac) - 1);
      slot->mac[sizeof(slot->mac) - 1] = 0;
    }
    slot->name[0] = 0;
    if (dev.haveName()) strncpy(slot->name, dev.getName().c_str(), sizeof(slot->name) - 1);
    slot->name[sizeof(slot->name) - 1] = 0;
    slot->rssi = dev.getRSSI();
    size_t rawLen = dev.getPayloadLength();
    if (rawLen > sizeof(slot->raw)) rawLen = sizeof(slot->raw);
    memcpy(slot->raw, dev.getPayload(), rawLen);
    slot->rawLen = (uint8_t)rawLen;
    slot->seenMs = millis();

    // Remember target peripherals (by MAC) for fast GATT connects.
    char listBuf[48];
    strncpy(listBuf, settings().bleProxyMacs, sizeof(listBuf) - 1);
    listBuf[sizeof(listBuf) - 1] = 0;
    for (char* p = strtok(listBuf, ","); p != nullptr; p = strtok(nullptr, ",")) {
      while (*p == ' ') p++;
      if (strcasecmp(p, mac) != 0) continue;
      TargetCache* tc = nullptr;
      for (auto& t : g_targets) {
        if (t.seen && strcasecmp(t.mac, mac) == 0) { tc = &t; break; }
      }
      if (tc == nullptr) {
        for (auto& t : g_targets) {
          if (!t.seen) { tc = &t; break; }
        }
      }
      if (tc != nullptr) {
        strncpy(tc->mac, mac, sizeof(tc->mac) - 1);
        tc->mac[sizeof(tc->mac) - 1] = 0;
        tc->dev = dev;
        tc->seen = true;
        tc->seenMs = millis();
      }
      break;
    }
  }
};
HaloScanCallback g_scanCb;

// GATT client targets: service/characteristic pairs worth polling.
struct GattChar {
  const char* service;
  const char* characteristic;
  const char* key;
};
const GattChar kGattChars[] = {
    {"0000ff00-0000-1000-8000-00805f9b34fb", "0000ff01-0000-1000-8000-00805f9b34fb", "ff01"},
    {"0000180f-0000-1000-8000-00805f9b34fb", "00002a19-0000-1000-8000-00805f9b34fb", "2a19"},
};

}  // namespace

BleHub& ble() {
  static BleHub g_ble;
  return g_ble;
}

int BleHub::discoveredCount() const { return g_slotCount; }

int BleHub::seenDevices(SeenDevice* out, int maxOut) const {
  if (out == nullptr || maxOut <= 0) return 0;
  int n = g_slotCount < maxOut ? g_slotCount : maxOut;
  // Most recently seen first: simple insertion sort on a copy.
  SeenDevice tmp[kSlots];
  for (int i = 0; i < n; i++) {
    strncpy(tmp[i].mac, g_slots[i].mac, sizeof(tmp[i].mac) - 1);
    tmp[i].mac[sizeof(tmp[i].mac) - 1] = 0;
    strncpy(tmp[i].name, g_slots[i].name, sizeof(tmp[i].name) - 1);
    tmp[i].name[sizeof(tmp[i].name) - 1] = 0;
    tmp[i].rssi = g_slots[i].rssi;
    tmp[i].seenMs = g_slots[i].seenMs;
  }
  for (int i = 1; i < n; i++) {
    SeenDevice v = tmp[i];
    int j = i - 1;
    while (j >= 0 && tmp[j].seenMs < v.seenMs) { tmp[j + 1] = tmp[j]; j--; }
    tmp[j + 1] = v;
  }
  for (int i = 0; i < n; i++) out[i] = tmp[i];
  return n;
}

void BleHub::startStack() {
  char name[20];
  haloBleName(name);
  BLEDevice::init(name);
  server_ = BLEDevice::createServer();
  BLEServer* srv = static_cast<BLEServer*>(server_);

  // The library auto-creates GAP/GATT and seeds the device-name
  // characteristic from BLEDevice::init; creating GAP again only logs
  // "Duplicate Service start". The scan response carries the name too.

  svc_ = srv->createService(kServiceUuid);
  BLEService* svc = static_cast<BLEService*>(svc_);
  for (int i = 0; i < kValueCount; i++) {
    chr_[i] = svc->createCharacteristic(charUuid(i + 1).c_str(), BLECharacteristic::PROPERTY_READ);
  }
  chr_[kSnapIndex] = svc->createCharacteristic(
      charUuid(kSnapIndex + 1).c_str(),
      BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  chr_[kStatusIndex] = svc->createCharacteristic(
      charUuid(kStatusIndex + 1).c_str(),
      BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  svc->start();

  pushReadings(sensors().latest());
  stackUp_ = true;
  client_ = BLEDevice::createClient();
  evlog("BLE stack up, service %s", kServiceUuid);
}

void BleHub::startAdv() {
  adv_ = BLEDevice::getAdvertising();
  BLEAdvertising* advertising = static_cast<BLEAdvertising*>(adv_);
  uint8_t snap[10];
  packSnapshot(sensors().latest(), snap);
  // flags (3) + 128-bit service data (18 + 10) = exactly 31 bytes.
  BLEAdvertisementData advData;
  advData.setFlags(ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT);
  advData.setServiceData(BLEUUID(kServiceUuid), std::string((const char*)snap, sizeof(snap)));
  advertising->setAdvertisementData(advData);
  BLEAdvertisementData scan;
  char name[20];
  haloBleName(name);
  scan.setName(name);
  advertising->setScanResponseData(scan);
  advertising->start();
  advOn_ = true;
  evlog("BLE advertising as %s", name);
}

void BleHub::startScan() {
  scan_ = BLEDevice::getScan();
  BLEScan* s = static_cast<BLEScan*>(scan_);
  // wantDuplicates: repeated results keep rssi fresh in the snapshot.
  s->setActiveScan(false);
  s->setAdvertisedDeviceCallbacks(&g_scanCb, true, true);
  // 3-arg overload: non-blocking. start(0, false) waits on a semaphore that
  // duration-0 scans never release, which hangs setup.
  s->start(0, nullptr, false);
  scanOn_ = true;
  evlog("BLE scan started");
}

void BleHub::pushReadings(const Readings& r) {
  if (!stackUp_) return;
  for (int i = 0; i < kValueCount; i++) {
    const ValDef& d = kVals[i];
    uint8_t buf[2];
    putScaled(buf, d.get(r), d.scale, d.signedValue, d.ok(r));
    static_cast<BLECharacteristic*>(chr_[i])->setValue(buf, 2);
  }
  uint8_t full[39];
  packFull(r, full);
  BLECharacteristic* snap = static_cast<BLECharacteristic*>(chr_[kSnapIndex]);
  snap->setValue(full, sizeof(full));
  snap->notify();
  uint8_t st = statusBits(r);
  BLECharacteristic* stat = static_cast<BLECharacteristic*>(chr_[kStatusIndex]);
  stat->setValue(&st, 1);
  stat->notify();

  // Refresh the advertised snapshot so passive proxies see fresh values.
  if (advOn_ && adv_ != nullptr) {
    BLEAdvertising* advertising = static_cast<BLEAdvertising*>(adv_);
    uint8_t snapAdv[10];
    packSnapshot(r, snapAdv);
    BLEAdvertisementData advData;
    advData.setFlags(ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT);
    advData.setServiceData(BLEUUID(kServiceUuid), std::string((const char*)snapAdv, sizeof(snapAdv)));
    advertising->stop();
    advertising->setAdvertisementData(advData);
    advertising->start();
  }
}

void BleHub::publishAdvSnapshot() {
  constexpr size_t kSnapCap = 4600;
  static char* body = (char*)heap_caps_malloc(kSnapCap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (body == nullptr) return;  // no PSRAM: skip this snapshot (saves 4.6 KB of .bss)
  JsonDocument doc;
  doc["id"] = network().deviceId();
  JsonArray devs = doc["devs"].to<JsonArray>();
  // MQTT buffer is 2048 B: fill the snapshot up to a safe budget instead of
  // a fixed device count, so units with many/long device entries never
  // overflow the publish (an over-buffer publish is dropped silently).
  for (int i = 0; i < g_slotCount; i++) {
    JsonObject d = devs.add<JsonObject>();
    d["m"] = g_slots[i].mac;
    // BLE names can carry high bytes; HA's MQTT client drops payloads that
    // are not valid UTF-8, so keep the JSON ASCII-safe.
    char nm[33];
    size_t nl = strnlen(g_slots[i].name, 32);
    for (size_t j = 0; j < nl; j++) {
      unsigned char c = (unsigned char)g_slots[i].name[j];
      nm[j] = (c >= 0x20 && c <= 0x7E) ? (char)c : '.';
    }
    nm[nl] = 0;
    d["n"] = nm;
    d["r"] = g_slots[i].rssi;
    char hex[100];
    toHex(g_slots[i].raw, g_slots[i].rawLen, hex, sizeof(hex));
    d["raw"] = hex;
    if (measureJson(doc) > 1750) {
      g_slots[i].mac[0] = g_slots[i].mac[0];  // no-op (keep compiler quiet)
      // drop this entry and stop adding
      JsonArray a = devs;
      if (a.size() > 0) a.remove(a.size() - 1);
      break;
    }
  }
  char topic[64];
  snprintf(topic, sizeof(topic), "%s/ble", network().root());
  size_t n = serializeJson(doc, body, kSnapCap);
  if (n > 0 && n < kSnapCap) {
    if (!network().publishBle(topic, body)) evlog("BLE snapshot publish failed len=%u", (unsigned)n);
  } else {
    evlog("BLE snapshot too big n=%u cap=%u", (unsigned)n, (unsigned)kSnapCap);
  }
}

void BleHub::gattStep() {
  if (client_ == nullptr) return;
  BLEClient* client = static_cast<BLEClient*>(client_);
  char macs[48];
  strncpy(macs, settings().bleProxyMacs, sizeof(macs) - 1);
  macs[sizeof(macs) - 1] = 0;
  char* list[4];
  int count = 0;
  for (char* p = strtok(macs, ","); p != nullptr && count < 4; p = strtok(nullptr, ",")) {
    while (*p == ' ') p++;
    if (p[0] != 0) list[count++] = p;
  }
  if (count == 0) return;
  const char* mac = list[gattNext_ % count];
  gattNext_++;

  // Prefer the scan-cached advertised device: connect() from a bare address
  // scans for up to 30 s first, which stalls the loop badly.
  bool linked = false;
  bool foundCached = false;
  uint32_t cachedAgeMs = UINT32_MAX;
  for (auto& t : g_targets) {
    if (t.seen && strcasecmp(t.mac, mac) == 0) {
      foundCached = true;
      cachedAgeMs = millis() - t.seenMs;
      if (cachedAgeMs <= 60000) {
        linked = client->connect(&t.dev);
      }
      break;
    }
  }
  evlog("BLE gatt try %s cached=%d age=%lu linked=%d", mac, (int)foundCached,
        (unsigned long)cachedAgeMs, (int)linked);
  if (!foundCached || cachedAgeMs > 60000) {
    // No recent advertisement from the target: a bare-address connect would
    // scan for up to 30 s and stall the loop for nothing.
    return;
  }
  if (!linked && !client->connect(BLEAddress(mac))) {
    evlog("BLE gatt connect fail %s", mac);
    return;
  }
  static char topic[80];
  static char body[700];
  static char hex[200];
  static char slug[16];
  size_t o = 0;
  for (const char* c = mac; *c != 0 && o + 1 < sizeof(slug); c++) {
    if (*c != ':') slug[o++] = (char)tolower((unsigned char)*c);
  }
  slug[o] = 0;
  JsonDocument doc;
  doc["m"] = mac;
  doc["slug"] = slug;
  if (client->isConnected()) doc["r"] = client->getRssi();
  JsonObject chars = doc["chars"].to<JsonObject>();
  for (const GattChar& gc : kGattChars) {
    BLERemoteService* s = client->getService(BLEUUID(gc.service));
    if (s == nullptr) continue;
    BLERemoteCharacteristic* c = s->getCharacteristic(BLEUUID(gc.characteristic));
    if (c == nullptr) continue;
    std::string value = c->readValue();
    toHex((const uint8_t*)value.data(), value.size(), hex, sizeof(hex));
    chars[gc.key] = hex;
  }
  snprintf(topic, sizeof(topic), "%s/ble/%s", network().root(), slug);
  size_t n = serializeJson(doc, body, sizeof(body));
  if (n > 0 && n < sizeof(body)) network().publishBle(topic, body);
  client->disconnect();
  evlog("BLE gatt poll %s published", mac);
}

void BleHub::begin() { poll(); }

void BleHub::apply() { poll(); }

void BleHub::poll() {
  const Settings& cfg = settings();
  const bool advWant = cfg.bleEnabled;         // advertise + GATT service
  const bool proxyWant = cfg.bleProxyEnabled;  // scan + GATT proxy work
  if ((advWant || proxyWant) && !stackUp_) {
    startStack();
    lastSeenMs_ = sensors().latest().updatedMs;
    lastPushMs_ = millis();
    lastAdvSnapMs_ = millis();
    lastGattTryMs_ = millis();
  }
  if (advWant && stackUp_ && !advOn_) {
    startAdv();
  }
  if (!advWant && advOn_ && adv_ != nullptr) {
    static_cast<BLEAdvertising*>(adv_)->stop();
    advOn_ = false;
    evlog("BLE advertising stopped");
  }
  if (proxyWant && stackUp_ && !scanOn_) {
    startScan();
  }
  if (!proxyWant && scanOn_ && scan_ != nullptr) {
    static_cast<BLEScan*>(scan_)->stop();
    scanOn_ = false;
    evlog("BLE scan stopped");
  }
  if (stackUp_) {
    const Readings& r = sensors().latest();
    uint32_t now = millis();
    if (advWant && r.updatedMs != lastSeenMs_ && now - lastPushMs_ >= 15000) {
      lastSeenMs_ = r.updatedMs;
      lastPushMs_ = now;
      pushReadings(r);
    }
    if (proxyWant && network().mqttConnected()) {
      if (now - lastAdvSnapMs_ >= 10000) {
        lastAdvSnapMs_ = now;
        publishAdvSnapshot();
      }
      if (now - lastGattTryMs_ >= 90000) {
        lastGattTryMs_ = now;
        gattStep();
      }
    }
  }
}
