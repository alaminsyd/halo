#include "news_page.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

namespace {
constexpr uint32_t kCard = 0x141820;
constexpr uint32_t kText = 0xF4F7FB;
constexpr uint32_t kMuted = 0x93A0B5;
constexpr uint32_t kAccent = 0x5AA9FF;

lv_color_t hex(uint32_t c) { return lv_color_hex(c); }

lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, uint32_t color) {
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, hex(color), 0);
  return l;
}

lv_obj_t* card(lv_obj_t* parent, int h) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_set_width(o, lv_pct(100));
  lv_obj_set_height(o, h);
  lv_obj_set_style_bg_color(o, hex(kCard), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(o, 0, 0);
  lv_obj_set_style_radius(o, 14, 0);
  lv_obj_set_style_pad_all(o, 10, 0);
  lv_obj_set_style_shadow_width(o, 0, 0);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

// "Mon, 20 Dec 2026 19:00:00 +1100" -> "20 Dec 19:00"
void shortWhen(const char* when, char* out, size_t n) {
  out[0] = 0;
  if (when == nullptr || when[0] == 0) return;
  // Find the day number: first digit run followed by space + month letters.
  const char* p = when;
  while (*p && !(*p >= '0' && *p <= '9')) p++;
  if (!*p) return;
  const char* dayStart = p;
  while (*p && *p >= '0' && *p <= '9') p++;
  if (*p != ' ') return;
  p++;  // month starts here
  const char* monStart = p;
  while (*p && *p != ' ') p++;
  if (p - monStart < 3) return;
  char mon[4] = {monStart[0], monStart[1], monStart[2], 0};
  // Time HH:MM is the next token.
  while (*p && *p != ' ') p++;  // year
  if (*p == ' ') p++;
  const char* tStart = p;
  while (*p && *p != ' ') p++;
  if (p - tStart < 5) return;
  snprintf(out, n, "%.*s %.*s %.*s", (int)(dayStart < p ? 2 : 2), dayStart, 3, mon, 5, tStart);
}
}  // namespace

void QuotePage::build(lv_obj_t* tile) {
  lv_obj_t* c = card(tile, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(c, 1);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(c, 20, 0);
  lv_obj_set_style_pad_row(c, 16, 0);
  label(c, "QUOTE OF THE DAY", &lv_font_montserrat_12, kAccent);
  quote_ = label(c, "Loading today's quote...", &lv_font_montserrat_18, kText);
  lv_obj_set_width(quote_, lv_pct(100));
  lv_label_set_long_mode(quote_, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(quote_, LV_TEXT_ALIGN_CENTER, 0);
  author_ = label(c, "", &lv_font_montserrat_14, kMuted);
  updated_ = label(c, "", &lv_font_montserrat_12, kMuted);

  lv_obj_t* btn = lv_obj_create(tile);
  lv_obj_set_width(btn, lv_pct(100));
  lv_obj_set_height(btn, 56);
  lv_obj_set_style_radius(btn, 14, 0);
  lv_obj_set_style_border_width(btn, 0, 0);
  lv_obj_set_style_pad_all(btn, 0, 0);
  lv_obj_set_style_shadow_width(btn, 0, 0);
  lv_obj_set_style_bg_color(btn, hex(0x2C3544), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(btn, [](lv_event_t*) { newsSvc().requestQuote(); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* m = label(btn, "NEXT QUOTE", &lv_font_montserrat_18, kText);
  lv_obj_center(m);
  lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
  built_ = true;
}

void QuotePage::refresh() {
  if (!built_) return;
  NewsService& svc = newsSvc();
  if (svc.version() == shownVersion_) return;
  shownVersion_ = svc.version();
  NewsData d;
  if (svc.snapshot(d) && d.quote[0]) {
    lv_label_set_text(quote_, d.quote);
    char buf[72];
    snprintf(buf, sizeof(buf), "-- %s", d.author);
    lv_label_set_text(author_, buf);
    snprintf(buf, sizeof(buf), "Updated %lu min ago", (unsigned long)((millis() - d.fetchedMs) / 60000UL));
    lv_label_set_text(updated_, buf);
  }
}

void NewsPage::build(lv_obj_t* tile) {
  lv_obj_t* head = label(tile, "NEWS OF THE HOUR", &lv_font_montserrat_12, kAccent);
  lv_obj_set_width(head, lv_pct(100));
  for (int i = 0; i < kTopNews; i++) {
    Row& r = rows_[i];
    r.box = card(tile, 88);
    lv_obj_set_flex_flow(r.box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(r.box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(r.box, 8, 0);
    lv_obj_set_style_pad_row(r.box, 2, 0);
    // Panel is only 180px wide: index/time share a slim top line so the
    // headline gets the full width instead of a ~90px sliver.
    lv_obj_t* top = lv_obj_create(r.box);
    lv_obj_set_width(top, lv_pct(100));
    lv_obj_set_height(top, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(top, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(top, 0, 0);
    lv_obj_set_style_pad_all(top, 0, 0);
    lv_obj_clear_flag(top, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    r.idx = label(top, "", &lv_font_montserrat_14, kAccent);
    r.when = label(top, "", &lv_font_montserrat_12, kMuted);
    lv_obj_set_style_text_align(r.when, LV_TEXT_ALIGN_RIGHT, 0);
    r.title = label(r.box, "", &lv_font_montserrat_12, kText);
    lv_obj_set_width(r.title, lv_pct(100));
    lv_label_set_long_mode(r.title, LV_LABEL_LONG_WRAP);
  }
  emptyMsg_ = label(tile, "Fetching headlines...", &lv_font_montserrat_14, kMuted);
  lv_obj_set_width(emptyMsg_, lv_pct(100));
  lv_obj_set_style_text_align(emptyMsg_, LV_TEXT_ALIGN_CENTER, 0);
  built_ = true;
}

void NewsPage::refresh() {
  if (!built_) return;
  NewsService& svc = newsSvc();
  if (svc.version() == shownVersion_) return;
  shownVersion_ = svc.version();
  NewsData d;
  bool have = svc.snapshot(d);
  for (int i = 0; i < kTopNews; i++) {
    Row& r = rows_[i];
    if (have && i < d.nItems && d.items[i].title[0]) {
      lv_obj_clear_flag(r.box, LV_OBJ_FLAG_HIDDEN);
      char num[4];
      snprintf(num, sizeof(num), "%d.", i + 1);
      lv_label_set_text(r.idx, num);
      lv_label_set_text(r.title, d.items[i].title);
      char when[28];
      shortWhen(d.items[i].when, when, sizeof(when));
      lv_label_set_text(r.when, when);
    } else {
      lv_obj_add_flag(r.box, LV_OBJ_FLAG_HIDDEN);
    }
  }
  if (have && d.nItems > 0) {
    lv_obj_add_flag(emptyMsg_, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_clear_flag(emptyMsg_, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(emptyMsg_, svc.state() == NewsState::NoWifi ? "No Wi-Fi yet" : "Fetching headlines...");
  }
}
