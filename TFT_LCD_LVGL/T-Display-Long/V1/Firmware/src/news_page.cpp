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

NewsPage* NewsPage::self_ = nullptr;

void QuotePage::build(lv_obj_t* tile) {
  lv_obj_t* c = card(tile, 520);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(c, 20, 0);
  lv_obj_set_style_pad_row(c, 16, 0);
  label(c, "QUOTE OF THE DAY", &lv_font_montserrat_12, kAccent);
  lv_obj_t* mark = label(c, "\xE2\x80\x9C", &lv_font_montserrat_48, kAccent);
  lv_obj_set_height(mark, 40);
  quote_ = label(c, "Loading today's quote...", &lv_font_montserrat_28, kText);
  lv_obj_set_width(quote_, lv_pct(100));
  lv_label_set_long_mode(quote_, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(quote_, LV_TEXT_ALIGN_CENTER, 0);
  author_ = label(c, "", &lv_font_montserrat_18, kMuted);
  updated_ = label(c, "", &lv_font_montserrat_12, kMuted);
  lv_obj_t* btn = lv_obj_create(c);
  lv_obj_set_width(btn, lv_pct(80));
  lv_obj_set_height(btn, 52);
  lv_obj_set_style_radius(btn, 14, 0);
  lv_obj_set_style_border_width(btn, 0, 0);
  lv_obj_set_style_pad_all(btn, 0, 0);
  lv_obj_set_style_shadow_width(btn, 0, 0);
  lv_obj_set_style_bg_color(btn, hex(0x2C3544), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(btn, [](lv_event_t*) { newsSvc().requestQuote(); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* m = label(btn, "NEW QUOTE", &lv_font_montserrat_18, kText);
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

void NewsPage::onRowTap(lv_event_t* e) {
  if (self_ == nullptr) return;
  int packed = (int)(intptr_t)lv_event_get_user_data(e);
  self_->openRow(packed >> 8, packed & 0xFF);
}

void NewsPage::build(lv_obj_t* tile) {
  self_ = this;
  auto makeSection = [&](const char* heading, Row* rows) {
    lv_obj_t* head = label(tile, heading, &lv_font_montserrat_12, kMuted);
    lv_obj_set_width(head, lv_pct(100));
    lv_obj_set_style_text_letter_space(head, 2, 0);
    for (int i = 0; i < kNewsMax; i++) {
      Row& r = rows[i];
      r.box = card(tile, 66);
      lv_obj_add_flag(r.box, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_add_event_cb(r.box, NewsPage::onRowTap, LV_EVENT_CLICKED,
                          (void*)(intptr_t)(((heading[0] == 'I' ? 1 : 0) << 8) | i));
      lv_obj_set_flex_flow(r.box, LV_FLEX_FLOW_ROW);
      lv_obj_set_flex_align(r.box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
      lv_obj_set_style_pad_column(r.box, 8, 0);
      r.idx = label(r.box, "", &lv_font_montserrat_14, kAccent);
      r.title = label(r.box, "", &lv_font_montserrat_12, kText);
      lv_obj_set_width(r.title, 112);
      lv_label_set_long_mode(r.title, LV_LABEL_LONG_WRAP);
      r.when = label(r.box, "", &lv_font_montserrat_12, kMuted);
      lv_obj_set_width(r.when, 34);
      lv_obj_set_style_text_align(r.when, LV_TEXT_ALIGN_RIGHT, 0);
    }
  };
  makeSection("LOCAL NEWS - SBS", local_);
  makeSection("INTERNATIONAL - BBC", intl_);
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
  auto fill = [&](Row* rows, const NewsItem* items, int count) {
    for (int i = 0; i < kNewsMax; i++) {
      if (have && i < count && items[i].title[0]) {
        lv_obj_clear_flag(rows[i].box, LV_OBJ_FLAG_HIDDEN);
        char num[4];
        snprintf(num, sizeof(num), "%d.", i + 1);
        lv_label_set_text(rows[i].idx, num);
        lv_label_set_text(rows[i].title, items[i].title);
        char when[28];
        shortWhen(items[i].when, when, sizeof(when));
        lv_label_set_text(rows[i].when, when);
      } else {
        lv_obj_add_flag(rows[i].box, LV_OBJ_FLAG_HIDDEN);
      }
    }
  };
  fill(local_, d.local, d.nLocal);
  fill(intl_, d.intl, d.nIntl);
  if (have && (d.nLocal > 0 || d.nIntl > 0)) {
    lv_obj_add_flag(emptyMsg_, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_clear_flag(emptyMsg_, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(emptyMsg_, svc.state() == NewsState::NoWifi ? "No Wi-Fi yet" : "Fetching headlines...");
  }
}
