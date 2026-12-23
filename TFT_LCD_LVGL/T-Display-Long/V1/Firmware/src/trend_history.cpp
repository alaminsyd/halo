#include "trend_history.h"

#include <Arduino.h>
#include <esp_flash.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>

namespace {
TrendHistory g_trend;

// Flash log lives in the unallocated tail after the partition table's last
// partition (coredump ends at 0x820000; flash is 16 MB): 16 x 4 KB sectors,
// 64 records per sector, one 64-byte record per 5-minute sample = 1024 records
// (~85 h) before the oldest sector is erased and reused.
constexpr uint32_t kFlashAddr = 0x900000;
constexpr int kSectors = 16;
constexpr int kRecSize = 64;
constexpr int kRecsPerSec = 4096 / kRecSize;
constexpr int kTotalRecs = kSectors * kRecsPerSec;
constexpr uint32_t kMagicEpochMin = 1700000000UL;

uint8_t* g_sec = nullptr;  // 4 KB PSRAM scratch (moved out of internal .bss)

uint32_t crc32b(const uint8_t* p, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    c ^= p[i];
    for (int b = 0; b < 8; b++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return ~c;
}

uint16_t f2h(float f) {
  uint32_t x;
  memcpy(&x, &f, 4);
  uint32_t sign = (x >> 16) & 0x8000u;
  int32_t exp = (int32_t)((x >> 23) & 0xFFu) - 127 + 15;
  uint32_t man = x & 0x7FFFFFu;
  if (((x >> 23) & 0xFFu) == 0xFFu) return (uint16_t)(sign | 0x7E00u);  // NaN / inf
  if (exp <= 0) {
    if (exp < -10) return (uint16_t)sign;
    man |= 0x800000u;
    return (uint16_t)(sign | (man >> (14 - exp)));
  }
  if (exp >= 31) return (uint16_t)(sign | 0x7BFFu);
  return (uint16_t)(sign | ((uint32_t)exp << 10) | (man >> 13));
}

float h2f(uint16_t h) {
  uint32_t sign = (uint32_t)(h & 0x8000u) << 16;
  uint32_t exp = (h >> 10) & 0x1Fu;
  uint32_t man = h & 0x3FFu;
  uint32_t x;
  if (exp == 0) {
    if (man == 0) {
      x = sign;
    } else {
      exp = 127 - 15 + 1;
      while ((man & 0x400u) == 0) {
        man <<= 1;
        exp--;
      }
      man &= 0x3FFu;
      x = sign | (exp << 23) | (man << 13);
    }
  } else if (exp == 31) {
    x = sign | 0x7F800000u | (man << 13);
  } else {
    x = sign | ((exp + 127 - 15) << 23) | (man << 13);
  }
  float f;
  memcpy(&f, &x, 4);
  return f;
}

float val(bool ok, float v) { return ok ? v : NAN; }

void putU32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xFF);
  p[1] = (uint8_t)((v >> 8) & 0xFF);
  p[2] = (uint8_t)((v >> 16) & 0xFF);
  p[3] = (uint8_t)((v >> 24) & 0xFF);
}
uint32_t getU32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
}  // namespace

TrendHistory& trend() { return g_trend; }

void TrendHistory::ensure() {
  if (data_ != nullptr) return;
  data_ = static_cast<Entry*>(
      heap_caps_calloc(kPoints, sizeof(Entry), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (data_ == nullptr) data_ = static_cast<Entry*>(heap_caps_calloc(kPoints, sizeof(Entry), MALLOC_CAP_8BIT));
  head_ = 0;
  count_ = 0;
  if (data_ != nullptr) loadFlash();
}

bool TrendHistory::validRec(const uint8_t* rec, uint32_t& epoch) {
  uint32_t e = getU32(rec);
  if (e < kMagicEpochMin) return false;
  uint32_t crc = getU32(rec + 40);
  if (crc != crc32b(rec, 40)) return false;
  epoch = e;
  return true;
}

void TrendHistory::loadFlash() {
  loaded_ = true;
  writeIdx_ = 0;
  if (data_ == nullptr) return;
  esp_flash_t* chip = esp_flash_default_chip;
  if (chip == nullptr) return;
  if (g_sec == nullptr) g_sec = static_cast<uint8_t*>(heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (g_sec == nullptr) return;

  int newestPos = -1;
  uint32_t newestEpoch = 0;
  for (int s = 0; s < kSectors; s++) {
    if (esp_flash_read(chip, g_sec, kFlashAddr + (uint32_t)s * 4096u, 4096) != ESP_OK) continue;
    for (int r = 0; r < kRecsPerSec; r++) {
      uint32_t ep = 0;
      if (!validRec(g_sec + r * kRecSize, ep)) continue;
      if (newestPos < 0 || ep > newestEpoch) {
        newestEpoch = ep;
        newestPos = s * kRecsPerSec + r;
      }
    }
  }
  if (newestPos < 0) {
    writeIdx_ = 0;
    return;
  }
  writeIdx_ = (newestPos + 1) % kTotalRecs;

  // Walk backwards from the newest record, collecting the last 12 h.
  struct Tmp {
    uint32_t ep;
    uint16_t h[COUNT];
  };
  static Tmp* tmp = nullptr;
  if (tmp == nullptr) tmp = static_cast<Tmp*>(heap_caps_malloc(sizeof(Tmp) * kPoints, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (tmp == nullptr) return;
  int n = 0;
  int cachedSec = -1;
  uint32_t minEpoch = newestEpoch > 43200UL ? newestEpoch - 43200UL : 0;
  int pos = newestPos;
  for (int k = 0; k < kTotalRecs && n < kPoints; k++) {
    int sec = pos / kRecsPerSec;
    if (sec != cachedSec) {
      cachedSec = sec;
      if (esp_flash_read(chip, g_sec, kFlashAddr + (uint32_t)sec * 4096u, 4096) != ESP_OK) break;
    }
    const uint8_t* rec = g_sec + (pos % kRecsPerSec) * kRecSize;
    uint32_t ep = 0;
    if (validRec(rec, ep) && ep >= minEpoch) {
      tmp[n].ep = ep;
      for (int j = 0; j < COUNT; j++) {
        uint16_t hv = (uint16_t)rec[4 + j * 2] | ((uint16_t)rec[5 + j * 2] << 8);
        tmp[n].h[j] = hv;
      }
      n++;
    }
    pos = (pos + kTotalRecs - 1) % kTotalRecs;
  }
  for (int i = n - 1; i >= 0; i--) {
    Entry& e = data_[head_];
    e.epoch = tmp[i].ep;
    for (int j = 0; j < COUNT; j++) e.v[j] = h2f(tmp[i].h[j]);
    head_ = (head_ + 1) % kPoints;
    if (count_ < kPoints) count_++;
  }
}

void TrendHistory::appendFlash(uint32_t epoch, const float* v) {
  if (!loaded_) return;
  esp_flash_t* chip = esp_flash_default_chip;
  if (chip == nullptr) return;
  uint8_t rec[kRecSize];
  memset(rec, 0xFF, sizeof(rec));
  putU32(rec, epoch);
  for (int j = 0; j < COUNT; j++) {
    uint16_t hv = f2h(v[j]);
    rec[4 + j * 2] = (uint8_t)(hv & 0xFF);
    rec[5 + j * 2] = (uint8_t)((hv >> 8) & 0xFF);
  }
  putU32(rec + 40, crc32b(rec, 40));
  int pos = writeIdx_;
  uint32_t off = kFlashAddr + (uint32_t)pos * kRecSize;
  if (pos % kRecsPerSec == 0) {
    if (esp_flash_erase_region(chip, kFlashAddr + (uint32_t)(pos / kRecsPerSec) * 4096u, 4096) != ESP_OK) return;
  }
  if (esp_flash_write(chip, rec, off, kRecSize) != ESP_OK) return;
  writeIdx_ = (pos + 1) % kTotalRecs;
}

void TrendHistory::sample(const Readings& r, uint32_t epoch) {
  if (epoch < kMagicEpochMin) return;  // wait for NTP
  if (!r.aqiOk && !r.co2Ok && !r.senOk && !r.bmeOk && !r.micsOk) return;
  uint32_t now = millis();
  if (lastMs_ != 0 && (now - lastMs_) < kIntervalS * 1000UL) return;
  ensure();
  if (data_ == nullptr) return;
  Entry& e = data_[head_];
  e.epoch = epoch;
  e.v[AQI] = val(r.aqiOk, (float)r.aqi);
  e.v[CO2] = val(r.co2Ok, r.co2);
  e.v[NO2] = val(r.micsOk, r.no2);
  e.v[CO] = val(r.micsOk, r.co);
  e.v[H2] = val(r.micsOk, r.h2);
  e.v[CH4] = val(r.micsOk, r.ch4);
  e.v[ETHANOL] = val(r.micsOk, r.ethanol);
  e.v[NH3] = val(r.micsOk, r.nh3);
  e.v[PM1] = val(r.senOk, r.pm1);
  e.v[PM25] = val(r.senOk, r.pm25);
  e.v[PM4] = val(r.senOk, r.pm4);
  e.v[PM10] = val(r.senOk, r.pm10);
  e.v[TEMP] = val(r.senOk, r.senTempC);
  e.v[VOC] = val(r.senOk, r.voc);
  e.v[HUM] = val(r.senOk, r.senHum);
  e.v[PRES] = val(r.bmeOk, r.bmePressureHpa);
  e.v[NOX] = val(r.noxOk, r.nox);
  appendFlash(epoch, e.v);
  head_ = (head_ + 1) % kPoints;
  if (count_ < kPoints) count_++;
  lastMs_ = now;
}

int TrendHistory::series(int metric, uint32_t nowEpoch, int16_t* outY, uint8_t* valid,
                         float& vmin, float& vmax, float& vnow, uint32_t* tmin,
                         uint32_t* tmax, float* vfirst) const {
  for (int i = 0; i < kPoints; i++) {
    outY[i] = 0;
    valid[i] = 0;
  }
  vmin = 0;
  vmax = 0;
  vnow = 0;
  if (tmin) *tmin = 0;
  if (tmax) *tmax = 0;
  if (vfirst) *vfirst = 0;
  if (data_ == nullptr || count_ == 0 || metric < 0 || metric >= COUNT) return 0;
  uint32_t start = nowEpoch > 43200UL ? nowEpoch - 43200UL : 0;
  struct Hit {
    int slot;
    float v;
  };
  static Hit* hits = nullptr;
  if (hits == nullptr) hits = static_cast<Hit*>(heap_caps_malloc(sizeof(Hit) * kPoints, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (hits == nullptr) return 0;
  int n = 0;
  int oldest = (head_ + kPoints - count_) % kPoints;
  for (int k = 0; k < count_; k++) {
    const Entry& e = data_[(oldest + k) % kPoints];
    float v = e.v[metric];
    if (isnan(v)) continue;
    if (e.epoch < start || e.epoch > nowEpoch + 60) continue;
    int slot = (int)((e.epoch - start) / kIntervalS);
    if (slot < 0 || slot >= kPoints) continue;
    hits[n++] = {slot, v};
    if (n == 1) {
      vmin = vmax = v;
      if (tmin) *tmin = e.epoch;
      if (tmax) *tmax = e.epoch;
      if (vfirst) *vfirst = v;
    } else {
      if (v < vmin) {
        vmin = v;
        if (tmin) *tmin = e.epoch;
      }
      if (v > vmax) {
        vmax = v;
        if (tmax) *tmax = e.epoch;
      }
    }
    vnow = v;
  }
  if (n == 0) return 0;
  float span = vmax - vmin;
  if (span < 1e-6f) span = 1.0f;
  for (int i = 0; i < n; i++) {
    int slot = hits[i].slot;
    valid[slot] = 1;
    outY[slot] = (int16_t)(40 + (hits[i].v - vmin) / span * 920.0f);
  }
  return n;
}

const char* TrendHistory::name(int m) {
  static const char* names[COUNT] = {"AIR QUALITY", "CO2", "NO2", "CO", "H2", "CH4",
                                     "ETHANOL", "NH3", "PM1", "PM2.5", "PM4", "PM10",
                                     "TEMPERATURE", "VOC", "HUMIDITY", "PRESSURE", "NOx"};
  return (m >= 0 && m < COUNT) ? names[m] : "TREND";
}

const char* TrendHistory::unit(int m) {
  switch (m) {
    case AQI: return "AQI";
    case CO2: return "ppm";
    case NO2: case CO: case H2: case CH4: case ETHANOL: case NH3: return "ppm";
    case PM1: case PM25: case PM4: case PM10: return "ug/m3";
    case TEMP: return "C";
    case VOC: return "idx";
    case HUM: return "%";
    case PRES: return "hPa";
    case NOX: return "idx";
    default: return "";
  }
}

int TrendHistory::decimals(int m) {
  switch (m) {
    case NO2: case CH4: case ETHANOL: return 2;
    case PM1: case PM25: case PM4: case PM10: case TEMP: return 1;
    case CO: case H2: case NH3: case NOX: return 2;
    default: return 0;
  }
}
