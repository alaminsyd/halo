#pragma once

#include <stdint.h>

#include "readings.h"

// Rolling 12-hour local history for the air-quality and gas panels: one sample
// every 5 minutes kept in PSRAM (144 slots = 12 h). Used by the tap-to-open
// trend graph; the sample window restarts empty after a power cycle.
class TrendHistory {
 public:
  enum Metric : uint8_t {
    AQI = 0, CO2, NO2, CO, H2, CH4, ETHANOL, NH3,
    PM1, PM25, PM4, PM10, TEMP, VOC, HUM, PRES, NOX, COUNT
  };

  static constexpr int kPoints = 144;      // 12 h / 5 min
  static constexpr uint32_t kIntervalS = 300;

  void sample(const Readings& r, uint32_t epoch);
  // Fills outY[0..kPoints-1] mapped to 0..1000 (invalid = valid[i] 0) for the
  // last 12 h; returns number of valid samples in the window and fills the
  // observed min/max/current values.
  int series(int metric, uint32_t nowEpoch, int16_t* outY, uint8_t* valid,
             float& vmin, float& vmax, float& vnow, uint32_t* tmin = nullptr,
             uint32_t* tmax = nullptr, float* vfirst = nullptr) const;

  static const char* name(int m);
  static const char* unit(int m);
  static int decimals(int m);

 private:
  struct Entry {
    uint32_t epoch;
    float v[COUNT];
  };
  void ensure();
  void loadFlash();
  void appendFlash(uint32_t epoch, const float* v);
  static bool validRec(const uint8_t* rec, uint32_t& epoch);
  Entry* data_ = nullptr;
  int head_ = 0;
  int count_ = 0;
  uint32_t lastMs_ = 0;
  int writeIdx_ = 0;
  bool loaded_ = false;
};

TrendHistory& trend();
