#pragma once

#include <stdint.h>

#include <lvgl.h>

#include "news_service.h"

// Quote of the day (refreshed every 30 minutes) and the headlines
// page: one merged top-6 breaking-news list, local and international
// mixed regardless of origin.
class QuotePage {
 public:
  void build(lv_obj_t* tile);
  void refresh();

 private:
  lv_obj_t* quote_ = nullptr;
  lv_obj_t* author_ = nullptr;
  lv_obj_t* updated_ = nullptr;
  bool built_ = false;
  uint32_t shownVersion_ = 0xFFFFFFFF;
};

class NewsPage {
 public:
  void build(lv_obj_t* tile);
  void refresh();
  void setOpenDetailCallback(void (*cb)(int idx));

 private:
  struct Row {
    lv_obj_t* box = nullptr;
    lv_obj_t* idx = nullptr;
    lv_obj_t* title = nullptr;
    lv_obj_t* when = nullptr;
  };
  lv_obj_t* emptyMsg_ = nullptr;
  Row rows_[kTopNews];

  bool built_ = false;
  uint32_t shownVersion_ = 0xFFFFFFFF;
  static void onRowTap(lv_event_t* e);
};
