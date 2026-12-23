#include "stock_feed.h"

#include <ArduinoJson.h>
#include <string.h>

#include "event_log.h"

namespace {
StockSnapshot g_snap = {};

void copyPts(const JsonArrayConst& arr, int8_t* out, uint8_t& pts) {
  pts = 0;
  for (JsonVariantConst v : arr) {
    if (pts >= 24) break;
    out[pts++] = (int8_t)v.as<int>();
  }
}
}  // namespace

void stockIngest(const char* json, size_t len) {
  JsonDocument filter;
  filter["u"] = true;
  filter["i"]["n"] = true;
  filter["i"]["p"] = true;
  filter["i"]["c"] = true;
  filter["i"]["s"] = true;
  filter["i"]["o"] = true;
  filter["i"]["h"] = true;
  filter["i"]["l"] = true;
  filter["i"]["pc"] = true;
  filter["i"]["v"] = true;
  filter["i"]["yh"] = true;
  filter["i"]["yl"] = true;
  // "s" is an array of objects: the filter must select element [0]'s
  // fields, an object filter on the array itself drops every entry.
  JsonObject fs = filter["s"][0].to<JsonObject>();
  fs["y"] = true;
  fs["n"] = true;
  fs["p"] = true;
  fs["c"] = true;
  fs["s"] = true;
  fs["o"] = true;
  fs["h"] = true;
  fs["l"] = true;
  fs["pc"] = true;
  fs["v"] = true;
  fs["yh"] = true;
  fs["yl"] = true;
  fs["pe"] = true;
  fs["eps"] = true;
  fs["dy"] = true;
  fs["mc"] = true;
  fs["av"] = true;
  fs["bt"] = true;
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, json, len, DeserializationOption::Filter(filter));
  if (err) {
    evlog("STOCK parse err %s", err.c_str());
    return;
  }
  StockSnapshot next = {};
  next.valid = true;
  next.updated = doc["u"] | 0u;
  JsonObjectConst idx = doc["i"];
  if (!idx.isNull()) {
    strlcpy(next.idxName, idx["n"] | "INDEX", sizeof(next.idxName));
    next.idxPrice = idx["p"] | 0.0f;
    next.idxChg = idx["c"] | 0.0f;
    next.idxOpen = idx["o"] | 0.0f;
    next.idxHigh = idx["h"] | 0.0f;
    next.idxLow = idx["l"] | 0.0f;
    next.idxPrevClose = idx["pc"] | 0.0f;
    next.idxYrHigh = idx["yh"] | 0.0f;
    next.idxYrLow = idx["yl"] | 0.0f;
    next.idxVolume = idx["v"] | 0u;
    JsonArrayConst s = idx["s"];
    if (!s.isNull()) copyPts(s, next.idxSpark, next.idxPts);
  }
  JsonArrayConst stocks = doc["s"];
  if (!stocks.isNull()) {
    for (JsonObjectConst q : stocks) {
      if (next.count >= 4) break;
      StockQuote& out = next.items[next.count];
      strlcpy(out.sym, q["y"] | "?", sizeof(out.sym));
      strlcpy(out.name, q["n"] | "", sizeof(out.name));
      out.price = q["p"] | 0.0f;
      out.chg = q["c"] | 0.0f;
      out.open = q["o"] | 0.0f;
      out.high = q["h"] | 0.0f;
      out.low = q["l"] | 0.0f;
      out.prevClose = q["pc"] | 0.0f;
      out.yrHigh = q["yh"] | 0.0f;
      out.yrLow = q["yl"] | 0.0f;
      out.volume = q["v"] | 0u;
      out.avgVol = q["av"] | 0u;
      out.pe = q["pe"] | 0.0f;
      out.eps = q["eps"] | 0.0f;
      out.divYield = q["dy"] | 0.0f;
      out.beta = q["bt"] | 0.0f;
      strlcpy(out.mktCap, q["mc"] | "", sizeof(out.mktCap));
      JsonArrayConst s = q["s"];
      if (!s.isNull()) copyPts(s, out.spark, out.pts);
      next.count++;
    }
  }
  next.rev = g_snap.rev + 1;
  g_snap = next;
  evlog("STOCK feed u=%lu idx=%.2f stocks=%u", (unsigned long)next.updated, next.idxPrice, next.count);
}

const StockSnapshot& stockSnapshot() { return g_snap; }
