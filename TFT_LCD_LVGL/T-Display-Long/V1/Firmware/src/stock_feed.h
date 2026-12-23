#pragma once

#include <stddef.h>
#include <stdint.h>

// Market data arrives over MQTT as one retained JSON document on
// halo/broadcast/stock (published every 10 minutes by the host):
//   {"u":<epoch>,
//    "i":{"n":"S&P 500","p":6832.11,"c":0.42,"s":[-12,4,...]},
//    "s":[{"y":"NVDA","n":"NVIDIA","p":182.4,"c":1.23,"s":[...]}, ... up to 4]}
// "s" sparkline values are small signed integers (relative change in
// tenths of a percent) so the payload stays tiny.
struct StockQuote {
  char sym[10];
  char name[24];
  float price;
  float chg;
  int8_t spark[24];
  uint8_t pts;
  float open, high, low, prevClose, yrHigh, yrLow;
  float pe, eps, divYield, beta;
  uint32_t volume, avgVol;
  char mktCap[12];
};

struct StockSnapshot {
  bool valid;
  uint32_t updated;
  char idxName[24];
  float idxPrice;
  float idxChg;
  int8_t idxSpark[24];
  uint8_t idxPts;
  float idxOpen, idxHigh, idxLow, idxPrevClose, idxYrHigh, idxYrLow;
  uint32_t idxVolume;
  uint8_t count;
  StockQuote items[4];
  uint32_t rev;
};

// Called from the MQTT callback with the raw payload.
void stockIngest(const char* json, size_t len);
const StockSnapshot& stockSnapshot();
