// BLE side of HALO: peripheral (GATT service + advertised snapshot) and
// proxy (continuous scan published over MQTT + GATT client polling
// settings().bleProxyMacs). See ble_hub.h for the topic layout.
#include "ble_hub.h"
#include <esp_heap_caps.h>
#include <esp_flash.h>
#include <time.h>

#include <BLEDevice.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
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
// 256 slots live in PSRAM (about 26 KB) with an LRU list and a small hash
// index, so the table can be large without touching internal RAM or paying
// a full linear MAC scan per advertisement.
struct AdvSlot {
  char mac[18];
  char name[32];
  int rssi;
  uint8_t raw[32];
  uint8_t rawLen;
  uint32_t seenMs;
  uint32_t firstSeenMs;
  uint32_t histLastMs;
  uint8_t histCount;
  uint8_t histHead;
  int8_t rssiHist[24];
  int16_t prev, next;   // LRU list (head = most recently seen)
  int16_t hnext;        // hash-bucket chain
};
constexpr int kSlots = 256;
constexpr int kHashBuckets = 256;
AdvSlot* g_slots = nullptr;
int g_slotCount = 0;
int16_t g_buckets[kHashBuckets];
int16_t g_lruHead = -1;
int16_t g_lruTail = -1;

// ---- BLE history persistence (two alternating 8 KB flash banks) -----------
constexpr uint32_t kBleHistAddr[2] = {0x920000, 0x922000};
constexpr uint32_t kBleHistBankSize = 0x2000;
constexpr int kPendMax = 128;
struct PendingHist {
  char mac[17];
  uint32_t firstEpoch;
  uint8_t count;
  uint8_t head;
  int8_t rssi[24];
  bool used;
};
PendingHist* g_pending = nullptr;
int g_pendingCount = 0;

uint32_t bleCrc(const uint8_t* p, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    c ^= p[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return ~c;
}
void put32b(uint8_t* p, uint32_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24); }
uint32_t get32b(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24); }

uint16_t macBucket(const char* mac) {
  uint32_t h = 2166136261u;
  for (; *mac; mac++) {
    h ^= (uint8_t)*mac;
    h *= 16777619u;
  }
  return (uint16_t)(h & (kHashBuckets - 1));
}

void lruUnlink(int idx) {
  AdvSlot& sl = g_slots[idx];
  if (sl.prev >= 0) g_slots[sl.prev].next = sl.next; else g_lruHead = sl.next;
  if (sl.next >= 0) g_slots[sl.next].prev = sl.prev; else g_lruTail = sl.prev;
  sl.prev = sl.next = -1;
}

void lruFront(int idx) {
  AdvSlot& sl = g_slots[idx];
  sl.prev = -1;
  sl.next = g_lruHead;
  if (g_lruHead >= 0) g_slots[g_lruHead].prev = (int16_t)idx; else g_lruTail = (int16_t)idx;
  g_lruHead = (int16_t)idx;
}

int findMac(const char* mac) {
  if (g_slots == nullptr) return -1;
  int idx = g_buckets[macBucket(mac)];
  while (idx >= 0) {
    if (strcmp(g_slots[idx].mac, mac) == 0) return idx;
    idx = g_slots[idx].hnext;
  }
  return -1;
}

void hashInsert(int idx) {
  uint16_t b = macBucket(g_slots[idx].mac);
  g_slots[idx].hnext = g_buckets[b];
  g_buckets[b] = (int16_t)idx;
}

void hashRemove(int idx) {
  uint16_t b = macBucket(g_slots[idx].mac);
  int16_t* pp = &g_buckets[b];
  while (*pp >= 0) {
    if (*pp == idx) {
      *pp = g_slots[idx].hnext;
      return;
    }
    pp = &g_slots[*pp].hnext;
  }
}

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
    // Keep the std::string alive: c_str() on the temporary dangles as soon as
    // the statement ends and the stack slot is reused by the helper calls below.
    std::string macStr = dev.getAddress().toString();
    const char* mac = macStr.c_str();
    if (g_slots == nullptr) {
      // Callback can fire right after scan start; allocate on demand.
      ble().ensureSlots();
      if (g_slots == nullptr) return;
    }
    int idx = findMac(mac);
    if (idx < 0) {
      if (g_slotCount < kSlots) {
        idx = g_slotCount++;
        g_slots[idx].prev = g_slots[idx].next = -1;
        g_slots[idx].hnext = -1;
      } else {
        // Recycle the least recently seen slot.
        idx = g_lruTail;
        if (idx < 0) return;
        lruUnlink(idx);
        hashRemove(idx);
      }
      strncpy(g_slots[idx].mac, mac, sizeof(g_slots[idx].mac) - 1);
      g_slots[idx].mac[sizeof(g_slots[idx].mac) - 1] = 0;
      g_slots[idx].firstSeenMs = millis();
      g_slots[idx].histLastMs = 0;
      g_slots[idx].histCount = 0;
      g_slots[idx].histHead = 0;
      // Merge a persisted RSSI history from before the reboot, if we have one.
      if (g_pending != nullptr) {
        for (int k = 0; k < g_pendingCount; k++) {
          if (!g_pending[k].used || strcmp(g_pending[k].mac, mac) != 0) continue;
          uint32_t nowEp = (uint32_t)time(nullptr);
          if (nowEp >= 1700000000UL && g_pending[k].firstEpoch > 0 && nowEp > g_pending[k].firstEpoch) {
            uint32_t ageS = nowEp - g_pending[k].firstEpoch;
            uint32_t ageMs = ageS > 864000UL ? 864000UL : ageS * 1000UL;
            uint32_t ms = millis();
            g_slots[idx].firstSeenMs = ms > ageMs ? ms - ageMs : 0;
          } else {
            g_slots[idx].firstSeenMs = millis();
          }
          g_slots[idx].histCount = g_pending[k].count > 24 ? 24 : g_pending[k].count;
          g_slots[idx].histHead = g_pending[k].head % 24;
          memcpy(g_slots[idx].rssiHist, g_pending[k].rssi, 24);
          g_pending[k].used = false;
          break;
        }
      }
      hashInsert(idx);
    } else {
      lruUnlink(idx);
    }
    lruFront(idx);
    AdvSlot* slot = &g_slots[idx];
    slot->name[0] = 0;
    if (dev.haveName()) strncpy(slot->name, dev.getName().c_str(), sizeof(slot->name) - 1);
    if (slot->name[0] == 0) {
      // Fallback: pull Shortened/Complete Local Name (AD 0x08/0x09) straight
      // out of the advertisement payload if the library did not populate it.
      const uint8_t* p = dev.getPayload();
      size_t plen = dev.getPayloadLength();
      size_t i = 0;
      while (p != nullptr && i + 1 < plen) {
        uint8_t alen = p[i];
        if (alen == 0 || i + 1 + alen > plen) break;
        uint8_t type = p[i + 1];
        if (type == 0x08 || type == 0x09) {
          size_t n = alen - 1;
          if (n > sizeof(slot->name) - 1) n = sizeof(slot->name) - 1;
          bool printable = true;
          for (size_t k = 0; k < n; k++) {
            uint8_t c = p[i + 2 + k];
            if (c < 0x20 || c > 0x7E) { printable = false; break; }
          }
          if (printable && n > 0) memcpy(slot->name, p + i + 2, n);
          break;
        }
        i += 1 + alen;
      }
    }
    slot->name[sizeof(slot->name) - 1] = 0;
    slot->rssi = dev.getRSSI();
    size_t rawLen = dev.getPayloadLength();
    if (rawLen > sizeof(slot->raw)) rawLen = sizeof(slot->raw);
    memcpy(slot->raw, dev.getPayload(), rawLen);
    slot->rawLen = (uint8_t)rawLen;
    slot->seenMs = millis();
    // RSSI history sample every 15 s (24 slots = 6 minutes) for the detail graph.
    if (slot->histLastMs == 0 || slot->seenMs - slot->histLastMs >= 15000UL) {
      int rs = slot->rssi;
      if (rs < -128) rs = -128;
      if (rs > 127) rs = 127;
      slot->rssiHist[slot->histHead] = (int8_t)rs;
      slot->histHead = (uint8_t)((slot->histHead + 1) % 24);
      if (slot->histCount < 24) slot->histCount++;
      slot->histLastMs = slot->seenMs;
    }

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

void BleHub::ensureSlots() {
  if (g_slots != nullptr) return;
  g_slots = static_cast<AdvSlot*>(
      heap_caps_calloc(kSlots, sizeof(AdvSlot), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (g_slots == nullptr) return;  // no PSRAM: leave the scan table empty rather than crash
  for (int i = 0; i < kHashBuckets; i++) g_buckets[i] = -1;
  g_slotCount = 0;
  g_lruHead = g_lruTail = -1;
}

void BleHub::loadHistPersist() {
  histLoaded_ = true;
  esp_flash_t* chip = esp_flash_default_chip;
  if (chip == nullptr) return;
  if (g_pending == nullptr) {
    g_pending = static_cast<PendingHist*>(
        heap_caps_calloc(kPendMax, sizeof(PendingHist), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (g_pending == nullptr) return;
  }
  uint8_t* buf = static_cast<uint8_t*>(heap_caps_malloc(kBleHistBankSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (buf == nullptr) return;
  int best = -1;
  uint32_t bestEpoch = 0;
  for (int bnk = 0; bnk < 2; bnk++) {
    if (esp_flash_read(chip, buf, kBleHistAddr[bnk], 64) != ESP_OK) continue;
    if (get32b(buf) != 0x424C4849u) continue;  // 'ILHB' little-endian tag "BLHI"
    uint32_t epoch = get32b(buf + 4);
    uint16_t cnt = (uint16_t)(buf[8] | (buf[9] << 8));
    uint32_t len = get32b(buf + 10);
    if (cnt > kPendMax || len < 20 || len > kBleHistBankSize) continue;
    if (esp_flash_read(chip, buf, kBleHistAddr[bnk], len) != ESP_OK) continue;
    uint32_t crc = get32b(buf + len - 4);
    if (crc != bleCrc(buf, len - 4)) continue;
    if (best < 0 || epoch > bestEpoch) {
      best = bnk;
      bestEpoch = epoch;
    }
  }
  if (best >= 0) {
    histBank_ = (uint8_t)best;
    if (esp_flash_read(chip, buf, kBleHistAddr[best], kBleHistBankSize) == ESP_OK) {
      uint16_t cnt = (uint16_t)(buf[8] | (buf[9] << 8));
      g_pendingCount = cnt > kPendMax ? kPendMax : cnt;
      for (int i = 0; i < g_pendingCount; i++) {
        const uint8_t* e = buf + 16 + i * 48;
        memcpy(g_pending[i].mac, e, 17);
        g_pending[i].mac[16] = 0;
        g_pending[i].firstEpoch = get32b(e + 17);
        g_pending[i].count = e[21] > 24 ? 24 : e[21];
        g_pending[i].head = e[22] % 24;
        memcpy(g_pending[i].rssi, e + 23, 24);
        g_pending[i].used = true;
      }
    }
  }
  heap_caps_free(buf);
}

void BleHub::saveHistPersist() {
  if (g_slots == nullptr) return;
  uint32_t nowEp = (uint32_t)time(nullptr);
  if (nowEp < 1700000000UL) return;
  esp_flash_t* chip = esp_flash_default_chip;
  if (chip == nullptr) return;
  uint8_t* buf = static_cast<uint8_t*>(heap_caps_malloc(kBleHistBankSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (buf == nullptr) return;
  memset(buf, 0, 16);
  int cnt = 0;
  int idx = g_lruHead;
  uint32_t nowMs = millis();
  while (idx >= 0 && cnt < kPendMax) {
    const AdvSlot& s = g_slots[idx];
    idx = s.next;
    if (s.histCount == 0) continue;
    uint8_t* e = buf + 16 + cnt * 48;
    memcpy(e, s.mac, 17);
    uint32_t ageS = (nowMs > s.firstSeenMs) ? (nowMs - s.firstSeenMs) / 1000UL : 0;
    put32b(e + 17, nowEp > ageS ? nowEp - ageS : nowEp);
    e[21] = s.histCount;
    e[22] = s.histHead;
    memcpy(e + 23, s.rssiHist, 24);
    cnt++;
  }
  if (cnt == 0) {
    heap_caps_free(buf);
    return;
  }
  uint32_t len = 16 + cnt * 48 + 4;
  put32b(buf, 0x424C4849u);
  put32b(buf + 4, nowEp);
  buf[8] = (uint8_t)(cnt & 0xFF);
  buf[9] = (uint8_t)((cnt >> 8) & 0xFF);
  put32b(buf + 10, len);
  put32b(buf + len - 4, bleCrc(buf, len - 4));
  int target = 1 - histBank_;
  if (esp_flash_erase_region(chip, kBleHistAddr[target], kBleHistBankSize) == ESP_OK &&
      esp_flash_write(chip, buf, kBleHistAddr[target], len) == ESP_OK) {
    histBank_ = (uint8_t)target;
  }
  heap_caps_free(buf);
}

int BleHub::seenDevicesRange(int start, int maxOut, SeenDevice* out) const {
  if (out == nullptr || maxOut <= 0 || g_slots == nullptr) return 0;
  if (start < 0) start = 0;
  int pos = 0;
  int wrote = 0;
  int idx = g_lruHead;
  while (idx >= 0 && wrote < maxOut) {
    if (pos >= start) {
      const AdvSlot& s = g_slots[idx];
      SeenDevice& d = out[wrote++];
      strncpy(d.mac, s.mac, sizeof(d.mac) - 1);
      d.mac[sizeof(d.mac) - 1] = 0;
      strncpy(d.name, s.name, sizeof(d.name) - 1);
      d.name[sizeof(d.name) - 1] = 0;
      d.rssi = s.rssi;
      d.seenMs = s.seenMs;
    }
    pos++;
    idx = g_slots[idx].next;
  }
  return wrote;
}

int BleHub::seenDevices(SeenDevice* out, int maxOut) const {
  return seenDevicesRange(0, maxOut, out);
}

bool BleHub::seenDeviceInfo(const char* mac, SeenDevice* out, uint8_t* rawOut, uint8_t* rawLenOut,
                            SeenHistory* histOut) const {
  if (mac == nullptr || g_slots == nullptr) return false;
  int idx = findMac(mac);
  if (idx < 0) return false;
  const AdvSlot& s = g_slots[idx];
  if (out != nullptr) {
    strlcpy(out->mac, s.mac, sizeof(out->mac));
    strlcpy(out->name, s.name, sizeof(out->name));
    out->rssi = s.rssi;
    out->seenMs = s.seenMs;
  }
  if (rawOut != nullptr && rawLenOut != nullptr) {
    uint8_t rl = s.rawLen > 32 ? 32 : s.rawLen;
    memcpy(rawOut, s.raw, rl);
    *rawLenOut = rl;
  }
  if (histOut != nullptr) {
    histOut->firstSeenMs = s.firstSeenMs;
    histOut->count = s.histCount;
    histOut->head = s.histHead;
    memcpy(histOut->rssi, s.rssiHist, sizeof(histOut->rssi));
  }
  return true;
}

void BleHub::startStack() {
  ensureSlots();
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
  // Active scan requests a SCAN_RSP, which is where most devices carry their
  // name — passive scanning left nearly every row as a bare MAC.
  s->setActiveScan(true);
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

void BleHub::publishAdvChunk() {
  // One MQTT message per chunk of the scan table, paced from poll() so the
  // main loop never stalls serialising/publishing hundreds of devices at once.
  constexpr size_t kSnapCap = 2000;  // PubSubClient buffer is 2048
  static char* body = (char*)heap_caps_malloc(kSnapCap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (body == nullptr || g_slots == nullptr) {
    snapActive_ = false;
    return;
  }
  JsonDocument doc;
  doc["id"] = network().deviceId();
  doc["ts"] = snapTs_;
  doc["part"] = snapPart_;
  doc["total"] = g_slotCount;
  JsonArray devs = doc["devs"].to<JsonArray>();
  int pos = 0;
  int nextCursor = snapCursor_;
  int added = 0;
  int idx = g_lruHead;
  while (idx >= 0) {
    if (pos >= snapCursor_) {
      const AdvSlot& s = g_slots[idx];
      JsonObject d = devs.add<JsonObject>();
      d["m"] = s.mac;
      char nm[33];
      size_t nl = strnlen(s.name, 32);
      for (size_t j = 0; j < nl; j++) {
        unsigned char c = (unsigned char)s.name[j];
        nm[j] = (c >= 0x20 && c <= 0x7E) ? (char)c : '.';
      }
      nm[nl] = 0;
      d["n"] = nm;
      d["r"] = s.rssi;
      char hex[100];
      uint8_t rawCopy[32];
      memcpy(rawCopy, s.raw, sizeof(rawCopy));
      // toHex lives in an anonymous namespace below; inline the small encoder.
      static const char* kHex = "0123456789abcdef";
      size_t hl = 0;
      uint8_t rl = s.rawLen > sizeof(rawCopy) ? sizeof(rawCopy) : s.rawLen;
      for (uint8_t i = 0; i < rl && hl + 2 < sizeof(hex); i++) {
        hex[hl++] = kHex[rawCopy[i] >> 4];
        hex[hl++] = kHex[rawCopy[i] & 0x0F];
      }
      hex[hl] = 0;
      d["raw"] = hex;
      if (measureJson(doc) > 1750) {
        devs.remove(devs.size() - 1);
        break;
      }
      nextCursor = pos + 1;
      added++;
    }
    pos++;
    idx = g_slots[idx].next;
  }
  bool last = (nextCursor >= g_slotCount) || (added == 0);
  doc["last"] = last;
  char topic[80];
  snprintf(topic, sizeof(topic), "%s/ble/snap/%d", network().root(), snapPart_);
  size_t n = serializeJson(doc, body, kSnapCap);
  if (n > 0 && n < kSnapCap) {
    if (!network().publishBle(topic, body)) evlog("BLE snapshot part %d publish failed", snapPart_);
  }
  if (last) {
    // Clear any retained parts left over from a cycle that had more chunks.
    for (int i = snapPart_ + 1; i < prevChunks_; i++) {
      char oldTopic[80];
      snprintf(oldTopic, sizeof(oldTopic), "%s/ble/snap/%d", network().root(), i);
      network().publishBle(oldTopic, "");
    }
    prevChunks_ = snapPart_ + 1;
    evlog("BLE snapshot %d devices in %d parts", g_slotCount, snapPart_ + 1);
    snapActive_ = false;
  } else {
    snapCursor_ = nextCursor;
    snapPart_++;
  }
  lastChunkMs_ = millis();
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
    if (!histLoaded_ && time(nullptr) >= 1700000000) loadHistPersist();
    if (histLoaded_ && lastHistSaveMs_ != 0 && now - lastHistSaveMs_ >= 600000UL) {
      lastHistSaveMs_ = now;
      saveHistPersist();
    }
    if (lastHistSaveMs_ == 0) lastHistSaveMs_ = now - 540000UL;  // first save ~1 min after boot
    if (advWant && r.updatedMs != lastSeenMs_ && now - lastPushMs_ >= 15000) {
      lastSeenMs_ = r.updatedMs;
      lastPushMs_ = now;
      pushReadings(r);
    }
    if (proxyWant && network().mqttConnected()) {
      if (!legacyCleared_) {
        // Drop the old single-message snapshot retained from earlier firmware.
        legacyCleared_ = true;
        char legacy[80];
        snprintf(legacy, sizeof(legacy), "%s/ble", network().root());
        network().publishBle(legacy, "");
        // Clear any retained snapshot parts from an earlier boot whose chunk
        // count may have been higher (the next cycle republishes the live ones).
        for (int i = 0; i < 20; i++) {
          char oldPart[80];
          snprintf(oldPart, sizeof(oldPart), "%s/ble/snap/%d", network().root(), i);
          network().publishBle(oldPart, "");
        }
      }
      if (!snapActive_ && now - lastAdvSnapMs_ >= 10000) {
        lastAdvSnapMs_ = now;
        snapActive_ = true;
        snapCursor_ = 0;
        snapPart_ = 0;
        snapTs_ = (uint32_t)time(nullptr);
      }
      if (snapActive_ && now - lastChunkMs_ >= 120) {
        publishAdvChunk();
      }
      if (now - lastGattTryMs_ >= 90000) {
        lastGattTryMs_ = now;
        gattStep();
      }
    }
  }
}
