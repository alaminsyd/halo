#pragma once

#include <stdint.h>

#include <lvgl.h>

#include "weather_icon.h"
#include "weather_service.h"

// The weather screen: current conditions in a tinted hero card, three small
// stats, sunrise and sunset, then the next five days with temperature range
// bars. 180 x 640 portrait, built from the same card style as the air page.
// Tapping the temperature opens the detail page (hour by hour for that day);
// tapping a forecast row opens the same page for that day.
class WeatherPage {
 public:
  void build(lv_obj_t* tile);
  void buildDetailOverlay(lv_obj_t* tile);
  void buildReport(lv_obj_t* tile);
  void showReport(int day);
  // Cheap when nothing changed, so it can be called every second.
  void refresh(uint8_t tempUnit, bool clock24h, const char* ip);
  // Drives the hero/detail icon animation phases; cheap no-op most calls.
  // Hidden pages do not animate (each phase redraw rebuilds LVGL objects).
  void tickAnim(uint32_t nowMs, bool pageVisible) {
    // Each icon frame rebuilds its LVGL objects, so keep animation to the
    // single hero icon at a gentle rate. Forecast-row icons stay static;
    // animating seven icons made this page laggy to touch.
    if (pageVisible && !detailVisible_) {
      icon_.animate(nowMs, 900);
      // Animate every forecast icon as well, staggered so their phase changes
      // do not all invalidate in the same frame. Slower period keeps the full
      // screen flushes per second modest on this panel.
      for (int i = 0; i < kRows; i++) {
        if (rows_[i].box != nullptr && !lv_obj_has_flag(rows_[i].box, LV_OBJ_FLAG_HIDDEN)) {
          rows_[i].icon.animate(nowMs + (uint32_t)i * 200, 3600);
        }
      }
    }
    if (detailBuilt_ && detailVisible_) dIcon_.animate(nowMs, 900);
  }
  void onDetailHidden() { detailVisible_ = false; }
  void setOpenDetailCallback(void (*cb)(int day)) { openDetail_ = cb; }
  void setOpenReportCallback(void (*cb)(int day)) { openReport_ = cb; }
  void showDetail(int day);

 private:
  struct Row {
    lv_obj_t* box = nullptr;
    lv_obj_t* day = nullptr;
    lv_obj_t* rain = nullptr;
    lv_obj_t* lo = nullptr;
    lv_obj_t* hi = nullptr;
    lv_obj_t* fill = nullptr;
    lv_obj_t* rule = nullptr;
    WxIcon icon;
  };
  static constexpr int kRows = kWxDays - 1;

  struct Cell {
    lv_obj_t* box = nullptr;
    lv_obj_t* time = nullptr;
    lv_obj_t* temp = nullptr;
    lv_obj_t* rain = nullptr;
  };

  static void onHeroTap(lv_event_t* e);
  static void onRowTap(lv_event_t* e);
  static void onHeroLong(lv_event_t* e);
  static void onRowLong(lv_event_t* e);
  static void onReportTap(lv_event_t* e);
  void openDay(int day) { if (openDetail_) openDetail_(day); }
  void openReport(int day) { if (openReport_) openReport_(day); }

  void showMessage(const char* line1, const char* line2);
  void showData(const WxData& d, uint8_t unit, bool clock24h);
  void showDetailFor(const WxData& d, uint8_t unit, bool clock24h, int day);

  lv_obj_t* hero_ = nullptr;
  lv_obj_t* place_ = nullptr;
  lv_obj_t* temp_ = nullptr;
  lv_obj_t* cond_ = nullptr;
  lv_obj_t* hiLo_ = nullptr;
  lv_obj_t* msg_ = nullptr;
  WxIcon icon_;
  lv_obj_t* feels_ = nullptr;
  lv_obj_t* humid_ = nullptr;
  lv_obj_t* wind_ = nullptr;
  lv_obj_t* sunrise_ = nullptr;
  lv_obj_t* sunset_ = nullptr;
  lv_obj_t* forecast_ = nullptr;
  Row rows_[kRows];

  // Report overlay.
  lv_obj_t* rTitle_ = nullptr;
  lv_obj_t* rBody_ = nullptr;
  bool reportBuilt_ = false;
  int shownReportDay_ = -1;

  // Detail page.
  lv_obj_t* dTitle_ = nullptr;
  lv_obj_t* dCond_ = nullptr;
  lv_obj_t* dMeta_ = nullptr;
  lv_obj_t* dSun_ = nullptr;
  WxIcon dIcon_;
  Cell cells_[24];
  int shownDay_ = -1;

  bool built_ = false;
  bool detailBuilt_ = false;
  uint32_t shownVersion_ = 0xFFFFFFFF;
  WxState shownState_ = WxState::Ok;
  bool shownHave_ = false;
  uint8_t shownUnit_ = 255;
  bool shownClock_ = false;
  uint8_t detailUnit_ = 255;
  bool detailClock_ = false;
  int lastDetailDay_ = -2;
  uint32_t lastDetailVersion_ = 0xFFFFFFFF;
  bool detailVisible_ = false;

  static WeatherPage* self_;
  void (*openDetail_)(int day) = nullptr;
  void (*openReport_)(int day) = nullptr;
  void tapDay(int day);
  uint32_t lastTapMs_ = 0;
  int lastTapDay_ = -1;
};
