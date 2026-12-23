#include "stock_page.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "stock_feed.h"
#include "touch_in.h"

namespace {
constexpr uint32_t kCard = 0x141820;
constexpr uint32_t kText = 0xF4F7FB;
constexpr uint32_t kMuted = 0x93A0B5;
constexpr uint32_t kFaint = 0x5B667A;
constexpr uint32_t kAccent = 0x5AA9FF;
constexpr uint32_t kUp = 0x4CD97B;
constexpr uint32_t kDown = 0xFF5C5C;
void (*g_openStock)(int slot) = nullptr;

lv_color_t hex(uint32_t c) { return lv_color_hex(c); }

lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, uint32_t color) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, hex(color), 0);
  return l;
}

lv_obj_t* plain(lv_obj_t* parent, int w, int h) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  if (w == LV_PCT(100)) lv_obj_set_width(o, lv_pct(100));
  else lv_obj_set_width(o, w);
  lv_obj_set_height(o, h);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

lv_obj_t* card(lv_obj_t* parent, int w, int h, int radius, int pad) {
  lv_obj_t* o = plain(parent, w, h);
  lv_obj_set_style_bg_color(o, hex(kCard), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, radius, 0);
  lv_obj_set_style_pad_all(o, pad, 0);
  return o;
}

void fmtPrice(char* buf, size_t n, float p) {
  if (p >= 10000.0f) snprintf(buf, n, "%.0f", p);
  else snprintf(buf, n, "%.2f", p);
}

void fmtChg(char* buf, size_t n, float c) {
  snprintf(buf, n, "%+.2f%%", c);
}
}  // namespace

void StockPage::buildChart(lv_obj_t* parent, lv_obj_t*& chart, lv_chart_series_t*& ser,
                           lv_coord_t* arr, int w, int h, uint32_t color) {
  chart = lv_chart_create(parent);
  lv_obj_set_size(chart, w, h);
  lv_chart_set_type(chart, LV_CHART_TYPE_LINE);
  lv_chart_set_point_count(chart, kChartPts);
  lv_chart_set_div_line_count(chart, 0, 0);
  lv_obj_set_style_bg_opa(chart, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(chart, 0, 0);
  lv_obj_set_style_pad_all(chart, 0, 0);
  lv_obj_set_style_radius(chart, 0, 0);
  lv_obj_set_style_line_width(chart, 2, LV_PART_ITEMS);
  lv_obj_set_style_size(chart, 0, LV_PART_INDICATOR);
  lv_obj_clear_flag(chart, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  for (int i = 0; i < kChartPts; i++) arr[i] = LV_CHART_POINT_NONE;
  ser = lv_chart_add_series(chart, hex(color), LV_CHART_AXIS_PRIMARY_Y);
  lv_chart_set_ext_y_array(chart, ser, arr);
  lv_chart_set_range(chart, LV_CHART_AXIS_PRIMARY_Y, -10, 10);
}

void StockPage::applyChart(lv_obj_t* chart, lv_chart_series_t* ser, lv_coord_t* arr,
                           const int8_t* spark, uint8_t n, uint32_t color) {
  if (chart == nullptr) return;
  lv_chart_set_series_color(chart, ser, hex(color));
  int16_t mn = 127, mx = -127;
  for (int i = 0; i < kChartPts; i++) {
    int v = (n > 0) ? spark[(i * n) / kChartPts] : 0;
    arr[i] = (lv_coord_t)v;
    if (v < mn) mn = (int16_t)v;
    if (v > mx) mx = (int16_t)v;
  }
  if (mx - mn < 4) { mn -= 2; mx += 2; }
  lv_chart_set_range(chart, LV_CHART_AXIS_PRIMARY_Y, (lv_coord_t)(mn - 2), (lv_coord_t)(mx + 2));
  lv_chart_refresh(chart);
}

void StockPage::setOpenDetailCallback(void (*cb)(int slot)) { g_openStock = cb; }

void StockPage::onCardTap(lv_event_t* e) {
  if (touchDragged()) return;
  if (g_openStock != nullptr) g_openStock((int)(intptr_t)lv_event_get_user_data(e));
}

void StockPage::build(lv_obj_t* tile) {
  lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(tile, 0, 0);

  lv_obj_t* head = label(tile, "MARKET TREND", &lv_font_montserrat_12, kAccent);
  lv_obj_set_width(head, lv_pct(100));
  lv_obj_set_style_text_align(head, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_letter_space(head, 1, 0);

  // Index hero card: name + change on the left, price on the right, big
  // sparkline underneath.
  lv_obj_t* idx = card(tile, LV_PCT(100), 122, 14, 8);
  lv_obj_add_flag(idx, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(idx, StockPage::onCardTap, LV_EVENT_CLICKED, (void*)(intptr_t)0);
  lv_obj_set_flex_flow(idx, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(idx, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(idx, 2, 0);
  lv_obj_t* idxTop = plain(idx, LV_PCT(100), 38);
  lv_obj_set_flex_flow(idxTop, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(idxTop, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t* idxLeft = plain(idxTop, LV_SIZE_CONTENT, 36);
  lv_obj_set_width(idxLeft, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(idxLeft, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(idxLeft, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  idxName_ = label(idxLeft, "S&P 500", &lv_font_montserrat_12, kMuted);
  idxChg_ = label(idxLeft, "--", &lv_font_montserrat_14, kMuted);
  idxPrice_ = label(idxTop, "--", &lv_font_montserrat_18, kText);
  buildChart(idx, idxChart_, idxSer_, idxPts_, 146, 60, kAccent);

  // Four stock cards.
  for (int i = 0; i < 4; i++) {
    Card& c = cards_[i];
    lv_obj_t* box = card(tile, LV_PCT(100), 100, 14, 8);
    lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(box, StockPage::onCardTap, LV_EVENT_CLICKED, (void*)(intptr_t)(i + 1));
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(box, 4, 0);
    lv_obj_t* left = plain(box, LV_SIZE_CONTENT, 84);
    lv_obj_set_flex_grow(left, 1);
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(left, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_t* symRow = plain(left, LV_PCT(100), 20);
    lv_obj_set_flex_flow(symRow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(symRow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    c.sym = label(symRow, "---", &lv_font_montserrat_16, kText);
    c.name = label(left, "", &lv_font_montserrat_12, kMuted);
    lv_obj_set_width(c.name, lv_pct(100));
    lv_label_set_long_mode(c.name, LV_LABEL_LONG_DOT);
    c.price = label(left, "--", &lv_font_montserrat_14, kText);
    lv_obj_t* right = plain(box, 70, 84);
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(right, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_row(right, 2, 0);
    c.chg = label(right, "--", &lv_font_montserrat_12, kMuted);
    lv_obj_set_width(c.chg, LV_PCT(100));
    lv_obj_set_style_text_align(c.chg, LV_TEXT_ALIGN_RIGHT, 0);
    buildChart(right, c.chart, c.ser, c.pts, 68, 52, kAccent);
  }

  foot_ = label(tile, "Waiting for market feed...", &lv_font_montserrat_12, kFaint);
  lv_obj_set_width(foot_, lv_pct(100));
  lv_obj_set_style_text_align(foot_, LV_TEXT_ALIGN_CENTER, 0);
  built_ = true;
  refresh();
}

void StockPage::refresh() {
  if (!built_) return;
  const StockSnapshot& s = stockSnapshot();
  if (s.valid && s.rev != seenRev_) {
    seenRev_ = s.rev;
    char buf[24];
    lv_label_set_text(idxName_, s.idxName[0] ? s.idxName : "INDEX");
    fmtPrice(buf, sizeof(buf), s.idxPrice);
    lv_label_set_text(idxPrice_, buf);
    fmtChg(buf, sizeof(buf), s.idxChg);
    lv_label_set_text(idxChg_, buf);
    uint32_t icol = s.idxChg >= 0 ? kUp : kDown;
    lv_obj_set_style_text_color(idxChg_, hex(icol), 0);
    applyChart(idxChart_, idxSer_, idxPts_, s.idxSpark, s.idxPts, icol);
    for (int i = 0; i < 4; i++) {
      Card& c = cards_[i];
      if (i < (int)s.count) {
        const StockQuote& q = s.items[i];
        lv_label_set_text(c.sym, q.sym);
        lv_label_set_text(c.name, q.name);
        fmtPrice(buf, sizeof(buf), q.price);
        lv_label_set_text(c.price, buf);
        fmtChg(buf, sizeof(buf), q.chg);
        lv_label_set_text(c.chg, buf);
        uint32_t col = q.chg >= 0 ? kUp : kDown;
        lv_obj_set_style_text_color(c.chg, hex(col), 0);
        applyChart(c.chart, c.ser, c.pts, q.spark, q.pts, col);
      } else {
        lv_label_set_text(c.sym, "---");
        lv_label_set_text(c.name, "");
        lv_label_set_text(c.price, "--");
        lv_label_set_text(c.chg, "--");
        lv_obj_set_style_text_color(c.chg, hex(kMuted), 0);
      }
    }
    char foot[48];
    struct tm ltm;
    time_t t = (time_t)s.updated;
    if (localtime_r(&t, &ltm)) {
      snprintf(foot, sizeof(foot), "Updated %02d:%02d · CNBC", ltm.tm_hour, ltm.tm_min);
    } else {
      snprintf(foot, sizeof(foot), "Updated · CNBC");
    }
    lv_label_set_text(foot_, foot);
  }
}
