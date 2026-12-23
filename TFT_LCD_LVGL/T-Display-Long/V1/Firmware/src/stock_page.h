#pragma once

#include <stdint.h>
#include <lvgl.h>

// Market page: index trend strip plus up to four stock quote cards, each
// with a price, day change and an intraday sparkline. Data arrives via
// MQTT (stock_feed) roughly every 10 minutes; refresh() is cheap and
// only redraws when the feed revision changed.
class StockPage {
 public:
  void build(lv_obj_t* tile);
  void refresh();
  // slot 0 = index card, 1..4 = stock cards; tapping a card opens the detail overlay.
  void setOpenDetailCallback(void (*cb)(int slot));

 private:
  struct Card {
    lv_obj_t* sym = nullptr;
    lv_obj_t* name = nullptr;
    lv_obj_t* price = nullptr;
    lv_obj_t* chg = nullptr;
    lv_obj_t* chart = nullptr;
    lv_chart_series_t* ser = nullptr;
    lv_coord_t pts[16] = {};
  };
  static constexpr int kChartPts = 16;
  void buildChart(lv_obj_t* parent, lv_obj_t*& chart, lv_chart_series_t*& ser,
                  lv_coord_t* arr, int w, int h, uint32_t color);
  void applyChart(lv_obj_t* chart, lv_chart_series_t* ser, lv_coord_t* arr,
                  const int8_t* spark, uint8_t n, uint32_t color);

  lv_obj_t* idxName_ = nullptr;
  lv_obj_t* idxPrice_ = nullptr;
  lv_obj_t* idxChg_ = nullptr;
  lv_obj_t* idxChart_ = nullptr;
  lv_chart_series_t* idxSer_ = nullptr;
  lv_coord_t idxPts_[kChartPts] = {};
  Card cards_[4];
  lv_obj_t* foot_ = nullptr;
  uint32_t seenRev_ = 0;
  bool built_ = false;
  static void onCardTap(lv_event_t* e);
};
