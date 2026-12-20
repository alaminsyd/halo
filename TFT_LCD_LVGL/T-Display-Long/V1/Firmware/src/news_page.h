#pragma once

#include <stdint.h>

#include <lvgl.h>

#include "news_service.h"

// Quote of the day (refreshed hourly) and the headlines page: top stories
// from SBS (local) and the BBC (international), each row opening the
// detail overlay with the full summary.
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

 private:
  struct Row {
    lv_obj_t* box = nullptr;
    lv_obj_t* idx = nullptr;
    lv_obj_t* title = nullptr;
    lv_obj_t* when = nullptr;
  };
  lv_obj_t* localHead_ = nullptr;
  lv_obj_t* intlHead_ = nullptr;
  lv_obj_t* emptyMsg_ = nullptr;
  Row local_[kNewsMax];
  Row intl_[kNewsMax];

  bool built_ = false;
  uint32_t shownVersion_ = 0xFFFFFFFF;
};
