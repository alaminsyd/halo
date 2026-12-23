#include "halo_ui.h"
#include "fonts/alert_fonts.h"
#include "ble_icon.h"
#include "status_icons.h"

#include <Arduino.h>
#include <esp_flash.h>
#include <esp_heap_caps.h>
#include <WiFi.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "aqi.h"
#include "backlight.h"
#include "ble_hub.h"
#include "event_log.h"
#include "board_pins.h"
#include "halo_version.h"
#include "network_service.h"
#include "night_mode.h"
#include "ring_light.h"
#include "sensor_hub.h"
#include "settings.h"
#include "stock_feed.h"
#include "touch_in.h"
#include "trend_history.h"
#include "weather_service.h"

namespace {
HaloUi g_ui;

constexpr uint32_t kCard = 0x141820;
constexpr uint32_t kText = 0xF4F7FB;
constexpr uint32_t kMuted = 0x93A0B5;
constexpr uint32_t kGood = 0x3DDC97;
constexpr uint32_t kBleBlue = 0x4DA6FF;
constexpr uint32_t kMod = 0xE6C85C;
constexpr uint32_t kUsg = 0xF0A04B;
constexpr uint32_t kBad = 0xF07167;
constexpr uint32_t kWorse = 0xC084FC;
constexpr uint32_t kWorst = 0xC43B4E;

lv_color_t hex(uint32_t c) { return lv_color_hex(c); }

void styleTile(lv_obj_t* tile) {
  lv_obj_set_style_bg_color(tile, hex(0x000000), 0);
  lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(tile, 0, 0);
  lv_obj_set_style_pad_left(tile, 8, 0);
  lv_obj_set_style_pad_right(tile, 8, 0);
  lv_obj_set_style_pad_top(tile, 8, 0);
  lv_obj_set_style_pad_bottom(tile, 14, 0);
  lv_obj_set_style_pad_row(tile, 6, 0);
  lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t* card(lv_obj_t* parent, lv_coord_t height) {
  lv_obj_t* obj = lv_obj_create(parent);
  lv_obj_set_width(obj, lv_pct(100));
  lv_obj_set_height(obj, height);
  lv_obj_set_style_bg_color(obj, hex(kCard), 0);
  lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(obj, 0, 0);
  lv_obj_set_style_radius(obj, 16, 0);
  lv_obj_set_style_pad_all(obj, 8, 0);
  lv_obj_set_style_shadow_width(obj, 0, 0);
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
  return obj;
}

// Settings control row styled like a dashboard card.
lv_obj_t* rowCard(lv_obj_t* parent, lv_coord_t height) {
  lv_obj_t* obj = lv_obj_create(parent);
  lv_obj_set_width(obj, lv_pct(100));
  lv_obj_set_height(obj, height);
  lv_obj_set_style_bg_color(obj, hex(kCard), 0);
  lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(obj, 0, 0);
  lv_obj_set_style_radius(obj, 12, 0);
  lv_obj_set_style_pad_all(obj, 4, 0);
  lv_obj_set_style_shadow_width(obj, 0, 0);
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
  return obj;
}

lv_obj_t* statusRail(lv_obj_t* parent) {
  lv_obj_t* bar = lv_obj_create(parent);
  lv_obj_set_size(bar, 4, lv_pct(68));
  lv_obj_add_flag(bar, LV_OBJ_FLAG_IGNORE_LAYOUT);
  // Sit in the left padding, clear of the text that starts at the content edge.
  lv_obj_align(bar, LV_ALIGN_LEFT_MID, -12, 0);
  lv_obj_set_style_radius(bar, 3, 0);
  lv_obj_set_style_border_width(bar, 0, 0);
  lv_obj_set_style_bg_color(bar, hex(kMuted), 0);
  lv_obj_clear_flag(bar, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  return bar;
}

void pinLeft(lv_obj_t* obj, lv_coord_t y) {
  lv_obj_add_flag(obj, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_align(obj, LV_ALIGN_LEFT_MID, 6, y);
}

lv_obj_t* text(lv_obj_t* parent, const char* value, const lv_font_t* font, uint32_t color) {
  lv_obj_t* label = lv_label_create(parent);
  lv_label_set_text(label, value);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_color(label, hex(color), 0);
  return label;
}

lv_color_t aqiColor(int aqi, bool evacuate) {
  if (evacuate || aqi > 300) return hex(kWorst);
  if (aqi <= 50) return hex(kGood);
  if (aqi <= 100) return hex(kMod);
  if (aqi <= 150) return hex(kUsg);
  if (aqi <= 200) return hex(kBad);
  return hex(kWorse);
}

lv_color_t upperBand(float v, float green, float yellow, float orange) {
  if (v <= green) return hex(kGood);
  if (v <= yellow) return hex(kMod);
  if (orange >= 0 && v <= orange) return hex(kUsg);
  return hex(kBad);
}

lv_color_t tempColor(float c) {
  if (c >= 18 && c <= 24) return hex(kGood);
  if ((c > 24 && c <= 27) || (c >= 16 && c < 18)) return hex(kMod);
  if ((c > 27 && c <= 30) || (c >= 10 && c < 16)) return hex(kUsg);
  return hex(kBad);
}

lv_color_t humColor(float h) {
  if (h >= 30 && h <= 50) return hex(kGood);
  if ((h > 50 && h <= 60) || (h >= 20 && h < 30)) return hex(kMod);
  if ((h > 60 && h <= 70) || (h >= 10 && h < 20)) return hex(kUsg);
  return hex(kBad);
}

float shownTemp(float celsius, uint8_t unit) {
  if (unit == TEMP_C) return celsius;
  if (unit == TEMP_K) return celsius + 273.15f;
  return celsius * 9.0f / 5.0f + 32.0f;
}

const char* unitSuffix(uint8_t unit) {
  if (unit == TEMP_C) return "C";
  if (unit == TEMP_K) return "K";
  return "F";
}

void setReading(lv_obj_t* label, const char* text) {
  lv_label_set_text(label, text);
  // Six characters ("100.00", "6924.92") run into the name and unit at 28px.
  lv_obj_set_style_text_font(label, strlen(text) >= 6 ? &lv_font_montserrat_18 : &lv_font_montserrat_28, 0);
}

void placeVoc(lv_obj_t* word, lv_obj_t* tag, const char* quality) {
  // "Very abnormal" and "Extremely abnormal" break onto two lines so the 28px index keeps its size.
  char label[32];
  snprintf(label, sizeof(label), "%s", quality != nullptr ? quality : "--");
  char* space = strchr(label, ' ');
  if (space != nullptr) *space = '\n';
  lv_label_set_text(word, label);
  lv_obj_align(tag, LV_ALIGN_LEFT_MID, 6, space != nullptr ? -25 : -9);
  lv_obj_align(word, LV_ALIGN_LEFT_MID, 6, 9);
}

float clampStep(float value, float lo, float hi) {
  if (value < lo) return lo;
  if (value > hi) return hi;
  return value;
}
}  // namespace

HaloUi& ui() { return g_ui; }

void HaloUi::updateDots() {
  for (int i = 0; i < kPages; i++) {
    if (dots_[i] == nullptr) continue;
    lv_obj_set_style_bg_color(dots_[i], hex(i == page_ ? kText : 0x2C3544), 0);
  }
}

void HaloUi::pageSlideExec(void* var, int32_t v) {
  lv_obj_scroll_to_x((lv_obj_t*)var, (lv_coord_t)v, LV_ANIM_OFF);
}

void HaloUi::pageSlideDone(lv_anim_t* a) {
  (void)a;
  ui().finishPageSlide();
}

void HaloUi::finishPageSlide() {
  pageAnimating_ = false;
  if (tv_) lv_obj_set_tile_id(tv_, page_, 0, LV_ANIM_OFF);
}

void HaloUi::showPage(int page, const char* why) {
  if (page < 0) page = kPages - 1;
  if (page >= kPages) page = 0;
  // Neighbors slide. Wrapping from the last page to the first would travel
  // through the page in between, so that jump stays a snap.
  int prev = page_;
  int distance = page - page_;
  if (distance < 0) distance = -distance;
  if (page != page_) evlog("PAGE %d->%d by %s", page_, page, why);
  page_ = page;
  if (tv_) {
    if (distance == 1 && page != prev) {
      // Own short slide (kPageSlideMs) instead of LVGL's fixed 200-400 ms
      // scroll animation, which overruns the 30 ms frame budget badly.
      lv_obj_update_layout(tv_);
      lv_coord_t from = lv_obj_get_scroll_x(tv_);
      lv_coord_t to = (lv_coord_t)page_ * lv_obj_get_content_width(tv_);
      lv_anim_del(tv_, nullptr);
      pageAnimating_ = true;
      lv_anim_t a;
      lv_anim_init(&a);
      lv_anim_set_var(&a, tv_);
      lv_anim_set_values(&a, from, to);
      lv_anim_set_time(&a, kPageSlideMs);
      lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
      lv_anim_set_exec_cb(&a, HaloUi::pageSlideExec);
      lv_anim_set_ready_cb(&a, HaloUi::pageSlideDone);
      lv_anim_start(&a);
    } else {
      pageAnimating_ = false;
      lv_obj_set_tile_id(tv_, page_, 0, LV_ANIM_OFF);
    }
  }
  lastAutoMs_ = millis();
  updateDots();
}

void HaloUi::swapDataPages() {
  // Auto-rotate cycles the six data pages in their on-screen order:
  // Weather, Stock, News, Quote, Air, Gases. If the current page is outside
  // the set, enter at Weather (page 0).
  static const int kRotate[] = {kWeatherPage, kStockPage, kNewsPage, kQuotePage, kAirPage, kGasPage};
  constexpr int kCount = sizeof(kRotate) / sizeof(kRotate[0]);
  for (int i = 0; i < kCount; i++) {
    if (page_ == kRotate[i]) {
      showPage(kRotate[(i + 1) % kCount], "auto-rotate");
      return;
    }
  }
  showPage(kRotate[0], "auto-rotate");
}

// Manual swipes always navigate freely through every page, rotation on or
// off. Rotation only takes over after pageIntervalS of touch inactivity.
void HaloUi::nextPage() { showPage(page_ + 1, "swipe-left"); }
void HaloUi::prevPage() { showPage(page_ - 1, "swipe-right"); }

void HaloUi::begin() {
  if (wifiNets_ == nullptr) {
    wifiNets_ = static_cast<WifiNet*>(heap_caps_calloc(kWifiMax, sizeof(WifiNet), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (wifiNets_ == nullptr) wifiNets_ = static_cast<WifiNet*>(calloc(kWifiMax, sizeof(WifiNet)));
  }
  if (wifiSaved_ == nullptr) {
    wifiSaved_ = static_cast<WifiSaved*>(heap_caps_calloc(kWifiMax, sizeof(WifiSaved), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (wifiSaved_ == nullptr) wifiSaved_ = static_cast<WifiSaved*>(calloc(kWifiMax, sizeof(WifiSaved)));
  }
  lv_obj_t* screen = lv_scr_act();
  lv_obj_set_style_bg_color(screen, hex(0x000000), 0);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

  tv_ = lv_tileview_create(screen);
  lv_obj_set_size(tv_, HALO_LCD_W, HALO_LCD_H);
  lv_obj_align(tv_, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(tv_, hex(0x000000), 0);
  lv_obj_set_style_border_width(tv_, 0, 0);
  lv_obj_set_style_pad_all(tv_, 0, 0);
  lv_obj_set_scrollbar_mode(tv_, LV_SCROLLBAR_MODE_OFF);
  lv_obj_add_event_cb(tv_, [](lv_event_t* e) {
    HaloUi* self = static_cast<HaloUi*>(lv_event_get_user_data(e));
    // During an own slide animation the tileview reports intermediate tiles;
    // page_ already holds the destination, so ignore those value events.
    if (self->pageAnimating_) { self->lastAutoMs_ = millis(); return; }
    lv_obj_t* active = lv_tileview_get_tile_act(self->tv_);
    for (int i = 0; i < kPages; i++) {
      if (self->tiles_[i] == active && self->page_ != i) {
        evlog("PAGE %d->%d by tileview", self->page_, i);
        self->page_ = i;
      }
    }
    self->updateDots();
    self->lastAutoMs_ = millis();
  }, LV_EVENT_VALUE_CHANGED, this);

  // Finger drags are handled as a completed swipe. Live scrolling fights the
  // full-screen refresh, so the tiles do not scroll under the finger.
  for (int i = 0; i < kPages; i++) {
    tiles_[i] = lv_tileview_add_tile(tv_, i, 0, LV_DIR_NONE);
    styleTile(tiles_[i]);
  }

  buildStock(tiles_[kStockPage]);
  stockPage_.setOpenDetailCallback([](int slot) { ui().openStockDetail(slot); });
  buildWeather(tiles_[kWeatherPage]);
  weatherPage_.setOpenDetailCallback([](int day) { ui().openWeatherDetail(day); });
  weatherPage_.setOpenReportCallback([](int day) { ui().openWeatherReport(day); });
  buildDetailOverlay();
  buildReportOverlay();
  buildTrendOverlay();
  buildStockOverlay();
  buildInfoOverlay();
  buildNews(tiles_[kNewsPage]);
  buildQuote(tiles_[kQuotePage]);
  buildAir(tiles_[kAirPage]);
  buildGases(tiles_[kGasPage]);
  buildDevice(tiles_[kDevicePage]);
  buildBle(tiles_[kBlePage]);
  buildWifi(tiles_[kWiFiPage]);
  buildSettings(tiles_[kSettingsPage]);
  buildSettings2(tiles_[kSettings2Page]);
  buildSettings5(tiles_[kSettings5Page]);
  buildCustomOverlay();
  buildRemoteOverlay();
  buildAlertOverlay();
  updateToggles();
  lv_obj_set_tile_id(tv_, kAirPage, 0, LV_ANIM_OFF);

  lv_obj_t* dock = lv_obj_create(lv_layer_top());
  lv_obj_set_size(dock, 108, 9);
  lv_obj_align(dock, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_opa(dock, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(dock, 0, 0);
  lv_obj_set_style_pad_all(dock, 0, 0);
  lv_obj_set_flex_flow(dock, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(dock, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(dock, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  for (int i = 0; i < kPages; i++) {
    dots_[i] = lv_obj_create(dock);
    lv_obj_set_size(dots_[i], 8, 8);
    lv_obj_set_style_radius(dots_[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(dots_[i], 0, 0);
    lv_obj_clear_flag(dots_[i], LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  }
  updateDots();
  lastAutoMs_ = millis();
}

void HaloUi::buildMenu(lv_obj_t* tile, int slot) {
  // One header on every page: status icons left, clock right. The BLE rune
  // is blue while the proxy pipeline is live (advertising + scanning +
  // MQTT up) and grey otherwise.
  lv_obj_t* header = lv_obj_create(tile);
  lv_obj_set_width(header, lv_pct(100));
  lv_obj_set_height(header, 26);
  lv_obj_set_style_bg_opa(header, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(header, 0, 0);
  lv_obj_set_style_pad_all(header, 0, 0);
  lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(header, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t* brand = lv_obj_create(header);
  lv_obj_set_height(brand, 26);
  lv_obj_set_width(brand, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(brand, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(brand, 0, 0);
  lv_obj_set_style_pad_all(brand, 0, 0);
  lv_obj_set_flex_flow(brand, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(brand, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(brand, 6, 0);
  lv_obj_clear_flag(brand, LV_OBJ_FLAG_SCROLLABLE);
  bleIcon_[slot] = lv_img_create(brand);
  lv_img_set_src(bleIcon_[slot], &kBleIcon);
  lv_obj_set_style_img_recolor_opa(bleIcon_[slot], LV_OPA_COVER, 0);
  lv_obj_set_style_img_recolor(bleIcon_[slot], hex(kMuted), 0);
  lv_obj_clear_flag(bleIcon_[slot], LV_OBJ_FLAG_CLICKABLE);
  mqttIcon_[slot] = lv_img_create(brand);
  lv_img_set_src(mqttIcon_[slot], &kMqttOffRedIcon);
  lv_obj_clear_flag(mqttIcon_[slot], LV_OBJ_FLAG_CLICKABLE);
  wifiIcon_[slot] = lv_img_create(brand);
  lv_img_set_src(wifiIcon_[slot], &kWifiIcon);
  lv_obj_set_style_img_recolor_opa(wifiIcon_[slot], LV_OPA_COVER, 0);
  lv_obj_set_style_img_recolor(wifiIcon_[slot], hex(kBad), 0);
  lv_obj_clear_flag(wifiIcon_[slot], LV_OBJ_FLAG_CLICKABLE);

  timeLabel_[slot] = text(header, "--:--", &lv_font_montserrat_18, kText);
}

void HaloUi::buildQuote(lv_obj_t* tile) {
  // Full screen: no status-icon / clock header (owner request, all units).
  quotePage_.build(tile);
}

void HaloUi::buildNews(lv_obj_t* tile) {
  // Full screen: no status-icon / clock header (owner request, all units).
  newsPage_.build(tile);
}

void HaloUi::buildStock(lv_obj_t* tile) {
  stockPage_.build(tile);
}

void HaloUi::buildWeather(lv_obj_t* tile) {
  lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  // Full screen: no status-icon / clock header (owner request, all units).
  weatherPage_.build(tile);
}

void HaloUi::buildBle(lv_obj_t* tile) {
  buildMenu(tile, kBlePage);
  lv_obj_t* title = text(tile, "BLUETOOTH DEVICES", &lv_font_montserrat_14, kBleBlue);
  bleStatus_ = text(tile, "", &lv_font_montserrat_12, kMuted);
  // Everything is a normal flex-column child of the tile (header, title,
  // status, growing device list, bottom bar) so positioning is decided by
  // the layout, not by absolute offsets fighting the flex flow.
  lv_obj_t* col = lv_obj_create(tile);
  lv_obj_set_width(col, lv_pct(100));
  lv_obj_set_height(col, 0);
  lv_obj_set_flex_grow(col, 1);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(col, 2, 0);
  lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(col, 0, 0);
  lv_obj_set_style_pad_all(col, 0, 0);
  lv_obj_clear_flag(col, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scrollbar_mode(col, LV_SCROLLBAR_MODE_OFF);
  bleEmpty_ = text(col, "No devices seen yet - scanning...", &lv_font_montserrat_14, kMuted);
  lv_obj_set_width(bleEmpty_, lv_pct(100));
  lv_obj_set_style_text_align(bleEmpty_, LV_TEXT_ALIGN_CENTER, 0);
  for (int i = 0; i < kBleRows; i++) {
    BleRow& r = bleRows_[i];
    r.box = card(col, 42);
    lv_obj_add_flag(r.box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(r.box, HaloUi::onBleRowTap, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    lv_obj_set_style_pad_all(r.box, 4, 0);
    lv_obj_set_flex_flow(r.box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r.box, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* left = lv_obj_create(r.box);
    lv_obj_set_width(left, 0);
    lv_obj_set_flex_grow(left, 1);
    lv_obj_set_height(left, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(left, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(left, 0, 0);
    lv_obj_set_style_pad_all(left, 0, 0);
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(left, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(left, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    r.name = text(left, "", &lv_font_montserrat_14, kText);
    lv_obj_set_width(r.name, lv_pct(100));
    lv_label_set_long_mode(r.name, LV_LABEL_LONG_DOT);
    r.mac = text(left, "", &lv_font_montserrat_12, kMuted);
    r.rssi = text(r.box, "", &lv_font_montserrat_12, kBleBlue);
    lv_obj_set_width(r.rssi, 50);
    lv_obj_set_style_text_align(r.rssi, LV_TEXT_ALIGN_RIGHT, 0);
  }
  blePageLbl_ = text(tile, "", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(blePageLbl_, lv_pct(100));
  lv_obj_set_style_text_align(blePageLbl_, LV_TEXT_ALIGN_CENTER, 0);
  // Bottom bar: broadcast and proxy toggles side by side so the list
  // above gets the rest of the screen for device rows.
  lv_obj_t* bar = lv_obj_create(tile);
  lv_obj_set_width(bar, lv_pct(100));
  lv_obj_set_height(bar, 64);
  lv_obj_set_style_bg_opa(bar, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(bar, 0, 0);
  lv_obj_set_style_pad_all(bar, 0, 0);
  lv_obj_set_style_pad_column(bar, 6, 0);
  lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  auto bleToggleBlock = [&](const char* heading, int id) {
    lv_obj_t* blk = lv_obj_create(bar);
    lv_obj_set_height(blk, 64);
    lv_obj_set_width(blk, 0);
    lv_obj_set_flex_grow(blk, 1);
    lv_obj_set_style_bg_color(blk, hex(kCard), 0);
    lv_obj_set_style_bg_opa(blk, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(blk, 0, 0);
    lv_obj_set_style_radius(blk, 14, 0);
    lv_obj_set_style_pad_all(blk, 5, 0);
    lv_obj_set_style_shadow_width(blk, 0, 0);
    lv_obj_set_flex_flow(blk, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(blk, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(blk, 2, 0);
    lv_obj_clear_flag(blk, LV_OBJ_FLAG_SCROLLABLE);
    text(blk, heading, &lv_font_montserrat_12, kMuted);
    lv_obj_t* btn = lv_obj_create(blk);
    lv_obj_set_width(btn, lv_pct(100));
    lv_obj_set_height(btn, 34);
    lv_obj_set_style_radius(btn, 12, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_bg_color(btn, hex(0x2C3544), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(btn, HaloUi::onToggleTap, LV_EVENT_CLICKED, (void*)(intptr_t)id);
    lv_obj_t* lbl = text(btn, "OFF", &lv_font_montserrat_14, kText);
    lv_obj_center(lbl);
    lv_obj_clear_flag(lbl, LV_OBJ_FLAG_CLICKABLE);
    tglBtn_[id] = btn;
    tglLabel_[id] = lbl;
  };
  bleToggleBlock("BROADCAST", TglBle);
  bleToggleBlock("PROXY", TglBleProxy);
}

void HaloUi::refreshBle() {
  BleHub::SeenDevice devs[kBleRows];
  int n = ble().discoveredCount();
  int pages = n > 0 ? (n + kBleRows - 1) / kBleRows : 1;
  if (blePage_ >= pages) blePage_ = pages - 1;
  if (blePage_ < 0) blePage_ = 0;
  char buf[96];
  snprintf(buf, sizeof(buf), "Scan %s  -  Adv %s  -  %d seen",
           ble().scanning() ? "ON" : "off", ble().advertising() ? "ON" : "off",
           ble().discoveredCount());
  if (bleStatus_ != nullptr) {
    const char* cur = lv_label_get_text(bleStatus_);
    if (cur == nullptr || strcmp(cur, buf) != 0) lv_label_set_text(bleStatus_, buf);
  }
  if (blePageLbl_ != nullptr) {
    char pg[24];
    snprintf(pg, sizeof(pg), "Page %d of %d", blePage_ + 1, pages);
    const char* cur = lv_label_get_text(blePageLbl_);
    if (cur == nullptr || strcmp(cur, pg) != 0) lv_label_set_text(blePageLbl_, pg);
  }
  int base = blePage_ * kBleRows;
  int got = ble().seenDevicesRange(base, kBleRows, devs);
  for (int i = 0; i < kBleRows; i++) {
    BleRow& r = bleRows_[i];
    if (r.box == nullptr) continue;
    if (i < got) {
      int di = i;
      lv_obj_clear_flag(r.box, LV_OBJ_FLAG_HIDDEN);
      // Only touch labels whose text actually changed: every set_text
      // reallocates and invalidates, and this runs on each reading update.
      auto setIfChanged = [](lv_obj_t* l, const char* v) {
        const char* cur = lv_label_get_text(l);
        if (cur == nullptr || strcmp(cur, v) != 0) lv_label_set_text(l, v);
      };
      strlcpy(bleRowMac_[i], devs[di].mac, sizeof(bleRowMac_[i]));
      setIfChanged(r.name, devs[di].name[0] ? devs[di].name : "(unnamed)");
      setIfChanged(r.mac, devs[di].mac);
      snprintf(buf, sizeof(buf), "%d dBm", devs[di].rssi);
      setIfChanged(r.rssi, buf);
    } else {
      bleRowMac_[i][0] = 0;
      lv_obj_add_flag(r.box, LV_OBJ_FLAG_HIDDEN);
    }
  }
  if (bleEmpty_ != nullptr) {
    if (n > 0) lv_obj_add_flag(bleEmpty_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(bleEmpty_, LV_OBJ_FLAG_HIDDEN);
  }
}

void HaloUi::buildDetailOverlay() {
  // Tap-only overlay on top of the tileview: never part of swipe navigation
  // or the dot dock. Shown by openWeatherDetail(), dismissed by swipe-right
  // or the BACK button.
  detailOverlay_ = lv_obj_create(lv_layer_top());
  lv_obj_set_size(detailOverlay_, HALO_LCD_W, HALO_LCD_H);
  lv_obj_align(detailOverlay_, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(detailOverlay_, hex(0x000000), 0);
  lv_obj_set_style_bg_opa(detailOverlay_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(detailOverlay_, 0, 0);
  lv_obj_set_style_pad_left(detailOverlay_, 8, 0);
  lv_obj_set_style_pad_right(detailOverlay_, 8, 0);
  lv_obj_set_style_pad_top(detailOverlay_, 8, 0);
  lv_obj_set_style_pad_bottom(detailOverlay_, 14, 0);
  lv_obj_set_style_pad_row(detailOverlay_, 6, 0);
  lv_obj_set_flex_flow(detailOverlay_, LV_FLEX_FLOW_COLUMN);
  // Scrollable (scrollbar hidden) so LVGL generates gesture events for
  // swipe-out; without it the touch only reaches the input driver.
  lv_obj_set_scrollbar_mode(detailOverlay_, LV_SCROLLBAR_MODE_OFF);
  lv_obj_add_flag(detailOverlay_, LV_OBJ_FLAG_HIDDEN);
  // No header on the detail page: content uses the full screen.
  weatherPage_.buildDetailOverlay(detailOverlay_);
  lv_obj_add_event_cb(detailOverlay_, [](lv_event_t* e) {
    int dir = lv_indev_get_gesture_dir(lv_event_get_indev(e));
    evlog("DETAIL gesture dir=%d", (int)dir);
    if (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) ui().hideWeatherDetail();
  }, LV_EVENT_GESTURE, nullptr);
  // Safety net independent of swipe detection: a plain tap anywhere on
  // the overlay closes it (child clicks fire first, so WRITTEN REPORT
  // still opens its overlay before this runs).
  lv_obj_add_event_cb(detailOverlay_, [](lv_event_t*) { ui().hideWeatherDetail(); },
                      LV_EVENT_CLICKED, nullptr);
}

void HaloUi::hideWeatherDetail() {
  if (detailOverlay_ != nullptr && !lv_obj_has_flag(detailOverlay_, LV_OBJ_FLAG_HIDDEN)) {
    evlog("DETAIL closed");
    lv_obj_add_flag(detailOverlay_, LV_OBJ_FLAG_HIDDEN);
    weatherPage_.onDetailHidden();
  }
}

void HaloUi::openWeatherDetail(int day) {
  evlog("DETAIL opened day=%d", day);
  weatherPage_.showDetail(day);
  if (detailOverlay_ != nullptr) {
    lv_obj_clear_flag(detailOverlay_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(detailOverlay_);
  }
}

struct TrendRefInfo {
  const char* about;
  const char* range;
  float goodLo, goodHi, fairLo, fairHi;
};

static const TrendRefInfo& trendRefInfo(int m) {
  static const TrendRefInfo t[TrendHistory::COUNT] = {
      {"Overall air quality index (0-500), driven mainly by PM2.5; lower is cleaner.",
       "Good 0-50   |   Moderate 51-100   |   Unhealthy 101+", 0, 50, 0, 100},
      {"CO2 from the SCD40 - a proxy for stuffiness and how well the room is ventilated.",
       "Good 400-800 ppm   |   Fair 800-1200   |   Stuffy above 1200", 0, 800, 0, 1500},
      {"Nitrogen dioxide from the MiCS-4514 - traffic and combustion exhaust marker.",
       "Good below 0.03 ppm   |   Watch 0.03-0.06   |   High above 0.06", 0, 0.03f, 0, 0.08f},
      {"Carbon monoxide from the MiCS-4514 - incomplete combustion; should stay very low.",
       "Good below 15 ppm   |   Watch 15-30   |   High above 30", 0, 15, 0, 30},
      {"Hydrogen from the MiCS-4514 - baseline trace gas; a rise usually follows other gases.",
       "Good below 0.4 ppm   |   Watch 0.4-1.0   |   High above 1.0", 0, 0.4f, 0, 1.0f},
      {"Methane from the MiCS-4514 - typically near zero indoors, spikes near organics.",
       "Good below 2 ppm   |   Watch 2-10   |   High above 10", 0, 2, 0, 10},
      {"Ethanol from the MiCS-4514 - alcohols and solvents, cleaning products, hand gel.",
       "Good below 0.5 ppm   |   Watch 0.5-1.5   |   High above 1.5", 0, 0.5f, 0, 1.5f},
      {"Ammonia from the MiCS-4514 - cleaning products and pet/kitchen sources.",
       "Good below 0.5 ppm   |   Watch 0.5-1.0   |   High above 1.0", 0, 0.5f, 0, 1.0f},
      {"Fine particles under 1 micron from the SEN55 - smaller than PM2.5, smoke and haze.",
       "Good below 10 ug/m3   |   Fair 10-25   |   Poor above 25", 0, 10, 0, 25},
      {"PM2.5 from the SEN55 - the main health-relevant particle size (smoke, cooking, haze).",
       "Good below 12 ug/m3   |   Fair 12-35   |   Poor above 35", 0, 12, 0, 35},
      {"Particles under 4 microns from the SEN55 - between PM2.5 and PM10.",
       "Good below 20 ug/m3   |   Fair 20-50   |   Poor above 50", 0, 20, 0, 50},
      {"Inhalable particles under 10 microns from the SEN55 - dust, pollen, smoke.",
       "Good below 54 ug/m3   |   Fair 54-154   |   Poor above 154", 0, 54, 0, 154},
      {"Air temperature from the SEN55 (board-compensated); comfort is roughly 18-24 C.",
       "Comfort 18-24 C   |   Fair 15-28 C   |   Outside: too cold or too warm", 18, 24, 15, 28},
      {"Volatile organic compounds index from the SEN55 - 100 is the typical clean baseline.",
       "Good below 100 idx   |   Fair 100-250   |   High above 250", 0, 100, 0, 250},
      {"Relative humidity from the SEN55; 30-50 % feels comfortable, damp above 60 %.",
       "Comfort 30-50 %   |   Fair 20-60 %   |   Outside: too dry or humid", 30, 50, 20, 60},
      {"Barometric pressure from the BME280; weather systems move it by ~20 hPa.",
       "Normal 990-1030 hPa   |   Fair 970-1045 hPa   |   Outside: unusual", 990, 1030, 970, 1045},
      {"NOx index from the SEN55 - traffic and combustion gases; 1 is near the clean baseline.",
       "Good below 150 idx   |   Watch 150-250   |   High above 250", 0, 150, 0, 250},
  };
  return (m >= 0 && m < TrendHistory::COUNT) ? t[m] : t[0];
}

static void trendAgo(uint32_t now, uint32_t t, char* out, size_t n) {
  if (t == 0 || t > now) {
    strlcpy(out, "-", n);
    return;
  }
  uint32_t d = now - t;
  if (d < 3600) snprintf(out, n, "%lum ago", (unsigned long)(d / 60));
  else snprintf(out, n, "%.1fh ago", (double)d / 3600.0);
}

static void stockFmtPrice(char* buf, size_t n, float p) {
  if (p >= 10000.0f) snprintf(buf, n, "%.0f", p);
  else snprintf(buf, n, "%.2f", p);
}

static void stockFmtVol(char* buf, size_t n, uint32_t v) {
  if (v >= 1000000000u) snprintf(buf, n, "%.2fB", v / 1e9);
  else if (v >= 1000000u) snprintf(buf, n, "%.2fM", v / 1e6);
  else if (v >= 1000u) snprintf(buf, n, "%.1fK", v / 1e3);
  else snprintf(buf, n, "%u", (unsigned)v);
}

void HaloUi::buildStockOverlay() {
  stockOverlay_ = lv_obj_create(lv_layer_top());
  lv_obj_set_size(stockOverlay_, HALO_LCD_W, HALO_LCD_H);
  lv_obj_align(stockOverlay_, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(stockOverlay_, hex(0x000000), 0);
  lv_obj_set_style_bg_opa(stockOverlay_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(stockOverlay_, 0, 0);
  lv_obj_set_style_pad_left(stockOverlay_, 10, 0);
  lv_obj_set_style_pad_right(stockOverlay_, 10, 0);
  lv_obj_set_style_pad_top(stockOverlay_, 8, 0);
  lv_obj_set_style_pad_bottom(stockOverlay_, 12, 0);
  lv_obj_set_style_pad_row(stockOverlay_, 6, 0);
  lv_obj_set_flex_flow(stockOverlay_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scrollbar_mode(stockOverlay_, LV_SCROLLBAR_MODE_OFF);
  lv_obj_clear_flag(stockOverlay_, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(stockOverlay_, LV_OBJ_FLAG_HIDDEN);

  stockTitle_ = text(stockOverlay_, "---", &lv_font_montserrat_18, kText);
  lv_obj_set_width(stockTitle_, lv_pct(100));
  stockSub_ = text(stockOverlay_, "", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(stockSub_, lv_pct(100));
  lv_label_set_long_mode(stockSub_, LV_LABEL_LONG_DOT);

  lv_obj_t* priceRow = lv_obj_create(stockOverlay_);
  lv_obj_set_width(priceRow, lv_pct(100));
  lv_obj_set_height(priceRow, 40);
  lv_obj_set_style_bg_opa(priceRow, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(priceRow, 0, 0);
  lv_obj_set_style_pad_all(priceRow, 0, 0);
  lv_obj_set_flex_flow(priceRow, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(priceRow, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_clear_flag(priceRow, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  stockPrice_ = text(priceRow, "--", &lv_font_montserrat_28, kText);
  stockChg_ = text(priceRow, "--", &lv_font_montserrat_14, kMuted);

  stockChart_ = lv_chart_create(stockOverlay_);
  lv_obj_set_width(stockChart_, lv_pct(100));
  lv_obj_set_height(stockChart_, 140);
  lv_obj_set_style_bg_color(stockChart_, hex(kCard), 0);
  lv_obj_set_style_bg_opa(stockChart_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(stockChart_, 0, 0);
  lv_obj_set_style_radius(stockChart_, 12, 0);
  lv_obj_set_style_pad_all(stockChart_, 8, 0);
  lv_obj_clear_flag(stockChart_, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_chart_set_type(stockChart_, LV_CHART_TYPE_LINE);
  lv_chart_set_point_count(stockChart_, 16);
  lv_chart_set_div_line_count(stockChart_, 4, 0);
  lv_obj_set_style_line_width(stockChart_, 3, LV_PART_ITEMS);
  lv_obj_set_style_size(stockChart_, 0, LV_PART_INDICATOR);
  lv_obj_set_style_line_color(stockChart_, hex(0x1E2531), LV_PART_MAIN);
  stockChartSer_ = lv_chart_add_series(stockChart_, lv_color_hex(0x5AA9FF), LV_CHART_AXIS_PRIMARY_Y);

  lv_obj_t* stats = lv_obj_create(stockOverlay_);
  lv_obj_set_width(stats, lv_pct(100));
  lv_obj_set_height(stats, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_color(stats, hex(kCard), 0);
  lv_obj_set_style_bg_opa(stats, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(stats, 0, 0);
  lv_obj_set_style_radius(stats, 12, 0);
  lv_obj_set_style_pad_all(stats, 6, 0);
  lv_obj_set_style_pad_row(stats, 4, 0);
  lv_obj_set_style_shadow_width(stats, 0, 0);
  lv_obj_set_flex_flow(stats, LV_FLEX_FLOW_COLUMN);
  lv_obj_clear_flag(stats, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  for (int r = 0; r < 6; r++) {
    lv_obj_t* row = lv_obj_create(stats);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_height(row, 34);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    for (int c2 = 0; c2 < 2; c2++) {
      lv_obj_t* cell = lv_obj_create(row);
      lv_obj_set_height(cell, 34);
      lv_obj_set_width(cell, 0);
      lv_obj_set_flex_grow(cell, 1);
      lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
      lv_obj_set_style_border_width(cell, 0, 0);
      lv_obj_set_style_pad_all(cell, 0, 0);
      lv_obj_set_style_pad_row(cell, 0, 0);
      lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
      lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
      lv_obj_clear_flag(cell, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
      int idx = r * 2 + c2;
      lv_obj_t* lab = text(cell, "", &lv_font_montserrat_12, kMuted);
      stockStatLbl_[idx] = lab;
      stockStatVal_[idx] = text(cell, "--", &lv_font_montserrat_14, kText);
    }
  }

  lv_obj_t* barWrap = lv_obj_create(stockOverlay_);
  lv_obj_set_width(barWrap, lv_pct(100));
  lv_obj_set_height(barWrap, 16);
  lv_obj_set_style_bg_opa(barWrap, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(barWrap, 0, 0);
  lv_obj_set_style_pad_all(barWrap, 0, 0);
  lv_obj_clear_flag(barWrap, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* track = lv_obj_create(barWrap);
  lv_obj_set_size(track, 150, 12);
  lv_obj_align(track, LV_ALIGN_CENTER, 0, 0);
  lv_obj_set_style_bg_color(track, hex(0x262D3A), 0);
  lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(track, 6, 0);
  lv_obj_set_style_border_width(track, 0, 0);
  lv_obj_set_style_pad_all(track, 0, 0);
  lv_obj_clear_flag(track, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  stockBarFill_ = lv_obj_create(track);
  lv_obj_set_height(stockBarFill_, 12);
  lv_obj_set_style_radius(stockBarFill_, 6, 0);
  lv_obj_set_style_border_width(stockBarFill_, 0, 0);
  lv_obj_set_style_pad_all(stockBarFill_, 0, 0);
  lv_obj_set_style_bg_color(stockBarFill_, hex(0x5AA9FF), 0);
  lv_obj_set_style_bg_opa(stockBarFill_, LV_OPA_COVER, 0);
  lv_obj_clear_flag(stockBarFill_, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  stockMarker_ = lv_obj_create(track);
  lv_obj_set_size(stockMarker_, 4, 16);
  lv_obj_set_style_radius(stockMarker_, 2, 0);
  lv_obj_set_style_border_width(stockMarker_, 0, 0);
  lv_obj_set_style_pad_all(stockMarker_, 0, 0);
  lv_obj_set_style_bg_color(stockMarker_, hex(0xFFFFFF), 0);
  lv_obj_set_style_bg_opa(stockMarker_, LV_OPA_COVER, 0);
  lv_obj_clear_flag(stockMarker_, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_y(stockMarker_, -2);

  stockRangeTxt_ = text(stockOverlay_, "", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(stockRangeTxt_, lv_pct(100));
  lv_obj_set_style_text_align(stockRangeTxt_, LV_TEXT_ALIGN_CENTER, 0);

  stockFoot_ = text(stockOverlay_, "", &lv_font_montserrat_12, 0x5B667A);
  lv_obj_set_width(stockFoot_, lv_pct(100));
  lv_obj_set_style_text_align(stockFoot_, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t* hint = text(stockOverlay_, "Tap or swipe to close", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(hint, lv_pct(100));
  lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);

  lv_obj_add_event_cb(stockOverlay_, [](lv_event_t* e) {
    int dir = lv_indev_get_gesture_dir(lv_event_get_indev(e));
    if (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) ui().hideStockDetail();
  }, LV_EVENT_GESTURE, nullptr);
  lv_obj_add_event_cb(stockOverlay_, [](lv_event_t*) { ui().hideStockDetail(); }, LV_EVENT_CLICKED, nullptr);
}

void HaloUi::openStockDetail(int slot) {
  if (stockOverlay_ == nullptr || stockChart_ == nullptr) return;
  const StockSnapshot& s = stockSnapshot();
  if (!s.valid) return;
  char buf[64];
  float price = 0, chg = 0, open = 0, high = 0, low = 0, pc = 0, yh = 0, yl = 0;
  float pe = 0, eps = 0, dy = 0, beta = 0;
  uint32_t vol = 0, avgVol = 0;
  const char* mc = "";
  const int8_t* spark = nullptr;
  uint8_t pts = 0;
  if (slot == 0) {
    lv_label_set_text(stockTitle_, s.idxName[0] ? s.idxName : "INDEX");
    lv_label_set_text(stockSub_, "Market index  -  S&P/ASX 200");
    price = s.idxPrice; chg = s.idxChg; open = s.idxOpen; high = s.idxHigh; low = s.idxLow;
    pc = s.idxPrevClose; yh = s.idxYrHigh; yl = s.idxYrLow; vol = s.idxVolume;
    spark = s.idxSpark; pts = s.idxPts;
  } else {
    int i = slot - 1;
    if (i < 0 || i >= (int)s.count) return;
    const StockQuote& q = s.items[i];
    lv_label_set_text(stockTitle_, q.sym);
    lv_label_set_text(stockSub_, q.name);
    price = q.price; chg = q.chg; open = q.open; high = q.high; low = q.low; pc = q.prevClose;
    yh = q.yrHigh; yl = q.yrLow; vol = q.volume; avgVol = q.avgVol; pe = q.pe; eps = q.eps;
    dy = q.divYield; beta = q.beta; mc = q.mktCap;
    spark = q.spark; pts = q.pts;
  }
  stockFmtPrice(buf, sizeof(buf), price);
  lv_label_set_text(stockPrice_, buf);
  snprintf(buf, sizeof(buf), "%+.2f%% today", chg);
  lv_label_set_text(stockChg_, buf);
  uint32_t col = chg >= 0 ? 0x4CD97B : 0xFF5C5C;
  lv_obj_set_style_text_color(stockChg_, hex(col), 0);
  lv_chart_set_series_color(stockChart_, stockChartSer_, hex(col));
  int16_t mn = 127, mx = -127;
  for (int i = 0; i < 16; i++) {
    int v = 0;
    if (pts > 0) {
      v = spark[(i * pts) / 16];
      if (v < mn) mn = v;
      if (v > mx) mx = v;
    }
    lv_chart_set_value_by_id(stockChart_, stockChartSer_, (uint16_t)i,
                             pts > 0 ? (lv_coord_t)v : (lv_coord_t)LV_CHART_POINT_NONE);
  }
  if (pts == 0) { mn = -5; mx = 5; }
  if (mx - mn < 4) { mn -= 2; mx += 2; }
  lv_chart_set_range(stockChart_, LV_CHART_AXIS_PRIMARY_Y, (lv_coord_t)(mn - 4), (lv_coord_t)(mx + 4));
  lv_chart_refresh(stockChart_);

  const char* names[12] = {"OPEN", "PREV", "DAY HIGH", "DAY LOW", "VOLUME", "AVG VOL",
                           "P/E", "EPS", "DIV YIELD", "MKT CAP", "BETA", "52W POS"};
  char vb[12][18];
  stockFmtPrice(vb[0], sizeof(vb[0]), open);
  stockFmtPrice(vb[1], sizeof(vb[1]), pc);
  stockFmtPrice(vb[2], sizeof(vb[2]), high);
  stockFmtPrice(vb[3], sizeof(vb[3]), low);
  if (vol > 0) stockFmtVol(vb[4], sizeof(vb[4]), vol); else strlcpy(vb[4], "n/a", sizeof(vb[4]));
  if (avgVol > 0) stockFmtVol(vb[5], sizeof(vb[5]), avgVol); else strlcpy(vb[5], "n/a", sizeof(vb[5]));
  if (pe > 0) snprintf(vb[6], sizeof(vb[6]), "%.2f", pe); else strlcpy(vb[6], "n/a", sizeof(vb[6]));
  if (eps != 0) snprintf(vb[7], sizeof(vb[7]), "%.2f", eps); else strlcpy(vb[7], "n/a", sizeof(vb[7]));
  if (dy > 0) snprintf(vb[8], sizeof(vb[8]), "%.2f%%", dy); else strlcpy(vb[8], "n/a", sizeof(vb[8]));
  strlcpy(vb[9], mc[0] ? mc : "n/a", sizeof(vb[9]));
  if (beta != 0) snprintf(vb[10], sizeof(vb[10]), "%.2f", beta); else strlcpy(vb[10], "n/a", sizeof(vb[10]));
  if (yh > yl && yl > 0 && price > 0) {
    float frac = (price - yl) / (yh - yl);
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    snprintf(vb[11], sizeof(vb[11]), "%d%% of range", (int)(frac * 100.0f + 0.5f));
  } else {
    strlcpy(vb[11], "n/a", sizeof(vb[11]));
  }
  for (int i = 0; i < 12; i++) {
    lv_label_set_text(stockStatLbl_[i], names[i]);
    lv_label_set_text(stockStatVal_[i], vb[i]);
  }

  float pos = (yh > yl && price > 0) ? (price - yl) / (yh - yl) : 0.0f;
  if (pos < 0) pos = 0;
  if (pos > 1) pos = 1;
  lv_obj_set_width(stockBarFill_, (lv_coord_t)(pos * 150 + 0.5f));
  lv_obj_set_pos(stockBarFill_, 0, 0);
  lv_obj_set_pos(stockMarker_, (lv_coord_t)(pos * (150 - 4) + 0.5f), -2);
  if (yh > yl && yl > 0) {
    char lo[16], hi[16];
    stockFmtPrice(lo, sizeof(lo), yl);
    stockFmtPrice(hi, sizeof(hi), yh);
    snprintf(buf, sizeof(buf), "52-WEEK LOW %s   HIGH %s", lo, hi);
    lv_label_set_text(stockRangeTxt_, buf);
  } else {
    lv_label_set_text(stockRangeTxt_, "52-week range not available");
  }
  struct tm ltm;
  time_t t = (time_t)s.updated;
  if (localtime_r(&t, &ltm)) snprintf(buf, sizeof(buf), "Updated %02d:%02d  -  CNBC (feed every 10 min)", ltm.tm_hour, ltm.tm_min);
  else strlcpy(buf, "CNBC (feed every 10 min)", sizeof(buf));
  lv_label_set_text(stockFoot_, buf);
  evlog("STOCK detail slot=%d", slot);
  lv_obj_clear_flag(stockOverlay_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(stockOverlay_);
}

void HaloUi::hideStockDetail() {
  if (stockOverlay_ != nullptr && !lv_obj_has_flag(stockOverlay_, LV_OBJ_FLAG_HIDDEN)) {
    evlog("STOCK detail closed");
    lv_obj_add_flag(stockOverlay_, LV_OBJ_FLAG_HIDDEN);
  }
}

namespace {
const char* signalWord(int rssi, uint32_t& col) {
  if (rssi >= -55) { col = 0x3DDC97; return "Excellent"; }
  if (rssi >= -67) { col = 0x9BDC6B; return "Good"; }
  if (rssi >= -78) { col = 0xF0A04B; return "Fair"; }
  col = 0xF07167;
  return "Weak";
}

const char* wifiSecLong(uint8_t enc) {
  switch (enc) {
    case 0: return "Open (no encryption)";
    case 1: return "WEP (legacy)";
    case 2: return "WPA-PSK";
    case 3: return "WPA2-PSK";
    case 4: return "WPA/WPA2-PSK";
    case 5: return "WPA2-Enterprise";
    case 6: return "WPA3-SAE";
    case 7: return "WPA2/WPA3-SAE";
    default: return "Encrypted (other)";
  }
}
}  // namespace

void HaloUi::buildInfoOverlay() {
  infoOverlay_ = lv_obj_create(lv_layer_top());
  lv_obj_set_size(infoOverlay_, HALO_LCD_W, HALO_LCD_H);
  lv_obj_align(infoOverlay_, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(infoOverlay_, hex(0x000000), 0);
  lv_obj_set_style_bg_opa(infoOverlay_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(infoOverlay_, 0, 0);
  lv_obj_set_style_pad_left(infoOverlay_, 10, 0);
  lv_obj_set_style_pad_right(infoOverlay_, 10, 0);
  lv_obj_set_style_pad_top(infoOverlay_, 10, 0);
  lv_obj_set_style_pad_bottom(infoOverlay_, 12, 0);
  lv_obj_set_style_pad_row(infoOverlay_, 8, 0);
  lv_obj_set_flex_flow(infoOverlay_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scrollbar_mode(infoOverlay_, LV_SCROLLBAR_MODE_OFF);
  lv_obj_clear_flag(infoOverlay_, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(infoOverlay_, LV_OBJ_FLAG_HIDDEN);

  infoTitle_ = text(infoOverlay_, "", &lv_font_montserrat_18, kText);
  lv_obj_set_width(infoTitle_, lv_pct(100));
  lv_label_set_long_mode(infoTitle_, LV_LABEL_LONG_WRAP);
  infoSub_ = text(infoOverlay_, "", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(infoSub_, lv_pct(100));
  lv_label_set_long_mode(infoSub_, LV_LABEL_LONG_WRAP);

  lv_obj_t* sig = lv_obj_create(infoOverlay_);
  lv_obj_set_width(sig, lv_pct(100));
  lv_obj_set_height(sig, 38);
  lv_obj_set_style_bg_opa(sig, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(sig, 0, 0);
  lv_obj_set_style_pad_all(sig, 0, 0);
  lv_obj_set_flex_flow(sig, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(sig, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(sig, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* leftSig = lv_obj_create(sig);
  lv_obj_set_size(leftSig, LV_SIZE_CONTENT, 38);
  lv_obj_set_style_bg_opa(leftSig, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(leftSig, 0, 0);
  lv_obj_set_style_pad_all(leftSig, 0, 0);
  lv_obj_set_flex_flow(leftSig, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(leftSig, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(leftSig, 4, 0);
  lv_obj_clear_flag(leftSig, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  infoRssi_ = text(leftSig, "--", &lv_font_montserrat_28, kText);
  infoUnit_ = text(leftSig, "dBm", &lv_font_montserrat_12, kMuted);
  lv_obj_set_style_translate_y(infoUnit_, -6, 0);
  infoQual_ = text(sig, "", &lv_font_montserrat_14, kMuted);

  lv_obj_t* card = lv_obj_create(infoOverlay_);
  lv_obj_set_width(card, lv_pct(100));
  lv_obj_set_height(card, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_color(card, hex(kCard), 0);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(card, 0, 0);
  lv_obj_set_style_radius(card, 12, 0);
  lv_obj_set_style_pad_all(card, 10, 0);
  lv_obj_set_style_pad_row(card, 6, 0);
  lv_obj_set_style_shadow_width(card, 0, 0);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_clear_flag(card, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  infoBody_ = text(card, "", &lv_font_montserrat_12, kText);
  lv_obj_set_width(infoBody_, lv_pct(100));
  lv_label_set_long_mode(infoBody_, LV_LABEL_LONG_WRAP);
  infoRaw_ = text(card, "", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(infoRaw_, lv_pct(100));
  lv_label_set_long_mode(infoRaw_, LV_LABEL_LONG_WRAP);

  infoChartLbl_ = text(infoOverlay_, "", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(infoChartLbl_, lv_pct(100));
  infoChart_ = lv_chart_create(infoOverlay_);
  lv_obj_set_width(infoChart_, lv_pct(100));
  lv_obj_set_height(infoChart_, 110);
  lv_obj_set_style_bg_color(infoChart_, hex(kCard), 0);
  lv_obj_set_style_bg_opa(infoChart_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(infoChart_, 0, 0);
  lv_obj_set_style_radius(infoChart_, 12, 0);
  lv_obj_set_style_pad_all(infoChart_, 6, 0);
  lv_obj_clear_flag(infoChart_, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_chart_set_type(infoChart_, LV_CHART_TYPE_LINE);
  lv_chart_set_point_count(infoChart_, 24);
  lv_chart_set_div_line_count(infoChart_, 3, 0);
  lv_obj_set_style_line_width(infoChart_, 3, LV_PART_ITEMS);
  lv_obj_set_style_size(infoChart_, 0, LV_PART_INDICATOR);
  lv_obj_set_style_line_color(infoChart_, hex(0x1E2531), LV_PART_MAIN);
  infoChartSer_ = lv_chart_add_series(infoChart_, lv_color_hex(kBleBlue), LV_CHART_AXIS_PRIMARY_Y);
  lv_obj_add_flag(infoChart_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(infoChartLbl_, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t* hint = text(infoOverlay_, "Tap or swipe to close", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(hint, lv_pct(100));
  lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);

  lv_obj_add_event_cb(infoOverlay_, [](lv_event_t* e) {
    int dir = lv_indev_get_gesture_dir(lv_event_get_indev(e));
    if (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) ui().hideInfo();
  }, LV_EVENT_GESTURE, nullptr);
  lv_obj_add_event_cb(infoOverlay_, [](lv_event_t*) { ui().hideInfo(); }, LV_EVENT_CLICKED, nullptr);
}

void HaloUi::hideInfo() {
  if (infoOverlay_ != nullptr && !lv_obj_has_flag(infoOverlay_, LV_OBJ_FLAG_HIDDEN)) {
    evlog("INFO closed");
    lv_obj_add_flag(infoOverlay_, LV_OBJ_FLAG_HIDDEN);
  }
}

void HaloUi::onBleRowTap(lv_event_t* e) {
  if (touchDragged()) return;
  ui().openBleDetail((int)(intptr_t)lv_event_get_user_data(e));
}

void HaloUi::onWifiRowTap(lv_event_t* e) {
  if (touchDragged()) return;
  ui().openWifiDetail((int)(intptr_t)lv_event_get_user_data(e));
}

void HaloUi::publishWifiScan() {
  // Publish a compact retained scan summary to HA: count + strongest networks
  // that fit the MQTT publish budget (JSON attributes on the HA sensor).
  char body[1900];
  int n = 0;
  int kept = 0;
  int b = snprintf(body, sizeof(body), "{\"n\":%d,\"u\":%lu,\"devs\":[", wifiNetCount_, (unsigned long)time(nullptr));
  for (int i = 0; i < wifiNetCount_; i++) {
    const WifiNet& w = wifiNets_[i];
    char ssidEsc[40];
    const char* src = w.hidden ? "" : w.ssid;
    int se = 0;
    for (size_t k = 0; src[k] && se < (int)sizeof(ssidEsc) - 3; k++) {
      if (src[k] == '"' || src[k] == '\\') ssidEsc[se++] = '\\';
      ssidEsc[se++] = src[k];
    }
    ssidEsc[se] = 0;
    int add = snprintf(body + b, sizeof(body) - b, "%s{\"s\":\"%s\",\"b\":\"%s\",\"r\":%d,\"c\":%u,\"e\":%u}",
                       kept ? "," : "", ssidEsc, w.bssid, (int)w.rssi, (unsigned)w.ch, (unsigned)w.enc);
    if (add < 0 || b + add > 1650) {
      b -= 0;
      break;
    }
    b += add;
    kept++;
  }
  b += snprintf(body + b, sizeof(body) - b, "],\"more\":%s}", kept < wifiNetCount_ ? "true" : "false");
  if (b > 0 && b < (int)sizeof(body)) {
    char topic[64];
    snprintf(topic, sizeof(topic), "%s/wifi_scan", network().root());
    network().publishBle(topic, body);
    n = kept;
  }
  evlog("WIFI publish %d/%d", n, wifiNetCount_);
}

void HaloUi::openBleDetail(int row) {
  if (infoOverlay_ == nullptr || row < 0 || row >= kBleRows) return;
  char mac[18];
  strlcpy(mac, bleRowMac_[row], sizeof(mac));
  if (mac[0] == 0) return;
  BleHub::SeenDevice dev;
  BleHub::SeenHistory hist;
  uint8_t raw[32];
  uint8_t rawLen = 0;
  if (!ble().seenDeviceInfo(mac, &dev, raw, &rawLen, &hist)) return;
  lv_label_set_text(infoTitle_, dev.name[0] ? dev.name : "(unnamed BLE device)");
  char buf[64];
  snprintf(buf, sizeof(buf), "BLE  -  %s", dev.mac);
  lv_label_set_text(infoSub_, buf);
  snprintf(buf, sizeof(buf), "%d", dev.rssi);
  lv_label_set_text(infoRssi_, buf);
  uint32_t col = kMuted;
  const char* word = signalWord(dev.rssi, col);
  lv_label_set_text(infoQual_, word);
  lv_obj_set_style_text_color(infoQual_, hex(col), 0);

  char body[640];
  int bn = 0;
  uint32_t nowMs = millis();
  uint32_t ageS = (nowMs - dev.seenMs) / 1000UL;
  uint32_t seenForS = (nowMs - hist.firstSeenMs) / 1000UL;
  char dur[24];
  if (seenForS < 60) snprintf(dur, sizeof(dur), "%lu s", (unsigned long)seenForS);
  else if (seenForS < 3600) snprintf(dur, sizeof(dur), "%lu min", (unsigned long)(seenForS / 60));
  else snprintf(dur, sizeof(dur), "%lu h %lu m", (unsigned long)(seenForS / 3600), (unsigned long)((seenForS % 3600) / 60));
  bool staticRandom = ((strtoul(dev.mac, nullptr, 16) >> 22) & 0x3) == 0x3;
  bn += snprintf(body + bn, sizeof(body) - bn,
                 "Detected for  %s\nLast seen  %lu s ago\nAddress  %s (%s)\nADV payload  %u bytes",
                 dur, (unsigned long)ageS, dev.mac, staticRandom ? "random static" : "public / rotating", (unsigned)rawLen);
  // Parse AD structures into readable lines.
  size_t i = 0;
  while (i + 1 < rawLen && bn < (int)sizeof(body) - 48) {
    uint8_t alen = raw[i];
    if (alen == 0 || i + 1 + alen > rawLen) break;
    uint8_t type = raw[i + 1];
    const uint8_t* d = raw + i + 2;
    uint8_t dlen = alen - 1;
    if (type == 0x01 && dlen >= 1) {
      bn += snprintf(body + bn, sizeof(body) - bn, "\nFlags  0x%02X", d[0]);
    } else if ((type == 0x02 || type == 0x03) && dlen >= 2) {
      bn += snprintf(body + bn, sizeof(body) - bn, "\nUUIDs ");
      for (uint8_t k = 0; k + 1 < dlen && bn < (int)sizeof(body) - 12; k += 2)
        bn += snprintf(body + bn, sizeof(body) - bn, " 0x%04X", (unsigned)(d[k] | (d[k + 1] << 8)));
    } else if (type == 0x08 || type == 0x09) {
      char nm[33];
      uint8_t n2 = dlen > 32 ? 32 : dlen;
      memcpy(nm, d, n2);
      nm[n2] = 0;
      bn += snprintf(body + bn, sizeof(body) - bn, "\nName  %s", nm);
    } else if (type == 0x0A && dlen >= 1) {
      bn += snprintf(body + bn, sizeof(body) - bn, "\nTX power  %d dBm", (int)(int8_t)d[0]);
    } else if (type == 0xFF && dlen >= 2) {
      bn += snprintf(body + bn, sizeof(body) - bn, "\nManufacturer  0x%04X (%u bytes)",
                     (unsigned)(d[0] | (d[1] << 8)), (unsigned)(dlen - 2));
    } else if (type == 0x16 && dlen >= 2) {
      bn += snprintf(body + bn, sizeof(body) - bn, "\nService data  0x%04X (%u bytes)",
                     (unsigned)(d[0] | (d[1] << 8)), (unsigned)(dlen - 2));
    }
    i += 1 + alen;
  }
  lv_label_set_text(infoBody_, body);
  char hex[100];
  size_t hl = 0;
  static const char* kHex = "0123456789abcdef";
  for (uint8_t k = 0; k < rawLen && hl + 3 < sizeof(hex); k++) {
    if (k) hex[hl++] = ' ';
    hex[hl++] = kHex[raw[k] >> 4];
    hex[hl++] = kHex[raw[k] & 0x0F];
  }
  hex[hl] = 0;
  lv_label_set_text(infoRaw_, hex);
  // RSSI history graph (oldest -> newest) so the page answers "how long has it
  // been detected and how has the signal looked".
  if (infoChart_ != nullptr && infoChartSer_ != nullptr) {
    lv_chart_set_series_color(infoChart_, infoChartSer_, lv_color_hex(kBleBlue));
    if (hist.count >= 2) {
      lv_obj_clear_flag(infoChart_, LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(infoChartLbl_, LV_OBJ_FLAG_HIDDEN);
      int16_t mn = 127, mx = -128;
      for (int i = 0; i < 24; i++) {
        int idx = (hist.head - hist.count + i + 24) % 24;
        int8_t v = (i < hist.count) ? hist.rssi[idx] : 0;
        if (i < hist.count) {
          if (v < mn) mn = v;
          if (v > mx) mx = v;
        }
        lv_chart_set_value_by_id(infoChart_, infoChartSer_, (uint16_t)i,
                                 i < hist.count ? (lv_coord_t)v : (lv_coord_t)LV_CHART_POINT_NONE);
      }
      if (mx - mn < 8) { mn -= 4; mx += 4; }
      lv_chart_set_range(infoChart_, LV_CHART_AXIS_PRIMARY_Y, (lv_coord_t)(mn - 4), (lv_coord_t)(mx + 4));
      lv_chart_refresh(infoChart_);
      snprintf(buf, sizeof(buf), "RSSI history  -  %u samples, one every 15 s", (unsigned)hist.count);
      lv_label_set_text(infoChartLbl_, buf);
    } else {
      lv_obj_add_flag(infoChart_, LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_flag(infoChartLbl_, LV_OBJ_FLAG_HIDDEN);
    }
  }
  evlog("INFO ble %s", dev.mac);
  lv_obj_clear_flag(infoOverlay_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(infoOverlay_);
}

void HaloUi::openWifiDetail(int row) {
  if (infoOverlay_ == nullptr || row < 0 || row >= kWifiRows) return;
  int di = wifiRowIdx_[row];
  if (di < 0 || di >= wifiNetCount_) return;
  const WifiNet& w = wifiNets_[di];
  lv_label_set_text(infoTitle_, w.hidden || w.ssid[0] == 0 ? "(hidden Wi-Fi network)" : w.ssid);
  char buf[96];
  snprintf(buf, sizeof(buf), "Wi-Fi  -  %s", w.bssid);
  lv_label_set_text(infoSub_, buf);
  snprintf(buf, sizeof(buf), "%d", (int)w.rssi);
  lv_label_set_text(infoRssi_, buf);
  uint32_t col = kMuted;
  const char* word = signalWord((int)w.rssi, col);
  lv_label_set_text(infoQual_, word);
  lv_obj_set_style_text_color(infoQual_, hex(col), 0);
  char since[32] = "--";
  if (w.firstEpoch > 0) {
    uint32_t nowEp = (uint32_t)time(nullptr);
    uint32_t d = nowEp > w.firstEpoch ? nowEp - w.firstEpoch : 0;
    if (d < 60) snprintf(since, sizeof(since), "%lu s ago", (unsigned long)d);
    else if (d < 3600) snprintf(since, sizeof(since), "%lu min ago", (unsigned long)(d / 60));
    else snprintf(since, sizeof(since), "%lu h %lu m ago", (unsigned long)(d / 3600), (unsigned long)((d % 3600) / 60));
  }
  char body[360];
  snprintf(body, sizeof(body),
           "First detected  %s\nChannel  %u (%s)\nSecurity  %s\nSignal  %d dBm  -  %s\nRank  %d of %d (strongest first)\nBSSID  %s",
           since, (unsigned)w.ch, w.ch <= 14 ? "2.4 GHz" : "5 GHz", wifiSecLong(w.enc), (int)w.rssi, word,
           di + 1, wifiNetCount_, w.bssid);
  lv_label_set_text(infoBody_, body);
  lv_label_set_text(infoRaw_, "Wi-Fi scans run every 5 min in the background, and every 25 s on this page");
  if (infoChart_ != nullptr && infoChartSer_ != nullptr) {
    if (w.histCount >= 1) {
      lv_obj_clear_flag(infoChart_, LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(infoChartLbl_, LV_OBJ_FLAG_HIDDEN);
      lv_chart_set_series_color(infoChart_, infoChartSer_, lv_color_hex(kGood));
      int16_t mn = 127, mx = -128;
      for (int i = 0; i < 24; i++) {
        if (i < w.histCount) {
          int idx = (w.histHead - w.histCount + i + 24) % 24;
          int8_t v = w.rssiHist[idx];
          if (v < mn) mn = v;
          if (v > mx) mx = v;
          lv_chart_set_value_by_id(infoChart_, infoChartSer_, (uint16_t)i, (lv_coord_t)v);
        } else {
          lv_chart_set_value_by_id(infoChart_, infoChartSer_, (uint16_t)i, (lv_coord_t)LV_CHART_POINT_NONE);
        }
      }
      if (mx - mn < 8) { mn -= 4; mx += 4; }
      lv_chart_set_range(infoChart_, LV_CHART_AXIS_PRIMARY_Y, (lv_coord_t)(mn - 4), (lv_coord_t)(mx + 4));
      lv_chart_refresh(infoChart_);
      if (w.histCount >= 2) snprintf(buf, sizeof(buf), "RSSI history  -  %u scans", (unsigned)w.histCount);
      else strlcpy(buf, "RSSI history  -  1 scan so far (tracking)", sizeof(buf));
      lv_label_set_text(infoChartLbl_, buf);
    } else {
      lv_obj_add_flag(infoChart_, LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_flag(infoChartLbl_, LV_OBJ_FLAG_HIDDEN);
    }
  }
  evlog("INFO wifi %s", w.bssid);
  lv_obj_clear_flag(infoOverlay_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(infoOverlay_);
}

void HaloUi::buildTrendOverlay() {
  trendOverlay_ = lv_obj_create(lv_layer_top());
  lv_obj_set_size(trendOverlay_, HALO_LCD_W, HALO_LCD_H);
  lv_obj_align(trendOverlay_, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(trendOverlay_, hex(0x000000), 0);
  lv_obj_set_style_bg_opa(trendOverlay_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(trendOverlay_, 0, 0);
  lv_obj_set_style_pad_left(trendOverlay_, 10, 0);
  lv_obj_set_style_pad_right(trendOverlay_, 10, 0);
  lv_obj_set_style_pad_top(trendOverlay_, 8, 0);
  lv_obj_set_style_pad_bottom(trendOverlay_, 12, 0);
  lv_obj_set_style_pad_row(trendOverlay_, 6, 0);
  lv_obj_set_flex_flow(trendOverlay_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scrollbar_mode(trendOverlay_, LV_SCROLLBAR_MODE_OFF);
  lv_obj_clear_flag(trendOverlay_, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(trendOverlay_, LV_OBJ_FLAG_HIDDEN);

  trendTitle_ = text(trendOverlay_, "TREND", &lv_font_montserrat_12, 0x5AA9FF);
  lv_obj_set_width(trendTitle_, lv_pct(100));
  lv_obj_set_style_text_letter_space(trendTitle_, 1, 0);
  trendVal_ = text(trendOverlay_, "--", &lv_font_montserrat_28, kText);
  lv_obj_set_width(trendVal_, lv_pct(100));

  trendChart_ = lv_chart_create(trendOverlay_);
  lv_obj_set_width(trendChart_, lv_pct(100));
  lv_obj_set_height(trendChart_, 190);
  lv_obj_set_style_bg_color(trendChart_, hex(kCard), 0);
  lv_obj_set_style_bg_opa(trendChart_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(trendChart_, 0, 0);
  lv_obj_set_style_radius(trendChart_, 12, 0);
  lv_obj_set_style_pad_all(trendChart_, 8, 0);
  lv_obj_clear_flag(trendChart_, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_chart_set_type(trendChart_, LV_CHART_TYPE_LINE);
  lv_chart_set_point_count(trendChart_, TrendHistory::kPoints);
  lv_chart_set_range(trendChart_, LV_CHART_AXIS_PRIMARY_Y, 0, 1000);
  lv_chart_set_div_line_count(trendChart_, 4, 0);
  lv_obj_set_style_line_width(trendChart_, 3, LV_PART_ITEMS);
  lv_obj_set_style_size(trendChart_, 0, LV_PART_INDICATOR);
  lv_obj_set_style_line_color(trendChart_, hex(0x1E2531), LV_PART_MAIN);
  trendSer_ = lv_chart_add_series(trendChart_, lv_color_hex(kGood), LV_CHART_AXIS_PRIMARY_Y);

  trendStats_ = text(trendOverlay_, "", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(trendStats_, lv_pct(100));
  lv_label_set_long_mode(trendStats_, LV_LABEL_LONG_WRAP);

  // Info card: what this sensor watches, healthy bands, live verdict and a
  // range bar with a marker for the current reading.
  lv_obj_t* info = lv_obj_create(trendOverlay_);
  lv_obj_set_width(info, lv_pct(100));
  lv_obj_set_height(info, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_color(info, hex(kCard), 0);
  lv_obj_set_style_bg_opa(info, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(info, 0, 0);
  lv_obj_set_style_radius(info, 12, 0);
  lv_obj_set_style_pad_all(info, 8, 0);
  lv_obj_set_style_pad_row(info, 5, 0);
  lv_obj_set_style_shadow_width(info, 0, 0);
  lv_obj_set_flex_flow(info, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(info, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_clear_flag(info, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

  trendAbout_ = text(info, "", &lv_font_montserrat_14, kText);
  lv_obj_set_width(trendAbout_, lv_pct(100));
  lv_label_set_long_mode(trendAbout_, LV_LABEL_LONG_WRAP);

  trendVerdict_ = text(info, "", &lv_font_montserrat_14, kGood);
  lv_obj_set_width(trendVerdict_, lv_pct(100));

  lv_obj_t* track = lv_obj_create(info);
  lv_obj_set_width(track, 144);
  lv_obj_set_height(track, 14);
  lv_obj_align(track, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_set_style_bg_color(track, hex(0x262D3A), 0);
  lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(track, 7, 0);
  lv_obj_set_style_border_width(track, 0, 0);
  lv_obj_set_style_pad_all(track, 0, 0);
  lv_obj_clear_flag(track, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  auto zone = [&](uint32_t col) {
    lv_obj_t* z = lv_obj_create(track);
    lv_obj_set_height(z, 14);
    lv_obj_set_style_radius(z, 7, 0);
    lv_obj_set_style_border_width(z, 0, 0);
    lv_obj_set_style_pad_all(z, 0, 0);
    lv_obj_set_style_shadow_width(z, 0, 0);
    lv_obj_set_style_bg_color(z, hex(col), 0);
    lv_obj_set_style_bg_opa(z, LV_OPA_COVER, 0);
    lv_obj_clear_flag(z, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return z;
  };
  trendZoneL_ = zone(0xF0A04B);
  trendZoneG_ = zone(kGood);
  trendZoneR_ = zone(0xF0A04B);
  trendMarker_ = lv_obj_create(track);
  lv_obj_set_size(trendMarker_, 4, 18);
  lv_obj_set_style_radius(trendMarker_, 2, 0);
  lv_obj_set_style_border_width(trendMarker_, 0, 0);
  lv_obj_set_style_pad_all(trendMarker_, 0, 0);
  lv_obj_set_style_bg_color(trendMarker_, hex(0xFFFFFF), 0);
  lv_obj_set_style_bg_opa(trendMarker_, LV_OPA_COVER, 0);
  lv_obj_clear_flag(trendMarker_, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_y(trendMarker_, -2);

  trendRange_ = text(info, "", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(trendRange_, lv_pct(100));
  lv_label_set_long_mode(trendRange_, LV_LABEL_LONG_WRAP);

  trendSnap_ = text(info, "", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(trendSnap_, lv_pct(100));
  lv_label_set_long_mode(trendSnap_, LV_LABEL_LONG_WRAP);

  lv_obj_t* hint = text(trendOverlay_, "Tap or swipe to close", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(hint, lv_pct(100));
  lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);

  lv_obj_add_event_cb(trendOverlay_, [](lv_event_t* e) {
    int dir = lv_indev_get_gesture_dir(lv_event_get_indev(e));
    if (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) ui().hideTrend();
  }, LV_EVENT_GESTURE, nullptr);
  lv_obj_add_event_cb(trendOverlay_, [](lv_event_t*) { ui().hideTrend(); }, LV_EVENT_CLICKED, nullptr);
}

void HaloUi::openTrend(int metric) {
  if (trendOverlay_ == nullptr || trendChart_ == nullptr) return;
  int16_t ys[TrendHistory::kPoints];
  uint8_t ok[TrendHistory::kPoints];
  uint32_t now = (uint32_t)time(nullptr);
  float vmin = 0, vmax = 0, vnow = 0, vfirst = 0;
  uint32_t tmin = 0, tmax = 0;
  int n = trend().series(metric, now, ys, ok, vmin, vmax, vnow, &tmin, &tmax, &vfirst);
  for (int i = 0; i < TrendHistory::kPoints; i++) {
    lv_chart_set_value_by_id(trendChart_, trendSer_, (uint16_t)i,
                             ok[i] ? (lv_coord_t)ys[i] : (lv_coord_t)LV_CHART_POINT_NONE);
  }
  lv_chart_refresh(trendChart_);
  char buf[160];
  snprintf(buf, sizeof(buf), "%s  -  LAST 12 H", TrendHistory::name(metric));
  lv_label_set_text(trendTitle_, buf);
  int dec = TrendHistory::decimals(metric);
  const TrendRefInfo& ref = trendRefInfo(metric);
  lv_label_set_text(trendAbout_, ref.about);
  lv_label_set_text(trendRange_, ref.range);
  if (n > 0) {
    snprintf(buf, sizeof(buf), "%.*f %s", dec, vnow, TrendHistory::unit(metric));
    lv_label_set_text(trendVal_, buf);
    snprintf(buf, sizeof(buf), "Low %.*f   High %.*f   Samples %d (5 min, saved in flash)", dec, vmin, dec, vmax, n);
    lv_label_set_text(trendStats_, buf);
    bool good = vnow >= ref.goodLo && vnow <= ref.goodHi;
    bool fair = vnow >= ref.fairLo && vnow <= ref.fairHi;
    const char* word = good ? "GOOD" : (fair ? "FAIR" : "OUTSIDE RANGE");
    uint32_t col = good ? kGood : (fair ? 0xF0A04B : kBad);
    const char* phrase = good ? "inside the healthy band" : (fair ? "slightly outside the ideal band" : "outside the recommended band");
    snprintf(buf, sizeof(buf), "NOW: %s  -  %s", word, phrase);
    lv_label_set_text(trendVerdict_, buf);
    lv_obj_set_style_text_color(trendVerdict_, hex(col), 0);
    char a1[24], a2[24];
    trendAgo(now, tmin, a1, sizeof(a1));
    trendAgo(now, tmax, a2, sizeof(a2));
    float pct = (n > 1 && fabsf(vfirst) > 1e-4f) ? (vnow - vfirst) / fabsf(vfirst) * 100.0f : 0.0f;
    snprintf(buf, sizeof(buf), "Low at %s   High at %s   Change %+.0f%% over the window", a1, a2, pct);
    lv_label_set_text(trendSnap_, buf);
  } else {
    snprintf(buf, sizeof(buf), "-- %s", TrendHistory::unit(metric));
    lv_label_set_text(trendVal_, buf);
    lv_label_set_text(trendStats_, "No samples yet - a point is stored every 5 minutes.");
    lv_label_set_text(trendVerdict_, "NOW: collecting history");
    lv_obj_set_style_text_color(trendVerdict_, hex(kMuted), 0);
    lv_label_set_text(trendSnap_, "");
  }
  // Range bar: fair-low zone | good zone | fair-high zone, white marker = now.
  float span = ref.fairHi - ref.fairLo;
  if (span < 1e-6f) span = 1.0f;
  const int W = 144;
  int leftW = (int)((ref.goodLo - ref.fairLo) / span * W + 0.5f);
  int goodW = (int)((ref.goodHi - ref.goodLo) / span * W + 0.5f);
  if (leftW < 0) leftW = 0;
  if (goodW < 8) goodW = 8;
  int rightW = W - leftW - goodW;
  if (rightW < 0) rightW = 0;
  lv_obj_set_pos(trendZoneL_, 0, 0);
  lv_obj_set_width(trendZoneL_, leftW);
  lv_obj_set_pos(trendZoneG_, leftW, 0);
  lv_obj_set_width(trendZoneG_, goodW);
  lv_obj_set_pos(trendZoneR_, leftW + goodW, 0);
  lv_obj_set_width(trendZoneR_, rightW);
  float mpos = n > 0 ? (vnow - ref.fairLo) / span : 0.0f;
  if (mpos < 0) mpos = 0;
  if (mpos > 1) mpos = 1;
  lv_obj_set_pos(trendMarker_, (int)(mpos * (W - 4) + 0.5f), -2);
  evlog("TREND open metric=%d samples=%d", metric, n);
  lv_obj_clear_flag(trendOverlay_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(trendOverlay_);
}

void HaloUi::hideTrend() {
  if (trendOverlay_ != nullptr && !lv_obj_has_flag(trendOverlay_, LV_OBJ_FLAG_HIDDEN)) {
    evlog("TREND closed");
    lv_obj_add_flag(trendOverlay_, LV_OBJ_FLAG_HIDDEN);
  }
}

void HaloUi::buildNewsOverlay() {
  newsOverlay_ = lv_obj_create(lv_layer_top());
  lv_obj_set_size(newsOverlay_, HALO_LCD_W, HALO_LCD_H);
  lv_obj_align(newsOverlay_, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(newsOverlay_, hex(0x000000), 0);
  lv_obj_set_style_bg_opa(newsOverlay_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(newsOverlay_, 0, 0);
  lv_obj_set_style_pad_left(newsOverlay_, 10, 0);
  lv_obj_set_style_pad_right(newsOverlay_, 10, 0);
  lv_obj_set_style_pad_top(newsOverlay_, 10, 0);
  lv_obj_set_style_pad_bottom(newsOverlay_, 14, 0);
  lv_obj_set_style_pad_row(newsOverlay_, 8, 0);
  lv_obj_set_flex_flow(newsOverlay_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scrollbar_mode(newsOverlay_, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_scroll_dir(newsOverlay_, LV_DIR_VER);
  lv_obj_add_flag(newsOverlay_, LV_OBJ_FLAG_HIDDEN);

  newsMeta_ = text(newsOverlay_, "NEWS", &lv_font_montserrat_12, 0x5AA9FF);
  lv_obj_set_width(newsMeta_, lv_pct(100));
  lv_label_set_long_mode(newsMeta_, LV_LABEL_LONG_WRAP);
  newsTitle_ = text(newsOverlay_, "", &lv_font_montserrat_18, kText);
  lv_obj_set_width(newsTitle_, lv_pct(100));
  lv_label_set_long_mode(newsTitle_, LV_LABEL_LONG_WRAP);
  newsBody_ = text(newsOverlay_, "", &lv_font_montserrat_14, kText);
  lv_obj_set_width(newsBody_, lv_pct(100));
  lv_label_set_long_mode(newsBody_, LV_LABEL_LONG_WRAP);
  lv_obj_t* hint = text(newsOverlay_, "Tap or swipe to close", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(hint, lv_pct(100));
  lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);

  lv_obj_add_event_cb(newsOverlay_, [](lv_event_t* e) {
    int dir = lv_indev_get_gesture_dir(lv_event_get_indev(e));
    if (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) ui().hideNewsDetail();
  }, LV_EVENT_GESTURE, nullptr);
  lv_obj_add_event_cb(newsOverlay_, [](lv_event_t*) { ui().hideNewsDetail(); },
                      LV_EVENT_CLICKED, nullptr);
}

void HaloUi::openNewsDetail(int idx) {
  NewsData d;
  if (!newsSvc().snapshot(d) || idx < 0 || idx >= d.nItems) return;
  const NewsItem& it = d.items[idx];
  evlog("NEWS opened idx=%d", idx);
  char meta[80];
  snprintf(meta, sizeof(meta), "%s%s%s", it.source, it.when[0] ? "  -  " : "", it.when);
  lv_label_set_text(newsMeta_, meta);
  lv_label_set_text(newsTitle_, it.title);
  lv_label_set_text(newsBody_, it.summary[0] ? it.summary : "No summary available.");
  if (newsOverlay_ != nullptr) {
    lv_obj_clear_flag(newsOverlay_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(newsOverlay_);
  }
}

void HaloUi::hideNewsDetail() {
  if (newsOverlay_ != nullptr && !lv_obj_has_flag(newsOverlay_, LV_OBJ_FLAG_HIDDEN)) {
    evlog("NEWS closed");
    lv_obj_add_flag(newsOverlay_, LV_OBJ_FLAG_HIDDEN);
  }
}

void HaloUi::buildReportOverlay() {
  reportOverlay_ = lv_obj_create(lv_layer_top());
  lv_obj_set_size(reportOverlay_, HALO_LCD_W, HALO_LCD_H);
  lv_obj_align(reportOverlay_, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(reportOverlay_, hex(0x000000), 0);
  lv_obj_set_style_bg_opa(reportOverlay_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(reportOverlay_, 0, 0);
  lv_obj_set_style_pad_left(reportOverlay_, 8, 0);
  lv_obj_set_style_pad_right(reportOverlay_, 8, 0);
  lv_obj_set_style_pad_top(reportOverlay_, 8, 0);
  lv_obj_set_style_pad_bottom(reportOverlay_, 14, 0);
  lv_obj_set_style_pad_row(reportOverlay_, 6, 0);
  lv_obj_set_flex_flow(reportOverlay_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scrollbar_mode(reportOverlay_, LV_SCROLLBAR_MODE_OFF);
  lv_obj_add_flag(reportOverlay_, LV_OBJ_FLAG_HIDDEN);
  // No header on the report page either: content uses the full screen.
  weatherPage_.buildReport(reportOverlay_);
  lv_obj_add_event_cb(reportOverlay_, [](lv_event_t* e) {
    int dir = lv_indev_get_gesture_dir(lv_event_get_indev(e));
    if (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) ui().hideReport();
  }, LV_EVENT_GESTURE, nullptr);
  lv_obj_add_event_cb(reportOverlay_, [](lv_event_t*) { ui().hideReport(); },
                      LV_EVENT_CLICKED, nullptr);
}

void HaloUi::hideReport() {
  if (reportOverlay_ != nullptr && !lv_obj_has_flag(reportOverlay_, LV_OBJ_FLAG_HIDDEN)) {
    evlog("REPORT closed");
    lv_obj_add_flag(reportOverlay_, LV_OBJ_FLAG_HIDDEN);
  }
}

void HaloUi::openWeatherReport(int day) {
  weatherPage_.showReport(day);
  if (reportOverlay_ != nullptr) {
    lv_obj_clear_flag(reportOverlay_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(reportOverlay_);
  }
}

void HaloUi::buildAir(lv_obj_t* tile) {
  lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(tile, 0, 0);
  buildMenu(tile, kAirPage);

  lv_obj_t* aqi = card(tile, 74);
  lv_obj_set_style_pad_all(aqi, 4, 0);
  aqiRail_ = lv_obj_create(aqi);
  lv_obj_set_size(aqiRail_, 6, lv_pct(78));
  lv_obj_add_flag(aqiRail_, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_align(aqiRail_, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_set_style_radius(aqiRail_, 4, 0);
  lv_obj_set_style_border_width(aqiRail_, 0, 0);
  lv_obj_set_style_bg_color(aqiRail_, hex(kMuted), 0);
  lv_obj_set_flex_flow(aqi, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(aqi, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(aqi, 0, 0);
  text(aqi, "AIR QUALITY", &lv_font_montserrat_12, kMuted);
  aqiValue_ = text(aqi, "--", &lv_font_montserrat_28, kText);
  aqiCat_ = text(aqi, "Waiting for air", &lv_font_montserrat_14, kMuted);
  watchTrend(aqi, TrendHistory::AQI);

  lv_obj_t* co2 = card(tile, 52);
  lv_obj_set_style_pad_left(co2, 16, 0);
  co2Rail_ = statusRail(co2);
  pinLeft(text(co2, "CO2", &lv_font_montserrat_14, kMuted), -9);
  pinLeft(text(co2, "ppm", &lv_font_montserrat_12, kMuted), 9);
  co2Value_ = text(co2, "--", &lv_font_montserrat_28, kText);
  lv_obj_add_flag(co2Value_, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_align(co2Value_, LV_ALIGN_RIGHT_MID, -2, 0);
  watchTrend(co2, TrendHistory::CO2);

  lv_obj_t* climate = lv_obj_create(tile);
  lv_obj_set_width(climate, lv_pct(100));
  lv_obj_set_height(climate, 74);
  lv_obj_set_style_bg_opa(climate, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(climate, 0, 0);
  lv_obj_set_style_pad_all(climate, 0, 0);
  lv_obj_set_style_pad_column(climate, 6, 0);
  lv_obj_set_flex_flow(climate, LV_FLEX_FLOW_ROW);
  lv_obj_clear_flag(climate, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t* temp = card(climate, 74);
  lv_obj_set_width(temp, 80);
  lv_obj_set_style_pad_left(temp, 16, 0);
  tempRail_ = statusRail(temp);
  lv_obj_set_height(tempRail_, 22);  // same length as the PRES and PM rails
  lv_obj_set_flex_flow(temp, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(temp, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t* tempTag = text(temp, "TEMP", &lv_font_montserrat_12, kMuted);
  lv_obj_set_style_translate_y(tempTag, 8, 0);
  tempValue_ = text(temp, "--", &lv_font_montserrat_28, kText);
  tempUnit_ = text(temp, "F", &lv_font_montserrat_12, kMuted);
  lv_obj_set_style_translate_y(tempValue_, 3, 0);
  lv_obj_set_style_translate_y(tempUnit_, -5, 0);
  watchTap(temp, 0);
  lv_obj_add_event_cb(temp, HaloUi::onTrendTap, LV_EVENT_CLICKED, (void*)(intptr_t)TrendHistory::TEMP);

  lv_obj_t* hum = card(climate, 74);
  lv_obj_set_width(hum, 78);
  lv_obj_set_style_pad_left(hum, 16, 0);
  humRail_ = statusRail(hum);
  lv_obj_set_height(humRail_, 22);  // same length as the PRES and PM rails
  lv_obj_set_flex_flow(hum, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(hum, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t* humTag = text(hum, "HUMIDITY", &lv_font_montserrat_12, kMuted);
  lv_obj_set_style_translate_y(humTag, 8, 0);
  humValue_ = text(hum, "--", &lv_font_montserrat_28, kText);
  lv_obj_set_style_translate_y(humValue_, 3, 0);
  lv_obj_t* humUnit = text(hum, "%", &lv_font_montserrat_12, kMuted);
  lv_obj_set_style_translate_y(humUnit, -5, 0);
  watchTap(hum, 1);
  lv_obj_add_event_cb(hum, HaloUi::onTrendTap, LV_EVENT_CLICKED, (void*)(intptr_t)TrendHistory::HUM);

  lv_obj_t* pressure = card(tile, 50);
  lv_obj_set_style_pad_left(pressure, 16, 0);
  presRail_ = statusRail(pressure);
  pinLeft(text(pressure, "PRES", &lv_font_montserrat_14, kMuted), -9);
  pinLeft(text(pressure, "hPa", &lv_font_montserrat_12, kMuted), 9);
  pressureValue_ = text(pressure, "--", &lv_font_montserrat_28, kText);
  lv_obj_add_flag(pressureValue_, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_align(pressureValue_, LV_ALIGN_RIGHT_MID, -2, 0);
  watchTrend(pressure, TrendHistory::PRES);

  const char* pmNames[] = {"PM1", "PM2.5", "PM4", "PM10"};
  for (int i = 0; i < 4; i++) {
    lv_obj_t* row = card(tile, 48);
    lv_obj_set_style_pad_left(row, 16, 0);
    pmRail_[i] = statusRail(row);
    pinLeft(text(row, pmNames[i], &lv_font_montserrat_14, kMuted), -9);
    pinLeft(text(row, "ug/m3", &lv_font_montserrat_12, kMuted), 9);
    pmValue_[i] = text(row, "--", &lv_font_montserrat_28, kText);
    lv_obj_add_flag(pmValue_[i], LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_align(pmValue_[i], LV_ALIGN_RIGHT_MID, -2, 0);
    watchTrend(row, TrendHistory::PM1 + i);
  }

  lv_obj_t* voc = card(tile, 76);
  lv_obj_set_style_pad_left(voc, 16, 0);
  vocRail_ = statusRail(voc);
  vocTag_ = text(voc, "VOC IDX", &lv_font_montserrat_12, kMuted);
  pinLeft(vocTag_, -9);
  vocWord_ = text(voc, "--", &lv_font_montserrat_14, kMuted);
  pinLeft(vocWord_, 9);
  vocValue_ = text(voc, "--", &lv_font_montserrat_28, kText);
  lv_obj_add_flag(vocValue_, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_align(vocValue_, LV_ALIGN_RIGHT_MID, -2, 0);
  watchTrend(voc, TrendHistory::VOC);
}

void HaloUi::buildGases(lv_obj_t* tile) {
  lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(tile, 0, 0);

  buildMenu(tile, kGasPage);

  const char* names[] = {"CO", "NO2", "H2", "CH4", "Ethanol", "NH3", "NOx"};
  const char* units[] = {"ppm", "ppm", "ppm", "ppm", "ppm", "ppm", "idx"};
  for (int i = 0; i < 7; i++) {
    lv_obj_t* row = card(tile, 58);
    lv_obj_set_style_pad_left(row, 16, 0);
    gasPip_[i] = lv_obj_create(row);
    lv_obj_set_size(gasPip_[i], 4, lv_pct(68));
    lv_obj_add_flag(gasPip_[i], LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_align(gasPip_[i], LV_ALIGN_LEFT_MID, -12, 0);
    lv_obj_set_style_radius(gasPip_[i], 3, 0);
    lv_obj_set_style_border_width(gasPip_[i], 0, 0);
    lv_obj_set_style_bg_color(gasPip_[i], hex(0x2C3544), 0);
    text(row, names[i], &lv_font_montserrat_12, kMuted);
    lv_obj_align(lv_obj_get_child(row, 1), LV_ALIGN_LEFT_MID, 6, -10);
    text(row, units[i], &lv_font_montserrat_12, kMuted);
    lv_obj_align(lv_obj_get_child(row, 2), LV_ALIGN_LEFT_MID, 6, 10);
    gasValue_[i] = text(row, "--", &lv_font_montserrat_28, kText);
    lv_obj_align(gasValue_[i], LV_ALIGN_RIGHT_MID, -4, 0);
    watchTap(row, 2 + i);
    static const int kGasTrend[7] = {TrendHistory::CO, TrendHistory::NO2, TrendHistory::H2,
                                     TrendHistory::CH4, TrendHistory::ETHANOL, TrendHistory::NH3,
                                     TrendHistory::NOX};
    lv_obj_add_event_cb(row, HaloUi::onTrendTap, LV_EVENT_CLICKED, (void*)(intptr_t)kGasTrend[i]);
  }
}

namespace {
constexpr uint32_t kWifiHistAddr[2] = {0x930000, 0x931000};
constexpr uint32_t kWifiHistBankSize = 0x1000;
constexpr uint32_t kWifiHistMagic = 0x57494648u;  // 'FWIH' little-endian tag
uint32_t wifiHistCrc(const uint8_t* p, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    c ^= p[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return ~c;
}
void histPut32(uint8_t* p, uint32_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24); }
uint32_t histGet32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24); }
}  // namespace

namespace {
const char* wifiSecName(uint8_t enc) {
  switch (enc) {
    case 0: return "OPEN";
    case 1: return "WEP";
    case 2: return "WPA";
    case 3: return "WPA2";
    case 4: return "WPA/2";
    case 5: return "WPA2-ENT";
    case 6: return "WPA3";
    case 7: return "WPA2/3";
    default: return "ENC";
  }
}
}  // namespace

void HaloUi::loadWifiHist() {
  wifiHistLoaded_ = true;
  if (wifiSaved_ == nullptr) return;
  esp_flash_t* chip = esp_flash_default_chip;
  if (chip == nullptr) return;
  uint8_t* buf = static_cast<uint8_t*>(heap_caps_malloc(kWifiHistBankSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (buf == nullptr) return;
  int best = -1;
  uint32_t bestEpoch = 0;
  for (int bnk = 0; bnk < 2; bnk++) {
    if (esp_flash_read(chip, buf, kWifiHistAddr[bnk], 64) != ESP_OK) continue;
    if (histGet32(buf) != kWifiHistMagic) continue;
    uint32_t epoch = histGet32(buf + 4);
    uint16_t cnt = (uint16_t)(buf[8] | (buf[9] << 8));
    uint32_t len = histGet32(buf + 10);
    if (cnt > kWifiMax || len < 20 || len > kWifiHistBankSize) continue;
    if (esp_flash_read(chip, buf, kWifiHistAddr[bnk], len) != ESP_OK) continue;
    if (histGet32(buf + len - 4) != wifiHistCrc(buf, len - 4)) continue;
    if (best < 0 || epoch > bestEpoch) {
      best = bnk;
      bestEpoch = epoch;
    }
  }
  if (best >= 0) {
    wifiHistBank_ = (uint8_t)best;
    if (esp_flash_read(chip, buf, kWifiHistAddr[best], kWifiHistBankSize) == ESP_OK) {
      uint16_t cnt = (uint16_t)(buf[8] | (buf[9] << 8));
      wifiSavedCount_ = cnt > kWifiMax ? kWifiMax : cnt;
      for (int i = 0; i < wifiSavedCount_; i++) {
        const uint8_t* e = buf + 16 + i * 48;
        memcpy(wifiSaved_[i].bssid, e, 18);
        wifiSaved_[i].bssid[17] = 0;
        wifiSaved_[i].firstEpoch = histGet32(e + 18);
        wifiSaved_[i].count = e[22] > 24 ? 24 : e[22];
        wifiSaved_[i].head = e[23] % 24;
        memcpy(wifiSaved_[i].rssi, e + 24, 24);
      }
    }
  }
  heap_caps_free(buf);
}

void HaloUi::saveWifiHist() {
  if (wifiNets_ == nullptr || wifiNetCount_ == 0) return;
  uint32_t nowEp = (uint32_t)time(nullptr);
  if (nowEp < 1700000000UL) return;
  esp_flash_t* chip = esp_flash_default_chip;
  if (chip == nullptr) return;
  uint8_t* buf = static_cast<uint8_t*>(heap_caps_malloc(kWifiHistBankSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (buf == nullptr) return;
  memset(buf, 0, 16);
  int cnt = 0;
  for (int i = 0; i < wifiNetCount_ && cnt < kWifiMax; i++) {
    const WifiNet& w = wifiNets_[i];
    if (w.histCount == 0) continue;
    uint8_t* e = buf + 16 + cnt * 48;
    memcpy(e, w.bssid, 18);
    histPut32(e + 18, w.firstEpoch ? w.firstEpoch : nowEp);
    e[22] = w.histCount;
    e[23] = w.histHead;
    memcpy(e + 24, w.rssiHist, 24);
    cnt++;
  }
  if (cnt == 0) {
    heap_caps_free(buf);
    return;
  }
  uint32_t len = 16 + cnt * 48 + 4;
  histPut32(buf, kWifiHistMagic);
  histPut32(buf + 4, nowEp);
  buf[8] = (uint8_t)(cnt & 0xFF);
  buf[9] = (uint8_t)((cnt >> 8) & 0xFF);
  histPut32(buf + 10, len);
  histPut32(buf + len - 4, wifiHistCrc(buf, len - 4));
  int target = 1 - wifiHistBank_;
  if (esp_flash_erase_region(chip, kWifiHistAddr[target], kWifiHistBankSize) == ESP_OK &&
      esp_flash_write(chip, buf, kWifiHistAddr[target], len) == ESP_OK) {
    wifiHistBank_ = (uint8_t)target;
  }
  heap_caps_free(buf);
}

void HaloUi::buildWifi(lv_obj_t* tile) {
  buildMenu(tile, kWiFiPage);
  lv_obj_t* title = text(tile, "WI-FI NETWORKS", &lv_font_montserrat_14, kGood);
  wifiStatus_ = text(tile, "", &lv_font_montserrat_12, kMuted);
  lv_obj_t* col = lv_obj_create(tile);
  lv_obj_set_width(col, lv_pct(100));
  lv_obj_set_height(col, 0);
  lv_obj_set_flex_grow(col, 1);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(col, 2, 0);
  lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(col, 0, 0);
  lv_obj_set_style_pad_all(col, 0, 0);
  lv_obj_clear_flag(col, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scrollbar_mode(col, LV_SCROLLBAR_MODE_OFF);
  wifiEmpty_ = text(col, "Scanning Wi-Fi...", &lv_font_montserrat_14, kMuted);
  lv_obj_set_width(wifiEmpty_, lv_pct(100));
  lv_obj_set_style_text_align(wifiEmpty_, LV_TEXT_ALIGN_CENTER, 0);
  for (int i = 0; i < kWifiRows; i++) {
    BleRow& r = wifiRows_[i];
    r.box = card(col, 42);
    lv_obj_add_flag(r.box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(r.box, HaloUi::onWifiRowTap, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    lv_obj_set_style_pad_all(r.box, 4, 0);
    lv_obj_set_flex_flow(r.box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r.box, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* left = lv_obj_create(r.box);
    lv_obj_set_width(left, 0);
    lv_obj_set_flex_grow(left, 1);
    lv_obj_set_height(left, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(left, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(left, 0, 0);
    lv_obj_set_style_pad_all(left, 0, 0);
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(left, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(left, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    r.name = text(left, "", &lv_font_montserrat_14, kText);
    lv_obj_set_width(r.name, lv_pct(100));
    lv_label_set_long_mode(r.name, LV_LABEL_LONG_DOT);
    r.mac = text(left, "", &lv_font_montserrat_12, kMuted);
    lv_obj_set_width(r.mac, lv_pct(100));
    lv_label_set_long_mode(r.mac, LV_LABEL_LONG_DOT);
    r.rssi = text(r.box, "", &lv_font_montserrat_12, kBleBlue);
    lv_obj_set_width(r.rssi, 50);
    lv_obj_set_style_text_align(r.rssi, LV_TEXT_ALIGN_RIGHT, 0);
  }
  wifiPageLbl_ = text(tile, "", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(wifiPageLbl_, lv_pct(100));
  lv_obj_set_style_text_align(wifiPageLbl_, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t* radioBar = lv_obj_create(tile);
  lv_obj_set_width(radioBar, lv_pct(100));
  lv_obj_set_height(radioBar, 52);
  lv_obj_set_style_bg_color(radioBar, hex(kCard), 0);
  lv_obj_set_style_bg_opa(radioBar, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(radioBar, 0, 0);
  lv_obj_set_style_radius(radioBar, 14, 0);
  lv_obj_set_style_pad_all(radioBar, 8, 0);
  lv_obj_set_style_pad_column(radioBar, 8, 0);
  lv_obj_set_style_shadow_width(radioBar, 0, 0);
  lv_obj_set_flex_flow(radioBar, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(radioBar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(radioBar, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  text(radioBar, "WI-FI RADIO", &lv_font_montserrat_12, kMuted);
  lv_obj_t* rb = lv_obj_create(radioBar);
  lv_obj_set_size(rb, 78, 36);
  lv_obj_set_style_radius(rb, 12, 0);
  lv_obj_set_style_border_width(rb, 0, 0);
  lv_obj_set_style_pad_all(rb, 0, 0);
  lv_obj_set_style_shadow_width(rb, 0, 0);
  lv_obj_set_style_bg_color(rb, hex(0x2C3544), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(rb, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_clear_flag(rb, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(rb, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(rb, HaloUi::onWifiRadioTap, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* rl = text(rb, "ON", &lv_font_montserrat_14, kText);
  lv_obj_center(rl);
  lv_obj_clear_flag(rl, LV_OBJ_FLAG_CLICKABLE);
  wifiRadioBtn_ = rb;
  wifiRadioLbl_ = rl;
  updateWifiRadioUI();
  refreshWifiPage();
}

void HaloUi::updateWifiRadioUI() {
  if (wifiRadioLbl_ == nullptr || wifiRadioBtn_ == nullptr) return;
  bool on = network().wifiRadioOn();
  lv_label_set_text(wifiRadioLbl_, on ? "ON" : "OFF");
  lv_obj_set_style_bg_color(wifiRadioBtn_, hex(on ? kGood : 0x2C3544), 0);
  lv_obj_set_style_text_color(wifiRadioLbl_, hex(on ? 0x04140C : kText), 0);
}

void HaloUi::onWifiRadioTap(lv_event_t* e) {
  if (touchDragged()) return;
  network().setWifiRadio(!network().wifiRadioOn());
  ui().updateWifiRadioUI();
}

void HaloUi::refreshWifiPage() {
  if (wifiNets_ == nullptr) return;
  int n = wifiNetCount_;
  int pages = n > 0 ? (n + kWifiRows - 1) / kWifiRows : 1;
  if (wifiPage_ >= pages) wifiPage_ = pages - 1;
  if (wifiPage_ < 0) wifiPage_ = 0;
  char buf[96];
  if (wifiStatus_ != nullptr) {
    if (wifiScanPending_) strlcpy(buf, "Scanning...", sizeof(buf));
    else snprintf(buf, sizeof(buf), "%d networks found", n);
    const char* cur = lv_label_get_text(wifiStatus_);
    if (cur == nullptr || strcmp(cur, buf) != 0) lv_label_set_text(wifiStatus_, buf);
  }
  if (wifiPageLbl_ != nullptr) {
    snprintf(buf, sizeof(buf), "Page %d of %d", wifiPage_ + 1, pages);
    const char* cur = lv_label_get_text(wifiPageLbl_);
    if (cur == nullptr || strcmp(cur, buf) != 0) lv_label_set_text(wifiPageLbl_, buf);
  }
  int base = wifiPage_ * kWifiRows;
  for (int i = 0; i < kWifiRows; i++) {
    BleRow& r = wifiRows_[i];
    if (r.box == nullptr) continue;
    int di = base + i;
    if (di < n) {
      wifiRowIdx_[i] = di;
      lv_obj_clear_flag(r.box, LV_OBJ_FLAG_HIDDEN);
      const WifiNet& w = wifiNets_[di];
      auto setIfChanged = [](lv_obj_t* l, const char* v) {
        const char* cur = lv_label_get_text(l);
        if (cur == nullptr || strcmp(cur, v) != 0) lv_label_set_text(l, v);
      };
      setIfChanged(r.name, w.hidden || w.ssid[0] == 0 ? "(hidden)" : w.ssid);
      char sub[64];
      snprintf(sub, sizeof(sub), "%s  ch%u  %s", w.bssid, (unsigned)w.ch, wifiSecName(w.enc));
      setIfChanged(r.mac, sub);
      snprintf(buf, sizeof(buf), "%d dBm", (int)w.rssi);
      setIfChanged(r.rssi, buf);
    } else {
      wifiRowIdx_[i] = -1;
      lv_obj_add_flag(r.box, LV_OBJ_FLAG_HIDDEN);
    }
  }
  if (wifiEmpty_ != nullptr) {
    if (n > 0 || wifiScanPending_) lv_obj_add_flag(wifiEmpty_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(wifiEmpty_, LV_OBJ_FLAG_HIDDEN);
  }
}

void HaloUi::buildDevice(lv_obj_t* tile) {
  buildMenu(tile, kDevicePage);
  lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  {
    lv_obj_t* pt = text(tile, "DEVICE & SENSORS", &lv_font_montserrat_12, kText);
    lv_obj_set_width(pt, lv_pct(100));
    lv_obj_set_style_text_align(pt, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_letter_space(pt, 1, 0);
  }

  lv_obj_t* body = card(tile, 352);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(body, 6, 0);
  devName_ = text(body, "", &lv_font_montserrat_14, kText);
  lv_obj_set_width(devName_, lv_pct(100));
  lv_label_set_long_mode(devName_, LV_LABEL_LONG_DOT);
  devBody_ = text(body, "Starting", &lv_font_montserrat_12, kText);
  lv_label_set_long_mode(devBody_, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(devBody_, lv_pct(100));
  lv_obj_set_style_text_line_space(devBody_, 3, 0);

  // Weather location lives here now (was its own page): typing box,
  // then SET underneath, and REBOOT (HOLD) at the very bottom.
  auto fullTa = [&](lv_obj_t* parent, const char* placeholder, bool password) -> lv_obj_t* {
    lv_obj_t* ta = lv_textarea_create(parent);
    lv_obj_set_width(ta, lv_pct(100));
    lv_obj_set_height(ta, 42);
    lv_textarea_set_placeholder_text(ta, placeholder);
    lv_textarea_set_max_length(ta, 40);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_password_mode(ta, password);
    lv_obj_set_style_text_font(ta, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ta, hex(kText), 0);
    lv_obj_set_style_bg_color(ta, hex(0x0B1018), 0);
    lv_obj_set_style_bg_opa(ta, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ta, 1, 0);
    lv_obj_set_style_border_color(ta, hex(0x2C3544), 0);
    lv_obj_add_event_cb(ta, HaloUi::onTaFocus, LV_EVENT_FOCUSED, nullptr);
    return ta;
  };
  auto greenPill = [&](lv_obj_t* parent, const char* labelText, void (*cb)(lv_event_t*),
                       lv_event_code_t code) -> lv_obj_t* {
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_set_width(b, lv_pct(100));
    lv_obj_set_height(b, 42);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, hex(kGood), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, code, nullptr);
    lv_obj_t* m = text(b, labelText, &lv_font_montserrat_18, 0x04140C);
    lv_obj_center(m);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
    return b;
  };
  auto greyPill = [&](lv_obj_t* parent, const char* labelText, void (*cb)(lv_event_t*),
                      lv_event_code_t code) -> lv_obj_t* {
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_set_width(b, lv_pct(100));
    lv_obj_set_height(b, 42);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, hex(0x2C3544), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, code, nullptr);
    lv_obj_t* m = text(b, labelText, &lv_font_montserrat_18, kText);
    lv_obj_center(m);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
    return b;
  };

  // Flexible spacer pins the weather location + reboot to the bottom while
  // leaving the status card its full height at the top.
  lv_obj_t* spacer = lv_obj_create(tile);
  lv_obj_set_width(spacer, lv_pct(100));
  lv_obj_set_height(spacer, 0);
  lv_obj_set_flex_grow(spacer, 1);
  lv_obj_set_style_bg_opa(spacer, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(spacer, 0, 0);
  lv_obj_set_style_pad_all(spacer, 0, 0);
  lv_obj_clear_flag(spacer, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

  // (settingBlock is defined below buildDevice, so style this block inline.)
  lv_obj_t* locBlock = lv_obj_create(tile);
  lv_obj_set_width(locBlock, lv_pct(100));
  lv_obj_set_height(locBlock, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_color(locBlock, hex(kCard), 0);
  lv_obj_set_style_bg_opa(locBlock, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(locBlock, 0, 0);
  lv_obj_set_style_radius(locBlock, 14, 0);
  lv_obj_set_style_pad_all(locBlock, 10, 0);
  lv_obj_set_style_shadow_width(locBlock, 0, 0);
  lv_obj_set_flex_flow(locBlock, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(locBlock, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(locBlock, 10, 0);
  lv_obj_clear_flag(locBlock, LV_OBJ_FLAG_SCROLLABLE);
  text(locBlock, "WEATHER LOCATION", &lv_font_montserrat_12, kMuted);
  locTa_ = fullTa(locBlock, settings().place[0] ? settings().place : "City, Region", false);
  greenPill(locBlock, "SET", HaloUi::onLocSetTap, LV_EVENT_CLICKED);

  greyPill(tile, "REBOOT (HOLD)", HaloUi::onRebootHold, LV_EVENT_LONG_PRESSED);
}

namespace {
// One settings block: heading on its own line, control underneath, card
// styled like the dashboard cards. Tiles are 640 tall (618 usable), so
// blocks are sized generously and distributed with SPACE_BETWEEN rather
// than crammed against the top edge.
lv_obj_t* settingBlock(lv_obj_t* tile, const char* heading) {
  lv_obj_t* block = lv_obj_create(tile);
  lv_obj_set_width(block, lv_pct(100));
  lv_obj_set_height(block, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_color(block, hex(kCard), 0);
  lv_obj_set_style_bg_opa(block, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(block, 0, 0);
  lv_obj_set_style_radius(block, 14, 0);
  lv_obj_set_style_pad_all(block, 6, 0);
  lv_obj_set_style_shadow_width(block, 0, 0);
  lv_obj_set_flex_flow(block, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(block, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(block, 6, 0);
  lv_obj_clear_flag(block, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* head = text(block, heading, &lv_font_montserrat_12, kMuted);
  lv_obj_set_style_text_letter_space(head, 1, 0);
  return block;
}

lv_obj_t* pageTitle(lv_obj_t* tile, const char* title) {
  lv_obj_t* t = text(tile, title, &lv_font_montserrat_12, kText);
  lv_obj_set_width(t, lv_pct(100));
  lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_letter_space(t, 1, 0);
  return t;
}

lv_obj_t* pillBtn(lv_obj_t* parent, const char* labelText, void (*cb)(lv_event_t*), intptr_t arg) {
  lv_obj_t* btn = lv_obj_create(parent);
  lv_obj_set_width(btn, lv_pct(100));
  lv_obj_set_height(btn, 44);
  lv_obj_set_style_radius(btn, 14, 0);
  lv_obj_set_style_border_width(btn, 0, 0);
  lv_obj_set_style_pad_all(btn, 0, 0);
  lv_obj_set_style_shadow_width(btn, 0, 0);
  lv_obj_set_style_bg_color(btn, hex(0x2C3544), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, (void*)arg);
  lv_obj_t* mark = text(btn, labelText, &lv_font_montserrat_18, kText);
  lv_obj_center(mark);
  lv_obj_clear_flag(mark, LV_OBJ_FLAG_CLICKABLE);
  return btn;
}

void sliderRow(lv_obj_t* parent, lv_obj_t** sliderOut, lv_obj_t** pctOut, void (*cb)(lv_event_t*),
               void (*releaseCb)(lv_event_t*)) {
  lv_obj_t* row = lv_obj_create(parent);
  lv_obj_set_width(row, lv_pct(100));
  lv_obj_set_height(row, 32);
  lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(row, 0, 0);
  lv_obj_set_style_pad_all(row, 0, 0);
  lv_obj_set_style_pad_left(row, 14, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, 6, 0);
  lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t* slider = lv_slider_create(row);
  lv_obj_set_flex_grow(slider, 1);
  lv_obj_set_width(slider, 0);
  lv_obj_set_height(slider, 18);
  lv_obj_set_style_pad_all(slider, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_ver(slider, -2, LV_PART_KNOB);
  lv_obj_set_style_pad_hor(slider, -2, LV_PART_KNOB);
  lv_slider_set_range(slider, 0, 100);
  lv_obj_add_event_cb(slider, cb, LV_EVENT_VALUE_CHANGED, nullptr);
  if (releaseCb != nullptr) lv_obj_add_event_cb(slider, releaseCb, LV_EVENT_RELEASED, nullptr);
  *sliderOut = slider;
  *pctOut = text(row, "--%", &lv_font_montserrat_14, kMuted);
  lv_obj_set_width(*pctOut, 36);
  lv_obj_set_style_text_align(*pctOut, LV_TEXT_ALIGN_RIGHT, 0);
}

// Stepper row: "−" button, centred value label, "+" button. Height 48.
lv_obj_t* stepperRow(lv_obj_t* parent, lv_obj_t** valueOut, void (*cb)(lv_event_t*), int wEach) {
  (void)wEach;
  lv_obj_t* col = lv_obj_create(parent);
  lv_obj_set_width(col, lv_pct(100));
  lv_obj_set_height(col, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(col, 0, 0);
  lv_obj_set_style_pad_all(col, 0, 0);
  lv_obj_set_style_pad_row(col, 8, 0);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(col, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  // Value display gets its own centred line so it never collides with
  // the +/- buttons underneath.
  *valueOut = text(col, "--", &lv_font_montserrat_18, kText);
  lv_obj_set_width(*valueOut, lv_pct(100));
  lv_obj_set_style_text_align(*valueOut, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t* row = lv_obj_create(col);
  lv_obj_set_width(row, lv_pct(100));
  lv_obj_set_height(row, 44);
  lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(row, 0, 0);
  lv_obj_set_style_pad_all(row, 0, 0);
  lv_obj_set_style_pad_column(row, 10, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  auto makeBtn = [&](const char* labelText, int dir) {
    lv_obj_t* b = lv_obj_create(row);
    lv_obj_set_height(b, 44);
    lv_obj_set_width(b, 0);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, hex(0x2C3544), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void*)(intptr_t)dir);
    lv_obj_t* m = text(b, labelText, &lv_font_montserrat_18, kText);
    lv_obj_center(m);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
    return b;
  };
  makeBtn("-", -1);
  makeBtn("+", 1);
  return col;
}

}  // namespace

void HaloUi::buildSettings(lv_obj_t* tile) {
  buildMenu(tile, kSettingsPage);
  pageTitle(tile, "LIGHT & DISPLAY");
  lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  lv_obj_t* screenBlock = settingBlock(tile, "SCREEN BRIGHTNESS");
  sliderRow(screenBlock, &brightSlider_, &brightPct_, HaloUi::onBrightChange, HaloUi::onBrightRelease);

  auto makeToggle = [&](int id, const char* heading) {
    lv_obj_t* block = settingBlock(tile, heading);
    lv_obj_t* btn = pillBtn(block, "OFF", HaloUi::onToggleTap, id);
    tglBtn_[id] = btn;
    tglLabel_[id] = lv_obj_get_child(btn, 0);
  };
  makeToggle(TglNight, "NIGHT MODE");
  makeToggle(TglClock, "24-HOUR CLOCK");
  makeToggle(TglBlink, "STARTUP BLINK");

  lv_obj_t* ringBlock = settingBlock(tile, "RING LIGHT");
  ringBtn_ = pillBtn(ringBlock, "ON", HaloUi::onRingTap, 0);
  ringBtnLabel_ = lv_obj_get_child(ringBtn_, 0);

  // Ring effect: current selection on its own line, then the +/- controls
  // underneath, so it is clear which control belongs to which value.
  lv_obj_t* effectBlock = settingBlock(tile, "RING EFFECT");
  ringEffectVal_ = text(effectBlock, "--", &lv_font_montserrat_18, kText);
  lv_obj_set_width(ringEffectVal_, lv_pct(100));
  lv_obj_set_style_text_align(ringEffectVal_, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t* effectBtns = lv_obj_create(effectBlock);
  lv_obj_set_width(effectBtns, lv_pct(100));
  lv_obj_set_height(effectBtns, 44);
  lv_obj_set_style_bg_opa(effectBtns, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(effectBtns, 0, 0);
  lv_obj_set_style_pad_all(effectBtns, 0, 0);
  lv_obj_set_flex_flow(effectBtns, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(effectBtns, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(effectBtns, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  auto effectBtn = [&](const char* labelText, int dir) {
    lv_obj_t* b = lv_obj_create(effectBtns);
    lv_obj_set_width(b, lv_pct(50));
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_height(b, 44);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, hex(0x2C3544), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, HaloUi::onEffectStep, LV_EVENT_CLICKED, (void*)(intptr_t)dir);
    lv_obj_t* m = text(b, labelText, &lv_font_montserrat_18, kText);
    lv_obj_center(m);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
    return b;
  };
  effectBtn("-", -1);
  effectBtn("+", 1);

  lv_obj_t* ringBrightBlock = settingBlock(tile, "RING BRIGHTNESS");
  sliderRow(ringBrightBlock, &ringBrightSlider_, &ringBrightPct_, HaloUi::onRingBrightChange, HaloUi::onRingBrightRelease);
}

void HaloUi::buildSettings2(lv_obj_t* tile) {
  buildMenu(tile, kSettings2Page);
  pageTitle(tile, "PAGES & SENSORS");
  lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  auto makeToggle = [&](int id, const char* heading) {
    lv_obj_t* block = settingBlock(tile, heading);
    lv_obj_t* btn = pillBtn(block, "OFF", HaloUi::onToggleTap, id);
    tglBtn_[id] = btn;
    tglLabel_[id] = lv_obj_get_child(btn, 0);
  };
  makeToggle(TglRotation, "PAGE ROTATION");

  // Delay timer sits directly under the rotation switch.
  lv_obj_t* intervalBlock = settingBlock(tile, "PAGE INTERVAL");
  stepperRow(intervalBlock, &cycleVal_, HaloUi::onCycleStep, 64);

  makeToggle(TglHistory, "AQI HISTORY");
  makeToggle(TglAsc, "CO2 CALIBRATION");

  // Temperature unit: two pill buttons in a radio group (moved from Device).
  lv_obj_t* unitBlock = settingBlock(tile, "TEMPERATURE UNIT");
  lv_obj_t* unitRow = lv_obj_create(unitBlock);
  lv_obj_set_width(unitRow, lv_pct(100));
  lv_obj_set_height(unitRow, 42);
  lv_obj_set_style_bg_opa(unitRow, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(unitRow, 0, 0);
  lv_obj_set_style_pad_all(unitRow, 0, 0);
  lv_obj_set_style_pad_column(unitRow, 8, 0);
  lv_obj_set_flex_flow(unitRow, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(unitRow, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(unitRow, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  const char* unitNames[2] = {"\xC2\xB0" "F", "\xC2\xB0" "C"};
  const uint8_t unitIds[2] = {TEMP_F, TEMP_C};
  for (int i = 0; i < 2; i++) {
    lv_obj_t* btn = lv_obj_create(unitRow);
    lv_obj_set_height(btn, 42);
    lv_obj_set_width(btn, 0);
    lv_obj_set_flex_grow(btn, 1);
    lv_obj_set_style_radius(btn, 14, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_bg_color(btn, hex(0x2C3544), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(btn, HaloUi::onUnitTap, LV_EVENT_CLICKED, (void*)(intptr_t)unitIds[i]);
    lv_obj_t* mark = text(btn, unitNames[i], &lv_font_montserrat_18, kText);
    lv_obj_center(mark);
    lv_obj_clear_flag(mark, LV_OBJ_FLAG_CLICKABLE);
    unitBtn_[i] = btn;
  }
  updateUnitButtons();
}

namespace {
const char* wifiModeText(uint8_t m) {
  if (m == 1) return "HOME WI-FI ONLY";
  if (m == 2) return "MOBILE HOTSPOT ONLY";
#if !defined(HALO_HOME_BUILD)
  if (m == 3) return "HOTEL WI-FI ONLY";
#endif
  if (m == 4) return "CUSTOM NETWORK ONLY";
#if defined(HALO_HOME_BUILD)
  return "AUTO: home, then hotspot";
#else
  return "AUTO: home, then hotel, then hotspot";
#endif
}

// SSID saved for a slot, with the same fallbacks as wifiBeginSlot().
const char* slotSsid(const Settings& c, uint8_t slot) {
  if (slot == 0) return c.wifiSsid2[0] ? c.wifiSsid2 : c.wifiSsid;
  if (slot == 1) return c.wifiSsid;
  if (slot == 2) return c.wifiSsid3;
  return c.wifiSsid4;
}
uint8_t modeToSlot(uint8_t mode) {
  if (mode == 1) return 0;
  if (mode == 2) return 1;
  if (mode == 3) return 2;
  if (mode == 4) return 3;
  return 0;
}
}  // namespace

void HaloUi::refreshWifiStatus() {
  const Settings& cfg = settings();
  for (int m = 0; m <= 4; m++) {
    if (wifiPills_[m] == nullptr) continue;
    bool sel = cfg.wifiMode == (uint8_t)m;
    lv_obj_set_style_bg_color(wifiPills_[m], hex(sel ? kGood : 0x2C3544), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(wifiPills_[m], LV_OPA_COVER, LV_PART_MAIN);
    if (wifiPillLbl_[m] != nullptr)
      lv_obj_set_style_text_color(wifiPillLbl_[m], hex(sel ? 0x04140C : kText), 0);
  }
  if (wifiModeLbl_ != nullptr) {
    const char* t = wifiModeText(cfg.wifiMode);
    if (strcmp(lv_label_get_text(wifiModeLbl_), t) != 0) lv_label_set_text(wifiModeLbl_, t);
  }
  if (wifiStatusLbl_ != nullptr) {
    char buf[56];
    if (cfg.wifiMode == 0) {
      const char* first = slotSsid(cfg, 0);
      snprintf(buf, sizeof(buf), "AUTO: tries %s first", first[0] ? first : "(not saved)");
    } else {
      const char* s = slotSsid(cfg, modeToSlot(cfg.wifiMode));
      snprintf(buf, sizeof(buf), "NETWORK: %s", s[0] ? s : "(not saved)");
    }
    if (strcmp(lv_label_get_text(wifiStatusLbl_), buf) != 0) lv_label_set_text(wifiStatusLbl_, buf);
  }
}

void HaloUi::buildSettings5(lv_obj_t* tile) {
  buildMenu(tile, kSettings5Page);
  pageTitle(tile, "WI-FI & NETWORK");
  lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(tile, 6, 0);

  // Buttons only: HOME / MOBILE HOTSPOT (/ HOTEL WI-FI, office) / AUTO /
  // CUSTOM -- one full-width pill per row, stacked top-to-bottom with
  // small gaps, the same layout as the other settings pages. The networks
  // are pre-saved (web portal, MQTT text/wifi*_ssid|pass, or the CUSTOM
  // subpage); the status line under the block shows the SSID the
  // selection will join. Home Wi-Fi goes direct to HA on the LAN; every
  // other network uses the secured tunnel.
  // The block grows to fill the tile and its rows distribute evenly, so
  // the five buttons get real gaps between them and nothing strands at
  // the bottom of the screen.
  lv_obj_t* modeBlock = settingBlock(tile, "WIFI MODE");
  lv_obj_set_flex_grow(modeBlock, 1);
  lv_obj_set_flex_align(modeBlock, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  auto modePill = [&](const char* labelText, uint8_t mode) -> lv_obj_t* {
    lv_obj_t* b = lv_obj_create(modeBlock);
    lv_obj_set_width(b, lv_pct(100));
    lv_obj_set_height(b, 42);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, hex(0x2C3544), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, HaloUi::onWifiModeTap, LV_EVENT_CLICKED, (void*)(intptr_t)mode);
    lv_obj_t* m = text(b, labelText, &lv_font_montserrat_14, kText);
    lv_obj_center(m);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
    wifiPills_[mode] = b;
    wifiPillLbl_[mode] = m;
    return b;
  };
  modePill("HOME WI-FI", 1);
  modePill("MOBILE HOTSPOT", 2);
  modePill("HOTEL WI-FI", 3);
  modePill("AUTO", 0);
  // CUSTOM navigates to the subpage instead of switching mode directly.
  {
    lv_obj_t* b = lv_obj_create(modeBlock);
    lv_obj_set_width(b, lv_pct(100));
    lv_obj_set_height(b, 42);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, hex(0x2C3544), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, HaloUi::onCustomOpen, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* m = text(b, "CUSTOM >", &lv_font_montserrat_14, kText);
    lv_obj_center(m);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
    wifiPills_[4] = b;
    wifiPillLbl_[4] = m;
  }
  // REMOTE SERVER opens its settings overlay (server IP/hostname, port,
  // user, password) -- used by every network except home Wi-Fi.
  {
    lv_obj_t* b = lv_obj_create(modeBlock);
    lv_obj_set_width(b, lv_pct(100));
    lv_obj_set_height(b, 42);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, hex(0x2C3544), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, HaloUi::onRemoteOpen, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* m = text(b, "REMOTE SERVER >", &lv_font_montserrat_14, kText);
    lv_obj_center(m);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
  }
  wifiStatusLbl_ = text(tile, "", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(wifiStatusLbl_, lv_pct(100));
  lv_obj_set_style_text_align(wifiStatusLbl_, LV_TEXT_ALIGN_CENTER, 0);
  refreshWifiStatus();
}

void HaloUi::buildCustomOverlay() {
  // CUSTOM NETWORK is an overlay on top of the Wi-Fi page -- never part
  // of swipe navigation. It appears only when the CUSTOM button is tapped.
  custOverlay_ = lv_obj_create(lv_layer_top());
  lv_obj_set_size(custOverlay_, HALO_LCD_W, HALO_LCD_H);
  lv_obj_align(custOverlay_, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(custOverlay_, hex(0x000000), 0);
  lv_obj_set_style_bg_opa(custOverlay_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(custOverlay_, 0, 0);
  lv_obj_set_style_pad_left(custOverlay_, 8, 0);
  lv_obj_set_style_pad_right(custOverlay_, 8, 0);
  lv_obj_set_style_pad_top(custOverlay_, 8, 0);
  lv_obj_set_style_pad_bottom(custOverlay_, 14, 0);
  lv_obj_set_style_pad_row(custOverlay_, 6, 0);
  lv_obj_set_flex_flow(custOverlay_, LV_FLEX_FLOW_COLUMN);
  lv_obj_add_flag(custOverlay_, LV_OBJ_FLAG_HIDDEN);

  auto fullTa = [&](lv_obj_t* parent, const char* placeholder, bool password) -> lv_obj_t* {
    lv_obj_t* ta = lv_textarea_create(parent);
    lv_obj_set_width(ta, lv_pct(100));
    lv_obj_set_height(ta, 42);
    lv_textarea_set_placeholder_text(ta, placeholder);
    lv_textarea_set_max_length(ta, 40);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_password_mode(ta, password);
    lv_obj_set_style_text_font(ta, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ta, hex(kText), 0);
    lv_obj_set_style_bg_color(ta, hex(0x0B1018), 0);
    lv_obj_set_style_bg_opa(ta, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ta, 1, 0);
    lv_obj_set_style_border_color(ta, hex(0x2C3544), 0);
    lv_obj_add_event_cb(ta, HaloUi::onTaFocus, LV_EVENT_FOCUSED, nullptr);
    return ta;
  };
  auto greenPill = [&](lv_obj_t* parent, const char* labelText, void (*cb)(lv_event_t*),
                       lv_event_code_t code) -> lv_obj_t* {
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_set_width(b, lv_pct(100));
    lv_obj_set_height(b, 42);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, hex(kGood), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, code, nullptr);
    lv_obj_t* m = text(b, labelText, &lv_font_montserrat_18, 0x04140C);
    lv_obj_center(m);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
    return b;
  };
  auto greyPill = [&](lv_obj_t* parent, const char* labelText, void (*cb)(lv_event_t*),
                      lv_event_code_t code) -> lv_obj_t* {
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_set_width(b, lv_pct(100));
    lv_obj_set_height(b, 42);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, hex(0x2C3544), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, code, nullptr);
    lv_obj_t* m = text(b, labelText, &lv_font_montserrat_18, kText);
    lv_obj_center(m);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
    return b;
  };

  lv_obj_t* title = text(custOverlay_, "CUSTOM NETWORK", &lv_font_montserrat_12, kText);
  lv_obj_set_width(title, lv_pct(100));
  lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
  // CONNECT saves this as the custom network and joins it now; the
  // HOME / MOBILE HOTSPOT / HOTEL entries stay untouched.
  lv_obj_t* block = settingBlock(custOverlay_, "CUSTOM NETWORK");
  custSsidTa_ = fullTa(block, "Network name (SSID)", false);
  if (settings().wifiSsid4[0]) lv_textarea_set_text(custSsidTa_, settings().wifiSsid4);
  custPassTa_ = fullTa(block, "Password (empty for open Wi-Fi)", true);
  greenPill(block, "CONNECT", HaloUi::onCustomConnect, LV_EVENT_CLICKED);
  greyPill(custOverlay_, "< BACK", HaloUi::onCustomBack, LV_EVENT_CLICKED);
  lv_obj_t* st = text(custOverlay_, "SAVES + JOINS NOW", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(st, lv_pct(100));
  lv_obj_set_style_text_align(st, LV_TEXT_ALIGN_CENTER, 0);
}
void HaloUi::buildRemoteOverlay() {
  // REMOTE MQTT SERVER settings: overlay on top of the Wi-Fi page, like
  // CUSTOM NETWORK. Only the non-home networks use these credentials;
  // home Wi-Fi always talks direct to the LAN broker.
  remoteOverlay_ = lv_obj_create(lv_layer_top());
  lv_obj_set_size(remoteOverlay_, HALO_LCD_W, HALO_LCD_H);
  lv_obj_align(remoteOverlay_, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(remoteOverlay_, hex(0x000000), 0);
  lv_obj_set_style_bg_opa(remoteOverlay_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(remoteOverlay_, 0, 0);
  lv_obj_set_style_pad_left(remoteOverlay_, 8, 0);
  lv_obj_set_style_pad_right(remoteOverlay_, 8, 0);
  lv_obj_set_style_pad_top(remoteOverlay_, 8, 0);
  lv_obj_set_style_pad_bottom(remoteOverlay_, 14, 0);
  lv_obj_set_style_pad_row(remoteOverlay_, 6, 0);
  lv_obj_set_flex_flow(remoteOverlay_, LV_FLEX_FLOW_COLUMN);
  lv_obj_add_flag(remoteOverlay_, LV_OBJ_FLAG_HIDDEN);

  auto fullTa = [&](lv_obj_t* parent, const char* placeholder, bool password, int maxLen) -> lv_obj_t* {
    lv_obj_t* ta = lv_textarea_create(parent);
    lv_obj_set_width(ta, lv_pct(100));
    lv_obj_set_height(ta, 42);
    lv_textarea_set_placeholder_text(ta, placeholder);
    lv_textarea_set_max_length(ta, maxLen);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_password_mode(ta, password);
    lv_obj_set_style_text_font(ta, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ta, hex(kText), 0);
    lv_obj_set_style_bg_color(ta, hex(0x0B1018), 0);
    lv_obj_set_style_bg_opa(ta, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ta, 1, 0);
    lv_obj_set_style_border_color(ta, hex(0x2C3544), 0);
    lv_obj_add_event_cb(ta, HaloUi::onTaFocus, LV_EVENT_FOCUSED, nullptr);
    return ta;
  };
  auto greenPill = [&](lv_obj_t* parent, const char* labelText, void (*cb)(lv_event_t*),
                       lv_event_code_t code) -> lv_obj_t* {
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_set_width(b, lv_pct(100));
    lv_obj_set_height(b, 42);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, hex(kGood), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, code, nullptr);
    lv_obj_t* m = text(b, labelText, &lv_font_montserrat_18, 0x04140C);
    lv_obj_center(m);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
    return b;
  };
  auto greyPill = [&](lv_obj_t* parent, const char* labelText, void (*cb)(lv_event_t*),
                      lv_event_code_t code) -> lv_obj_t* {
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_set_width(b, lv_pct(100));
    lv_obj_set_height(b, 42);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, hex(0x2C3544), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, code, nullptr);
    lv_obj_t* m = text(b, labelText, &lv_font_montserrat_18, kText);
    lv_obj_center(m);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
    return b;
  };

  lv_obj_t* title = text(remoteOverlay_, "REMOTE MQTT SERVER", &lv_font_montserrat_12, kText);
  lv_obj_set_width(title, lv_pct(100));
  lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t* block = settingBlock(remoteOverlay_, "REMOTE SERVER");
  remoteHostTa_ = fullTa(block, "Server IP or hostname", false, 63);
  if (settings().remoteMqttHost[0]) lv_textarea_set_text(remoteHostTa_, settings().remoteMqttHost);
  remotePortTa_ = fullTa(block, "Port (8883)", false, 5);
  {
    char pb[8];
    snprintf(pb, sizeof(pb), "%u", (unsigned)settings().remoteMqttPort);
    lv_textarea_set_text(remotePortTa_, pb);
  }
  remoteUserTa_ = fullTa(block, "Username", false, 32);
  if (settings().remoteMqttUser[0]) lv_textarea_set_text(remoteUserTa_, settings().remoteMqttUser);
  remotePassTa_ = fullTa(block, "Password", true, 64);
  greenPill(block, "SAVE", HaloUi::onRemoteSave, LV_EVENT_CLICKED);
  greyPill(remoteOverlay_, "< BACK", HaloUi::onRemoteBack, LV_EVENT_CLICKED);
  lv_obj_t* st = text(remoteOverlay_, "USED ON HOTSPOT / HOTEL / CUSTOM", &lv_font_montserrat_12, kMuted);
  lv_obj_set_width(st, lv_pct(100));
  lv_obj_set_style_text_align(st, LV_TEXT_ALIGN_CENTER, 0);
}

void HaloUi::onRemoteOpen(lv_event_t* e) {
  if (touchDragged()) return;
  if (ui().remoteOverlay_ != nullptr) lv_obj_clear_flag(ui().remoteOverlay_, LV_OBJ_FLAG_HIDDEN);
}

void HaloUi::onRemoteBack(lv_event_t* e) {
  if (touchDragged()) return;
  HaloUi& self = ui();
  if (self.kb_ != nullptr) lv_obj_add_flag(self.kb_, LV_OBJ_FLAG_HIDDEN);
  if (self.remoteOverlay_ != nullptr) lv_obj_add_flag(self.remoteOverlay_, LV_OBJ_FLAG_HIDDEN);
}

void HaloUi::onRemoteSave(lv_event_t* e) {
  if (touchDragged()) return;
  HaloUi& self = ui();
  Settings& cfg = settings();
  const char* host = self.remoteHostTa_ ? lv_textarea_get_text(self.remoteHostTa_) : "";
  strncpy(cfg.remoteMqttHost, host, sizeof(cfg.remoteMqttHost) - 1);
  cfg.remoteMqttHost[sizeof(cfg.remoteMqttHost) - 1] = 0;
  int port = self.remotePortTa_ ? atoi(lv_textarea_get_text(self.remotePortTa_)) : 0;
  if (port > 0 && port <= 65535) cfg.remoteMqttPort = (uint16_t)port;
  const char* user = self.remoteUserTa_ ? lv_textarea_get_text(self.remoteUserTa_) : "";
  strncpy(cfg.remoteMqttUser, user, sizeof(cfg.remoteMqttUser) - 1);
  cfg.remoteMqttUser[sizeof(cfg.remoteMqttUser) - 1] = 0;
  const char* pass = self.remotePassTa_ ? lv_textarea_get_text(self.remotePassTa_) : "";
  strncpy(cfg.remoteMqttPass, pass, sizeof(cfg.remoteMqttPass) - 1);
  cfg.remoteMqttPass[sizeof(cfg.remoteMqttPass) - 1] = 0;
  cfg.save();
  evlog("SETTING remote mqtt %s:%u user=%s", cfg.remoteMqttHost, (unsigned)cfg.remoteMqttPort,
        cfg.remoteMqttUser);
  if (self.kb_ != nullptr) lv_obj_add_flag(self.kb_, LV_OBJ_FLAG_HIDDEN);
  if (self.remoteOverlay_ != nullptr) lv_obj_add_flag(self.remoteOverlay_, LV_OBJ_FLAG_HIDDEN);
  network().publishTelemetry();
}

void HaloUi::buildAlertOverlay() {
  // Full-screen alert lock: pushed from Home Assistant over MQTT
  // (alert/show). Sits on lv_layer_top above every page and overlay
  // until alert/release arrives. RAM-only -- a reboot clears it.
  alertOverlay_ = lv_obj_create(lv_layer_top());
  lv_obj_set_size(alertOverlay_, HALO_LCD_W, HALO_LCD_H);
  lv_obj_align(alertOverlay_, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(alertOverlay_, hex(0xFF0000), 0);
  lv_obj_set_style_bg_opa(alertOverlay_, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(alertOverlay_, 0, 0);
  lv_obj_set_style_pad_all(alertOverlay_, 24, 0);
  lv_obj_set_flex_flow(alertOverlay_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(alertOverlay_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_flag(alertOverlay_, LV_OBJ_FLAG_HIDDEN);
  alertTextLbl_ = text(alertOverlay_, "", &lv_font_montserrat_18, 0xFFFFFF);
  lv_obj_set_width(alertTextLbl_, lv_pct(100));
  lv_obj_set_style_text_align(alertTextLbl_, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(alertTextLbl_, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_line_space(alertTextLbl_, 6, 0);
  lv_obj_clear_flag(alertTextLbl_, LV_OBJ_FLAG_CLICKABLE);
}

void HaloUi::showAlert(const char* message) {
  if (message == nullptr || message[0] == 0) { releaseAlert(); return; }
  // Payload is either plain text (default style) or a flat JSON object:
  // {"m":"text","size":"s|m|l","bg":"#RRGGBB","fg":"#RRGGBB","hz":"0.5|1|2"}
  char text[192] = {};
  char sz[8] = "m", st[8] = "std", md[8] = "text", pt[12] = "tri", bg[16] = "#FF0000", fg[16] = "#FFFFFF", hz[8] = "1";
  auto grab = [](const char* body, const char* key, char* out, size_t n) {
    auto hex4 = [](const char* q) -> int {
      int v = 0;
      for (int i = 0; i < 4; i++) {
        char c = q[i];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return -1;
        v = (v << 4) | d;
      }
      return v;
    };
    char pat[24];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char* p = strstr(body, pat);
    if (!p) return;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\n') p++;
    if (*p != ':') return;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\n') p++;
    if (*p != '"') return;
    p++;
    size_t i = 0;
    while (*p && i + 1 < n) {
      if (*p == '"') break;
      unsigned cp = 0;
      if (*p == '\\' && p[1]) {
        char e = p[1];
        if (e == 'u') {
          int h = hex4(p + 2);
          if (h < 0) { p += 2; continue; }
          cp = (unsigned)h;
          p += 6;
          // surrogate pair
          if (cp >= 0xD800 && cp <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {
            int lo = hex4(p + 2);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
              cp = 0x10000u + ((cp - 0xD800u) << 10) + ((unsigned)lo - 0xDC00u);
              p += 6;
            }
          }
        } else {
          p += 2;
          char c = e;
          if (c == 'n') c = '\n';
          else if (c == 't') c = '\t';
          else if (c == 'r') c = '\r';
          cp = (unsigned char)c;
        }
      } else {
        cp = (unsigned char)*p++;
      }
      if (cp < 0x80) {
        out[i++] = (char)cp;
      } else if (cp < 0x800) {
        if (i + 1 >= n) break;
        out[i++] = (char)(0xC0 | (cp >> 6));
        out[i++] = (char)(0x80 | (cp & 0x3F));
      } else if (cp < 0x10000) {
        if (i + 2 >= n) break;
        out[i++] = (char)(0xE0 | (cp >> 12));
        out[i++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[i++] = (char)(0x80 | (cp & 0x3F));
      } else {
        if (i + 3 >= n) break;
        out[i++] = (char)(0xF0 | (cp >> 18));
        out[i++] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[i++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[i++] = (char)(0x80 | (cp & 0x3F));
      }
    }
    out[i] = 0;
  };
  if (message[0] == '{') {
    grab(message, "m", text, sizeof(text));
    grab(message, "size", sz, sizeof(sz));
    grab(message, "style", st, sizeof(st));
    grab(message, "mode", md, sizeof(md));
    grab(message, "pattern", pt, sizeof(pt));
    grab(message, "bg", bg, sizeof(bg));
    grab(message, "fg", fg, sizeof(fg));
    grab(message, "hz", hz, sizeof(hz));
  }
  bool lightOnly = md[0] == 'l';
  bool wantLed = lightOnly || md[0] == 'b';
  if (text[0] == 0 && message[0] != '{') strncpy(text, message, sizeof(text) - 1);
  auto parseHex = [](const char* s, uint32_t dflt) -> uint32_t {
    if (s[0] != '#' || strlen(s) < 7) return dflt;
    char* end = nullptr;
    uint32_t v = strtoul(s + 1, &end, 16);
    return (end && *end == 0) ? v : dflt;
  };
  alertBg_ = parseHex(bg, 0xFF0000);
  alertFg_ = parseHex(fg, 0xFFFFFF);
  float hzf = atof(hz);
  if (hzf < 0.2f) hzf = 1.0f;
  alertFlashMs_ = (uint16_t)(500.0f / hzf);
  strncpy(alertText_, text, sizeof(alertText_) - 1);
  alertText_[sizeof(alertText_) - 1] = 0;
  if (alertTextLbl_ != nullptr) {
    int si = sz[0] == 's' ? 0 : (sz[0] == 'l' ? 2 : 1);
    static const lv_font_t* const kFonts[4][3] = {
        {&alert_f_std14, &alert_f_std18, &alert_f_std28},
        {&alert_f_bold14, &alert_f_bold18, &alert_f_bold28},
        {&alert_f_serif14, &alert_f_serif18, &alert_f_serif28},
        {&alert_f_mono14, &alert_f_mono18, &alert_f_mono28},
    };
    int sti = strcmp(st, "bold") == 0 ? 1 : (strcmp(st, "serif") == 0 ? 2
              : (strcmp(st, "mono") == 0 ? 3 : 0));
    const lv_font_t* f = kFonts[sti][si];
    lv_obj_set_style_text_font(alertTextLbl_, f, 0);
    lv_obj_set_style_text_color(alertTextLbl_, hex(alertFg_), 0);
    lv_label_set_text(alertTextLbl_, alertText_);
  }
  // LED pattern templates: tri, police, fire, ambulance, rainbow,
  // solid, beacon (see the table in loop()).
  static const uint8_t kFirst[7][3] = {
      {255, 0, 0}, {255, 0, 0}, {255, 0, 0}, {255, 0, 0},
      {255, 0, 0}, {255, 0, 0}, {255, 140, 0}};
  alertPattern_ = strcmp(pt, "police") == 0 ? 1 : (strcmp(pt, "fire") == 0 ? 2
                 : (strcmp(pt, "ambulance") == 0 ? 3 : (strcmp(pt, "rainbow") == 0 ? 4
                 : (strcmp(pt, "solid") == 0 ? 5 : (strcmp(pt, "beacon") == 0 ? 6 : 0)))));
  uint32_t initBg = alertBg_;
  if (wantLed) {
    const uint8_t* c0 = kFirst[alertPattern_];
    initBg = ((uint32_t)c0[0] << 16) | ((uint32_t)c0[1] << 8) | c0[2];
  }
  alertOnScreen_ = !lightOnly;
  if (alertOnScreen_) {
    if (detailOverlay_ != nullptr) lv_obj_add_flag(detailOverlay_, LV_OBJ_FLAG_HIDDEN);
    if (reportOverlay_ != nullptr) lv_obj_add_flag(reportOverlay_, LV_OBJ_FLAG_HIDDEN);
    if (newsOverlay_ != nullptr) lv_obj_add_flag(newsOverlay_, LV_OBJ_FLAG_HIDDEN);
    if (trendOverlay_ != nullptr) lv_obj_add_flag(trendOverlay_, LV_OBJ_FLAG_HIDDEN);
    if (stockOverlay_ != nullptr) lv_obj_add_flag(stockOverlay_, LV_OBJ_FLAG_HIDDEN);
    if (infoOverlay_ != nullptr) lv_obj_add_flag(infoOverlay_, LV_OBJ_FLAG_HIDDEN);
    if (alertOverlay_ != nullptr) {
      lv_obj_set_style_bg_color(alertOverlay_, hex(initBg), 0);
      lv_obj_clear_flag(alertOverlay_, LV_OBJ_FLAG_HIDDEN);
      // Finish the screen flush first so the ring and screen change together.
      lv_refr_now(lv_disp_get_default());
    }
  } else if (alertOverlay_ != nullptr) {
    lv_obj_add_flag(alertOverlay_, LV_OBJ_FLAG_HIDDEN);
  }
  if (wantLed) {
    alertLedActive_ = true;
    alertLedPhase_ = 0;
    const uint8_t* kf = kFirst[alertPattern_];
    ring().setAlert(true, kf[0], kf[1], kf[2]);
  } else if (alertLedActive_) {
    ring().setAlert(false, 0, 0, 0);
    alertLedActive_ = false;
    ring().setPower(settings().ringOn);
  }
  alertLocked_ = true;
  alertFlashAt_ = millis();
  evlog("ALERT locked: %s%s", alertText_, lightOnly ? " (light only)" : "");
  network().publishAlert();
}

void HaloUi::releaseAlert() {
  if (!alertLocked_) return;
  alertLocked_ = false;
  alertOnScreen_ = false;
  if (alertOverlay_ != nullptr) lv_obj_add_flag(alertOverlay_, LV_OBJ_FLAG_HIDDEN);
  if (alertLedActive_) {
    ring().setAlert(false, 0, 0, 0);
    alertLedActive_ = false;
  }
  // Return the ring to its configured default: off unless the ring option
  // is enabled, in which case the normal air-quality colour resumes.
  ring().setPower(settings().ringOn);
  evlog("ALERT released");
  network().publishAlert();
}

void HaloUi::toggleSetting(ToggleId id) {
  Settings& cfg = settings();
  bool on = false;
  switch (id) {
    case TglNight: cfg.nightMode = !cfg.nightMode; on = cfg.nightMode; nightMode().refresh(); break;
    case TglRotation:
      cfg.pageRotation = !cfg.pageRotation;
      if (cfg.pageRotation && cfg.pageIntervalS == 0) cfg.pageIntervalS = 30;
      on = cfg.pageRotation;
      break;
    case TglClock: cfg.clock24h = !cfg.clock24h; on = cfg.clock24h; break;
    case TglAsc: cfg.co2Asc = !cfg.co2Asc; on = cfg.co2Asc; sensors().requestAsc(cfg.co2Asc); break;
    case TglBle: cfg.bleEnabled = !cfg.bleEnabled; on = cfg.bleEnabled; ble().apply(); break;
    case TglBleProxy: cfg.bleProxyEnabled = !cfg.bleProxyEnabled; on = cfg.bleProxyEnabled; ble().apply(); break;
    case TglBlink: cfg.startupBlink = !cfg.startupBlink; on = cfg.startupBlink; break;
    case TglHistory: cfg.historyEnabled = !cfg.historyEnabled; on = cfg.historyEnabled; break;
    default: return;
  }
  cfg.save();
  evlog("SETTING %d %s", (int)id, on ? "on" : "off");
  updateToggles();
  refreshBle();
  network().publishTelemetry();
}

void HaloUi::updateToggles() {
  const Settings& cfg = settings();
  const bool states[8] = {cfg.nightMode, cfg.pageRotation, cfg.clock24h,
                          cfg.co2Asc,     cfg.bleEnabled, cfg.startupBlink,
                          cfg.historyEnabled, cfg.bleProxyEnabled};
  for (int i = 0; i < 8; i++) {
    if (tglBtn_[i] == nullptr) continue;
    bool on = states[i];
    lv_label_set_text(tglLabel_[i], on ? "ON" : "OFF");
    lv_obj_set_style_bg_color(tglBtn_[i], hex(on ? kGood : 0x2C3544), 0);
    lv_obj_set_style_bg_opa(tglBtn_[i], LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(tglLabel_[i], hex(on ? 0x04140C : kText), 0);
  }
  if (cycleVal_ != nullptr) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%us", cfg.pageIntervalS);
    lv_label_set_text(cycleVal_, buf);
  }
  if (ringEffectVal_ != nullptr) lv_label_set_text(ringEffectVal_, ring().effectName());
  if (unitVal_ != nullptr) lv_label_set_text(unitVal_, cfg.tempUnitName());
  if (histIntVal_ != nullptr) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%us", cfg.historyIntervalS);
    lv_label_set_text(histIntVal_, buf);
  }
}

void HaloUi::stepCycle(int dir) {
  Settings& cfg = settings();
  int cur = (int)cfg.pageIntervalS;
  int v = dir > 0 ? ((cur / 10) + 1) * 10 : (cur <= 10 ? 0 : ((cur - 1) / 10) * 10);
  if (v < 0) v = 0;
  if (v > 300) v = 300;
  cfg.pageIntervalS = (uint16_t)v;
  cfg.pageRotation = v > 0;
  cfg.save();
  evlog("SETTING page cycle %us", v);
  updateToggles();
  network().publishTelemetry();
}

void HaloUi::setLocationFromDevice() {
  if (kb_ != nullptr) lv_obj_add_flag(kb_, LV_OBJ_FLAG_HIDDEN);
  if (locTa_ == nullptr) return;
  const char* query = lv_textarea_get_text(locTa_);
  if (query[0] == 0) return;
  float lat = 0, lon = 0;
  char label[48] = {};
  if (weather().geocode(query, lat, lon, label, sizeof(label))) {
    Settings& cfg = settings();
    cfg.nightLat = lat;
    cfg.nightLon = lon;
    strncpy(cfg.place, label, sizeof(cfg.place) - 1);
    cfg.place[sizeof(cfg.place) - 1] = 0;
    cfg.save();
    nightMode().refresh();
    weather().requestRefresh();
    evlog("LOCATION set to %s %.3f,%.3f", label, lat, lon);
    lv_textarea_set_placeholder_text(locTa_, label);
    lv_textarea_set_text(locTa_, "");
  } else {
    evlog("LOCATION not found: %s", query);
    lv_textarea_set_placeholder_text(locTa_, "not found - try again");
  }
}

void HaloUi::onToggleTap(lv_event_t* e) {
  if (touchDragged()) return;
  ui().toggleSetting((ToggleId)(intptr_t)lv_event_get_user_data(e));
}

void HaloUi::onLocSetTap(lv_event_t* e) {
  if (touchDragged()) return;
  ui().setLocationFromDevice();
}

void HaloUi::onCycleStep(lv_event_t* e) {
  if (touchDragged()) return;
  ui().stepCycle((int)(intptr_t)lv_event_get_user_data(e));
}

void HaloUi::onEffectStep(lv_event_t* e) {
  if (touchDragged()) return;
  static const char* names[] = {"None", "Pulse", "Rainbow", "Scan", "Twinkle", "Color Wipe"};
  int i = 0;
  while (i < 5 && strcmp(ring().effectName(), names[i]) != 0) i++;
  ring().setEffect(names[(i + (int)(intptr_t)lv_event_get_user_data(e) + 6) % 6]);
  ui().updateToggles();
  evlog("SETTING ring effect %s", ring().effectName());
  network().publishTelemetry();
}

void HaloUi::onUnitStep(lv_event_t* e) {
  if (touchDragged()) return;
  Settings& cfg = settings();
  int next = ((int)cfg.tempUnit + (int)(intptr_t)lv_event_get_user_data(e)) % 3;
  if (next < 0) next += 3;
  cfg.tempUnit = (TempUnit)next;
  cfg.save();
  ui().updateToggles();
  evlog("SETTING temp unit %s", cfg.tempUnitName());
  network().publishTelemetry();
}

void HaloUi::onHistStep(lv_event_t* e) {
  if (touchDragged()) return;
  Settings& cfg = settings();
  int v = (int)cfg.historyIntervalS + (int)(intptr_t)lv_event_get_user_data(e) * 30;
  if (v < 30) v = 30;
  if (v > 1800) v = 1800;
  cfg.historyIntervalS = (uint16_t)v;
  cfg.save();
  evlog("SETTING history interval %us", v);
  ui().updateToggles();
  network().publishTelemetry();
}

void HaloUi::onWeatherRefreshTap(lv_event_t* e) {
  if (touchDragged()) return;
  weather().requestRefresh();
  evlog("WEATHER manual refresh from device");
}

void HaloUi::onRebootHold(lv_event_t* e) {
  evlog("REBOOT requested from device (long press)");
  network().requestReboot();
}

void HaloUi::toggleRing() {
  ring().setPower(!ring().power());
  Settings& cfg = settings();
  cfg.ringOn = ring().power();
  cfg.save();
  evlog("RING %s saved", cfg.ringOn ? "on" : "off");
  // Repaint the pill immediately: refresh() only runs on a new sensor reading,
  // so without this the ON/OFF label lags a few seconds and taps look ignored.
  if (ringBtnLabel_ != nullptr) {
    bool on = ring().power();
    lv_label_set_text(ringBtnLabel_, on ? "ON" : "OFF");
    lv_obj_set_style_bg_color(ringBtn_, hex(on ? kGood : 0x2C3544), 0);
    lv_obj_set_style_bg_opa(ringBtn_, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(ringBtnLabel_, hex(on ? 0x04140C : kText), 0);
  }
}

void HaloUi::applyBrightness(int pct, bool persist) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  uint8_t level = (uint8_t)((pct * 255) / 100);
  backlight().setLevel(level);
  if (brightPct_ != nullptr) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%d%%", pct);
    lv_label_set_text(brightPct_, buf);
  }
  if (persist) {
    Settings& cfg = settings();
    cfg.backlight = level;
    cfg.save();
    evlog("BRIGHTNESS %d%% saved", pct);
  }
}

void HaloUi::applyRingBrightness(int pct, bool persist) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  uint8_t level = (uint8_t)((pct * 255) / 100);
  ring().setBrightness(level);
  if (ringBrightPct_ != nullptr) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%d%%", pct);
    lv_label_set_text(ringBrightPct_, buf);
  }
  if (persist) {
    Settings& cfg = settings();
    cfg.ringBrightness = level;
    cfg.save();
    evlog("RING BRIGHTNESS %d%% saved", pct);
  }
}


void HaloUi::onRingTap(lv_event_t* e) {
  if (touchDragged()) return;
  ui().toggleRing();
}

void HaloUi::onBrightChange(lv_event_t* e) {
  lv_obj_t* slider = lv_event_get_target(e);
  ui().applyBrightness((int)lv_slider_get_value(slider), false);
}

void HaloUi::onBrightRelease(lv_event_t* e) {
  lv_obj_t* slider = lv_event_get_target(e);
  ui().applyBrightness((int)lv_slider_get_value(slider), true);
}

void HaloUi::onRingBrightChange(lv_event_t* e) {
  lv_obj_t* slider = lv_event_get_target(e);
  ui().applyRingBrightness((int)lv_slider_get_value(slider), false);
}

void HaloUi::onRingBrightRelease(lv_event_t* e) {
  lv_obj_t* slider = lv_event_get_target(e);
  ui().applyRingBrightness((int)lv_slider_get_value(slider), true);
}

void HaloUi::onTaFocus(lv_event_t* e) {
  lv_obj_t* ta = lv_event_get_target(e);
  if (ui().kb_ == nullptr) {
    ui().kb_ = lv_keyboard_create(lv_layer_top());
    lv_obj_set_size(ui().kb_, HALO_LCD_W, 112);
    lv_obj_align(ui().kb_, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_event_cb(ui().kb_, HaloUi::onKbReady, LV_EVENT_READY, nullptr);
    lv_obj_add_flag(ui().kb_, LV_OBJ_FLAG_HIDDEN);
  }
  lv_keyboard_set_textarea(ui().kb_, ta);
  lv_obj_clear_flag(ui().kb_, LV_OBJ_FLAG_HIDDEN);
}

void HaloUi::onKbReady(lv_event_t* e) {
  if (ui().kb_ != nullptr) lv_obj_add_flag(ui().kb_, LV_OBJ_FLAG_HIDDEN);
}




void HaloUi::onWifiModeTap(lv_event_t* e) {
  if (touchDragged()) return;
  uint8_t m = (uint8_t)(intptr_t)lv_event_get_user_data(e);
  Settings& cfg = settings();
  cfg.wifiMode = m;
  cfg.save();
  evlog("SETTING wifi mode=%u", (unsigned)m);
  ui().refreshWifiStatus();
  network().applyWifiMode();
}

void HaloUi::onCustomOpen(lv_event_t* e) {
  if (touchDragged()) return;
  if (ui().custOverlay_ != nullptr) lv_obj_clear_flag(ui().custOverlay_, LV_OBJ_FLAG_HIDDEN);
}

void HaloUi::onCustomConnect(lv_event_t* e) {
  if (touchDragged()) return;
  HaloUi& self = ui();
  const char* ssid = self.custSsidTa_ != nullptr ? lv_textarea_get_text(self.custSsidTa_) : "";
  if (ssid == nullptr || ssid[0] == 0) {
    evlog("CUSTOM wifi: SSID empty, ignored");
    return;
  }
  Settings& cfg = settings();
  strncpy(cfg.wifiSsid4, ssid, sizeof(cfg.wifiSsid4) - 1);
  cfg.wifiSsid4[sizeof(cfg.wifiSsid4) - 1] = 0;
  const char* pass = self.custPassTa_ != nullptr ? lv_textarea_get_text(self.custPassTa_) : "";
  strncpy(cfg.wifiPass4, pass, sizeof(cfg.wifiPass4) - 1);
  cfg.wifiPass4[sizeof(cfg.wifiPass4) - 1] = 0;
  cfg.wifiMode = 4;
  cfg.save();
  evlog("SETTING custom wifi %s", ssid);
  if (self.kb_ != nullptr) lv_obj_add_flag(self.kb_, LV_OBJ_FLAG_HIDDEN);
  if (self.custOverlay_ != nullptr) lv_obj_add_flag(self.custOverlay_, LV_OBJ_FLAG_HIDDEN);
  network().applyWifiMode();
  self.refreshWifiStatus();
}

void HaloUi::onCustomBack(lv_event_t* e) {
  if (touchDragged()) return;
  HaloUi& self = ui();
  if (self.kb_ != nullptr) lv_obj_add_flag(self.kb_, LV_OBJ_FLAG_HIDDEN);
  if (self.custOverlay_ != nullptr) lv_obj_add_flag(self.custOverlay_, LV_OBJ_FLAG_HIDDEN);
}


void HaloUi::refreshClock(const UiStatus& status) {
  char buf[16];
  time_t now = time(nullptr);
  if (now < 1700000000) {
    snprintf(buf, sizeof(buf), "--:--");
  } else {
    struct tm local;
    localtime_r(&now, &local);
    if (status.clock24h) strftime(buf, sizeof(buf), "%H:%M", &local);
    else {
      int hour = local.tm_hour % 12;
      if (hour == 0) hour = 12;
      snprintf(buf, sizeof(buf), "%d:%02d%s", hour, local.tm_min, local.tm_hour >= 12 ? "PM" : "AM");
    }
  }
  for (int i = 0; i <= kPages + 2; i++) {
    if (timeLabel_[i] == nullptr) continue;
    // Guard the text write: an unconditional set reallocates and invalidates
    // every page's header once a second, forcing a redraw for a changed digit.
    if (strcmp(lv_label_get_text(timeLabel_[i]), buf) != 0) lv_label_set_text(timeLabel_[i], buf);
    lv_obj_set_style_img_recolor(wifiIcon_[i], hex(status.wifi ? kGood : kBad), 0);
    // MQTT keeps its original glyph pair; only the disconnected one is the red
    // tinted copy (same shape/alpha, red pixels).
    lv_img_set_src(mqttIcon_[i], status.mqtt ? &kMqttOnIcon : &kMqttOffRedIcon);
    if (bleIcon_[i] != nullptr) {
      lv_obj_set_style_img_recolor(bleIcon_[i], hex(status.bleProxyLive ? kBleBlue : kBad), 0);
    }
  }
  // Keep the Wi-Fi page's selection/status in step with MQTT-side changes.
  refreshWifiStatus();
}

void HaloUi::refresh(const UiStatus& status) {
  refreshBle();
  stockPage_.refresh();
  if (connSsid_ != nullptr) lv_label_set_text(connSsid_, settings().wifiSsid[0] ? settings().wifiSsid : "--");
  if (connIp_ != nullptr) lv_label_set_text(connIp_, status.ip[0] ? status.ip : "--");
  const Readings& r = *status.readings;
  if (r.aqiOk) {
    char buf[16];
    if (r.aqiEvac) snprintf(buf, sizeof(buf), "EVAC");
    else snprintf(buf, sizeof(buf), "%d", r.aqi);
    setReading(aqiValue_, buf);
    lv_label_set_text(aqiCat_, aqiCategory(r.aqi, r.aqiEvac));
    lv_color_t color = aqiColor(r.aqi, r.aqiEvac);
    lv_obj_set_style_text_color(aqiValue_, color, 0);
    lv_obj_set_style_text_color(aqiCat_, color, 0);
    lv_obj_set_style_bg_color(aqiRail_, color, 0);
  } else {
    setReading(aqiValue_, "--");
    lv_label_set_text(aqiCat_, r.senPresent ? "Warming up" : "SEN55 missing");
    lv_obj_set_style_text_color(aqiValue_, hex(kText), 0);
    lv_obj_set_style_text_color(aqiCat_, hex(kMuted), 0);
    lv_obj_set_style_bg_color(aqiRail_, hex(kMuted), 0);
  }

  lv_label_set_text(tempUnit_, unitSuffix(status.tempUnit));
  if (r.senOk) {
    char buf[16];
    lv_color_t temp = tempColor(r.senTempC);
    snprintf(buf, sizeof(buf), "%.1f", shownTemp(r.senTempC, status.tempUnit));
    setReading(tempValue_, buf);
    lv_obj_set_style_text_color(tempValue_, temp, 0);
    lv_obj_set_style_bg_color(tempRail_, temp, 0);
    lv_color_t hum = humColor(r.senHum);
    snprintf(buf, sizeof(buf), "%.0f", r.senHum);
    setReading(humValue_, buf);
    lv_obj_set_style_text_color(humValue_, hum, 0);
    lv_obj_set_style_bg_color(humRail_, hum, 0);
    const float pmValues[] = {r.pm1, r.pm25, r.pm4, r.pm10};
    const float pmGreen[] = {12, 12, 25, 54};
    const float pmYellow[] = {35, 35, 50, 154};
    const float pmOrange[] = {55, 55, 75, 254};
    for (int i = 0; i < 4; i++) {
      snprintf(buf, sizeof(buf), "%.1f", pmValues[i]);
      setReading(pmValue_[i], buf);
      lv_color_t pm = (i == 1 && r.aqiOk) ? aqiColor(r.aqi, r.aqiEvac)
                                          : upperBand(pmValues[i], pmGreen[i], pmYellow[i], pmOrange[i]);
      lv_obj_set_style_text_color(pmValue_[i], pm, 0);
      lv_obj_set_style_bg_color(pmRail_[i], pm, 0);
    }
    snprintf(buf, sizeof(buf), "%.0f", r.voc);
    setReading(vocValue_, buf);
    placeVoc(vocWord_, vocTag_, r.vocQuality);
    lv_color_t vocColor = upperBand(r.voc, 150, 250, 400);
    lv_obj_set_style_text_color(vocValue_, vocColor, 0);
    lv_obj_set_style_text_color(vocWord_, vocColor, 0);
    lv_obj_set_style_bg_color(vocRail_, vocColor, 0);
  } else {
    lv_obj_set_style_bg_color(tempRail_, hex(kMuted), 0);
    lv_obj_set_style_bg_color(humRail_, hex(kMuted), 0);
    lv_obj_set_style_bg_color(vocRail_, hex(kMuted), 0);
    for (int i = 0; i < 4; i++) lv_obj_set_style_bg_color(pmRail_[i], hex(kMuted), 0);
  }

  if (r.co2Ok) {
    char buf[16];
    lv_color_t co2 = upperBand(r.co2, 1200, 2000, 3000);
    snprintf(buf, sizeof(buf), "%.0f", r.co2);
    setReading(co2Value_, buf);
    lv_obj_set_style_text_color(co2Value_, co2, 0);
    lv_obj_set_style_bg_color(co2Rail_, co2, 0);
  } else {
    lv_obj_set_style_bg_color(co2Rail_, hex(kMuted), 0);
  }

  if (r.bmeOk) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%.0f", r.bmePressureHpa);
    setReading(pressureValue_, buf);
    lv_obj_set_style_text_color(pressureValue_, hex(kText), 0);
    lv_obj_set_style_bg_color(presRail_, hex(kText), 0);
  } else {
    setReading(pressureValue_, "--");
    lv_obj_set_style_text_color(pressureValue_, hex(kMuted), 0);
    lv_obj_set_style_bg_color(presRail_, hex(kMuted), 0);
  }

  const float gasValues[] = {r.co, r.no2, r.h2, r.ch4, r.ethanol, r.nh3, r.nox};
  const bool gasOk[] = {r.micsOk, r.micsOk, r.micsOk, r.micsOk, r.micsOk, r.micsOk, r.senOk};
  const float g1[] = {15, 0.03f, 0.4f, 2, 0.5f, 0.5f, 150};
  const float g2[] = {30, 0.06f, 1, 10, 1.5f, 1, 250};
  const float g3[] = {36, 0.1f, 2, -1, 3, 2, 400};
  for (int i = 0; i < 7; i++) {
    if (!gasOk[i] || (i == 6 && !r.noxOk)) {
      setReading(gasValue_[i], "--");
      lv_obj_set_style_text_color(gasValue_[i], hex(kMuted), 0);
      lv_obj_set_style_bg_color(gasPip_[i], hex(0x2C3544), 0);
      continue;
    }
    char buf[16];
    snprintf(buf, sizeof(buf), i == 6 ? "%.1f" : "%.2f", gasValues[i]);
    setReading(gasValue_[i], buf);
    lv_color_t color = upperBand(gasValues[i], g1[i], g2[i], g3[i]);
    lv_obj_set_style_text_color(gasValue_[i], color, 0);
    lv_obj_set_style_bg_color(gasPip_[i], color, 0);
  }

  char uptime[32];
  unsigned long sec = status.uptimeSec;
  unsigned long days = sec / 86400UL;
  unsigned long hours = (sec % 86400UL) / 3600UL;
  unsigned long mins = (sec % 3600UL) / 60UL;
  if (days) snprintf(uptime, sizeof(uptime), "%lud %luh %lum", days, hours, mins);
  else snprintf(uptime, sizeof(uptime), "%luh %lum", hours, mins);

  const char* mics = "missing";
  if (r.micsPresent && r.micsReady) mics = r.micsOk ? "live" : "calibrating";
  else if (r.micsPresent) mics = "warming";

  {
    char dbuf[768];
    int dn = 0;
    int rssi = status.wifi ? (int)WiFi.RSSI() : 0;
    const char* devName = settings().deviceName[0] ? settings().deviceName
                          : (status.hostname ? status.hostname : "--");
    lv_label_set_text(devName_, devName);
    char wifiLine[32];
    if (status.wifi) snprintf(wifiLine, sizeof(wifiLine), "%d dBm  ch%u", rssi, (unsigned)WiFi.channel());
    else strlcpy(wifiLine, "offline", sizeof(wifiLine));
    char ssidShort[18];
    if (status.wifi) {
      strlcpy(ssidShort, WiFi.SSID().c_str(), 15);
    } else {
      strlcpy(ssidShort, "--", sizeof(ssidShort));
    }
    char proxyLine[32];
    snprintf(proxyLine, sizeof(proxyLine), "%s (%d)",
             status.bleScan ? "scanning" : "off", status.bleFound);
    dn += snprintf(dbuf + dn, sizeof(dbuf) - dn,
                   "NETWORK\nWi-Fi  %s\nSSID   %s\nIP     %s\nMQTT   %s\nScan   %d found\n"
                   "RADIO\nBLE    %s\nProxy  %s\n"
                   "SYSTEM\nUptime %s\nHeap   %u KB free, %u min\n\n"
                   "SENSORS\nSCD40 %s   %s %s\nBME280 %s   MiCS %s",
                   wifiLine, ssidShort, status.ip ? status.ip : "--",
                   status.mqtt ? "connected" : (status.mqttConfigured ? "waiting" : "not set"), wifiNetCount_,
                   status.bleOn ? (status.bleAdv ? "advertising" : "on") : "off", proxyLine, uptime,
                   (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getMinFreeHeap() / 1024),
                   r.scdPresent ? "ok" : "missing", r.senName[0] ? r.senName : "SEN55",
                   r.senPresent ? "ok" : "missing", r.bmePresent ? "ok" : "missing", mics);
    lv_label_set_text(devBody_, dbuf);
  }
  if (ringBtnLabel_ != nullptr) {
    bool on = ring().power();
    lv_label_set_text(ringBtnLabel_, on ? "ON" : "OFF");
    lv_obj_set_style_bg_color(ringBtn_, hex(on ? kGood : 0x2C3544), 0);
    lv_obj_set_style_bg_opa(ringBtn_, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(ringBtnLabel_, hex(on ? 0x04140C : kText), 0);
  }
  if (brightSlider_ != nullptr && !lv_obj_has_state(brightSlider_, LV_STATE_PRESSED)) {
    int pct = (int)(((uint32_t)backlight().level() * 100) / 255);
    lv_slider_set_value(brightSlider_, pct, LV_ANIM_OFF);
    if (brightPct_ != nullptr) {
      char buf[8];
      snprintf(buf, sizeof(buf), "%d%%", pct);
      lv_label_set_text(brightPct_, buf);
    }
  }
  if (ringBrightSlider_ != nullptr && !lv_obj_has_state(ringBrightSlider_, LV_STATE_PRESSED)) {
    int pct = (int)(((uint32_t)ring().brightness() * 100) / 255);
    lv_slider_set_value(ringBrightSlider_, pct, LV_ANIM_OFF);
    if (ringBrightPct_ != nullptr) {
      char buf[8];
      snprintf(buf, sizeof(buf), "%d%%", pct);
      lv_label_set_text(ringBrightPct_, buf);
    }
  }
  if (portalStatus_ != nullptr) {
    const char* msg = "";
    uint32_t col = kMuted;
    if (status.portalState == 1) { msg = "online"; col = kGood; }
    else if (status.portalState == 2) { msg = "login ok"; col = kGood; }
    else if (status.portalState == 3) { msg = "login failed"; col = kBad; }
    lv_label_set_text(portalStatus_, msg);
    lv_obj_set_style_text_color(portalStatus_, hex(col), 0);
  }
  updateToggles();
  if (biasEdit_ >= 0) showBiasValue();
}

void HaloUi::updateUnitButtons() {
  const uint8_t unit = settings().tempUnit;
  const uint8_t ids[2] = {TEMP_F, TEMP_C};
  for (int i = 0; i < 2; i++) {
    if (unitBtn_[i] == nullptr) continue;
    bool on = unit == ids[i];
    lv_obj_set_style_bg_color(unitBtn_[i], hex(on ? kGood : 0x2C3544), 0);
    lv_obj_set_style_bg_opa(unitBtn_[i], LV_OPA_COVER, 0);
    lv_obj_t* mark = lv_obj_get_child(unitBtn_[i], 0);
    if (mark != nullptr) lv_obj_set_style_text_color(mark, hex(on ? 0x04140C : kText), 0);
  }
}

void HaloUi::setUnit(uint8_t unit) {
  Settings& cfg = settings();
  if (cfg.tempUnit == unit) return;
  cfg.tempUnit = unit;
  cfg.save();
  evlog("UNIT set to %s", unit == TEMP_C ? "C" : "F");
  updateUnitButtons();
  network().publishTelemetry();  // keeps the Home Assistant select in step
}

void HaloUi::onUnitTap(lv_event_t* e) {
  if (touchDragged()) return;
  ui().setUnit((uint8_t)(intptr_t)lv_event_get_user_data(e));
}

void HaloUi::watchTap(lv_obj_t* obj, int id) {
  lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(obj, HaloUi::onTileTap, LV_EVENT_LONG_PRESSED, (void*)(intptr_t)id);
  uint32_t count = lv_obj_get_child_cnt(obj);
  for (uint32_t i = 0; i < count; i++) lv_obj_clear_flag(lv_obj_get_child(obj, i), LV_OBJ_FLAG_CLICKABLE);
}

void HaloUi::watchTrend(lv_obj_t* obj, int metric) {
  lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(obj, HaloUi::onTrendTap, LV_EVENT_CLICKED, (void*)(intptr_t)metric);
  uint32_t count = lv_obj_get_child_cnt(obj);
  for (uint32_t i = 0; i < count; i++) lv_obj_clear_flag(lv_obj_get_child(obj, i), LV_OBJ_FLAG_CLICKABLE);
}

void HaloUi::onTrendTap(lv_event_t* e) {
  if (touchDragged()) return;
  ui().openTrend((int)(intptr_t)lv_event_get_user_data(e));
}

void HaloUi::onTileTap(lv_event_t* e) {
  if (touchDragged()) return;
  ui().openBias((int)(intptr_t)lv_event_get_user_data(e));
}

void HaloUi::onBiasStep(lv_event_t* e) {
  ui().stepBias((int)(intptr_t)lv_event_get_user_data(e));
}

void HaloUi::onBiasClose(lv_event_t* e) {
  if (lv_event_get_target(e) != lv_event_get_current_target(e)) return;
  ui().closeBias();
}

void HaloUi::closeBias() {
  if (biasEdit_ >= 0) evlog("BIAS close %d", biasEdit_);
  biasEdit_ = -1;
  if (biasShade_ != nullptr) lv_obj_add_flag(biasShade_, LV_OBJ_FLAG_HIDDEN);
}

void HaloUi::showBiasValue() {
  if (biasValue_ == nullptr || biasEdit_ < 0) return;
  const Settings& cfg = settings();
  char buf[24];
  if (biasEdit_ == 0) {
    float shown = cfg.tempUnit == TEMP_F ? cfg.tempBias * 9.0f / 5.0f : cfg.tempBias;
    snprintf(buf, sizeof(buf), "%+.1f %s", shown, unitSuffix(cfg.tempUnit));
  } else if (biasEdit_ == 1) {
    snprintf(buf, sizeof(buf), "%+.0f %%", cfg.humBias);
  } else if (biasEdit_ == 3 || biasEdit_ == 6) {
    snprintf(buf, sizeof(buf), "%+.2f", cfg.gasBias[biasEdit_ - 2]);
  } else {
    snprintf(buf, sizeof(buf), "%+.1f", cfg.gasBias[biasEdit_ - 2]);
  }
  lv_label_set_text(biasValue_, buf);
}

void HaloUi::openBias(int id) {
  if (id < 0 || id > 8) return;
  evlog("BIAS open %d", id);
  biasEdit_ = id;
  biasOpenMs_ = millis();
  if (biasShade_ == nullptr) {
    biasShade_ = lv_obj_create(lv_layer_top());
    lv_obj_set_size(biasShade_, HALO_LCD_W, HALO_LCD_H);
    lv_obj_set_style_bg_color(biasShade_, hex(0x000000), 0);
    lv_obj_set_style_bg_opa(biasShade_, LV_OPA_70, 0);
    lv_obj_set_style_border_width(biasShade_, 0, 0);
    lv_obj_set_style_pad_all(biasShade_, 0, 0);
    lv_obj_clear_flag(biasShade_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(biasShade_, onBiasClose, LV_EVENT_CLICKED, nullptr);

    lv_obj_t* panel = lv_obj_create(biasShade_);
    lv_obj_set_size(panel, 156, 150);
    lv_obj_align(panel, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(panel, hex(kCard), 0);
    lv_obj_set_style_border_width(panel, 0, 0);
    lv_obj_set_style_radius(panel, 16, 0);
    lv_obj_set_style_pad_all(panel, 8, 0);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    biasTitle_ = text(panel, "BIAS", &lv_font_montserrat_14, kMuted);
    biasValue_ = text(panel, "0", &lv_font_montserrat_28, kText);

    lv_obj_t* row = lv_obj_create(panel);
    lv_obj_set_size(row, 140, 44);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    const char* marks[] = {"-", "+"};
    const int dirs[] = {-1, 1};
    for (int i = 0; i < 2; i++) {
      lv_obj_t* btn = lv_obj_create(row);
      lv_obj_set_size(btn, 60, 40);
      lv_obj_set_style_bg_color(btn, hex(0x2C3544), 0);
      lv_obj_set_style_border_width(btn, 0, 0);
      lv_obj_set_style_radius(btn, 12, 0);
      lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_t* mark = text(btn, marks[i], &lv_font_montserrat_28, kText);
      lv_obj_center(mark);
      lv_obj_clear_flag(mark, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_add_event_cb(btn, onBiasStep, LV_EVENT_CLICKED, (void*)(intptr_t)dirs[i]);
    }
  }
  const char* titles[] = {"TEMP", "HUMIDITY", "CO", "NO2", "H2", "CH4", "ETHANOL", "NH3", "NOX"};
  lv_label_set_text(biasTitle_, titles[id]);
  showBiasValue();
  lv_obj_clear_flag(biasShade_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(biasShade_);
}

void HaloUi::stepBias(int dir) {
  Settings& cfg = settings();
  if (biasEdit_ == 0) {
    float step = cfg.tempUnit == TEMP_F ? 0.1f * 5.0f / 9.0f : 0.1f;
    cfg.tempBias = clampStep(cfg.tempBias + dir * step, -20.0f, 20.0f);
  } else if (biasEdit_ == 1) {
    cfg.humBias = clampStep(cfg.humBias + dir, -30.0f, 30.0f);
  } else if (biasEdit_ >= 2 && biasEdit_ <= 8) {
    float& bias = cfg.gasBias[biasEdit_ - 2];
    float step = (biasEdit_ == 3 || biasEdit_ == 6) ? 0.01f : 0.1f;
    bias = clampStep(bias + dir * step, -50.0f, 50.0f);
  } else {
    return;
  }
  cfg.save();
  sensors().syncBias();
  network().publishTelemetry();
  showBiasValue();
}

void HaloUi::loop(const UiStatus& status) {
  lastStatus_ = status;
  haveStatus_ = true;
  // A phantom press can long-press a row and open the offset editor, which
  // then blocks swiping. Close an editor that opened during that press.
  if (touchTakeStuck() && biasEdit_ >= 0 && millis() - biasOpenMs_ < 8000) {
    evlog("BIAS closed: opened by a phantom press");
    closeBias();
  }
  int swipe = touchTakeSwipe();
  if (alertLocked_) {
    // Shared tick: steps the ring LED through its chosen pattern and, when
    // the LED is active, paints the screen the SAME colour on the same
    // tick so screen and ring flash in sync. Text-only alerts pulse the
    // chosen colour <-> black.
    if (millis() - alertFlashAt_ >= alertFlashMs_) {
      alertFlashAt_ = millis();
      bool ledColSet = false;
      uint32_t ledCol = 0;
      uint8_t ledRGB[3] = {0, 0, 0};
      if (alertLedActive_) {
        static const uint8_t kPatterns[7][8][3] = {
            // 0 tri: red / white / blue
            {{255, 0, 0}, {255, 255, 255}, {0, 96, 255}},
            // 1 police: red / blue
            {{255, 0, 0}, {0, 64, 255}},
            // 2 fire: red / amber
            {{255, 0, 0}, {255, 120, 0}},
            // 3 ambulance: red / white
            {{255, 0, 0}, {255, 255, 255}},
            // 4 rainbow wheel
            {{255, 0, 0}, {255, 128, 0}, {255, 255, 0}, {0, 255, 0},
             {0, 200, 255}, {0, 80, 255}, {140, 0, 255}, {255, 0, 200}},
            // 5 solid red
            {{255, 0, 0}},
            // 6 beacon: amber / off
            {{255, 140, 0}, {0, 0, 0}},
        };
        static const uint8_t kCounts[7] = {3, 2, 2, 2, 8, 1, 2};
        uint8_t cnt = kCounts[alertPattern_ > 6 ? 0 : alertPattern_];
        alertLedPhase_ = (uint8_t)((alertLedPhase_ + 1) % cnt);
        const uint8_t* col = kPatterns[alertPattern_ > 6 ? 0 : alertPattern_][alertLedPhase_];
        ledCol = ((uint32_t)col[0] << 16) | ((uint32_t)col[1] << 8) | col[2];
        ledColSet = true;
        ledRGB[0] = col[0]; ledRGB[1] = col[1]; ledRGB[2] = col[2];
      }
      if (alertOnScreen_ && alertOverlay_ != nullptr) {
        if (ledColSet) {
          lv_obj_set_style_bg_color(alertOverlay_, hex(ledCol), 0);
          // Flush the new screen colour BEFORE changing the ring, so both
          // appear together instead of the ring leading by one refresh.
          lv_refr_now(lv_disp_get_default());
        } else {
          static bool phase = false;
          phase = !phase;
          lv_obj_set_style_bg_color(alertOverlay_, hex(phase ? 0x000000 : alertBg_), 0);
        }
      }
      if (ledColSet) ring().setAlert(true, ledRGB[0], ledRGB[1], ledRGB[2]);
    }
  }
  if (alertLocked_ && alertOnScreen_) {
    // Text alert owns the screen: ignore swipes, hold the page below.
  } else {
  auto overlayVisible = [](lv_obj_t* o) {
    return o != nullptr && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN);
  };
  if (overlayVisible(infoOverlay_)) {
    if (swipe != 0) { evlog("INFO swipe-out %d", swipe); hideInfo(); }
  } else if (overlayVisible(stockOverlay_)) {
    if (swipe != 0) { evlog("STOCK swipe-out %d", swipe); hideStockDetail(); }
  } else if (overlayVisible(trendOverlay_)) {
    if (swipe != 0) { evlog("TREND swipe-out %d", swipe); hideTrend(); }
  } else if (overlayVisible(newsOverlay_)) {
    if (swipe != 0) { evlog("NEWS swipe-out %d", swipe); hideNewsDetail(); }
  } else if (overlayVisible(reportOverlay_)) {
    if (swipe != 0) { evlog("REPORT swipe-out %d", swipe); hideReport(); }
  } else if (overlayVisible(detailOverlay_)) {
    if (swipe != 0) { evlog("DETAIL swipe-out %d", swipe); hideWeatherDetail(); }
  } else if (biasEdit_ < 0) {
    if (swipe > 0) nextPage();
    else if (swipe < 0) prevPage();
  }
  }
  if (status.readings == nullptr) return;
  uint32_t now = millis();
  weatherPage_.tickAnim(now, page_ == kWeatherPage);
  bool readingChanged = status.readings->updatedMs != lastReadingMs_;
  bool unitChanged = status.tempUnit != lastUnit_;
  bool linkChanged = status.wifi != lastWifi_ || status.mqtt != lastMqtt_;
  if (now - lastClockMs_ >= 1000 || linkChanged) {
    refreshClock(status);
    weatherPage_.refresh(status.tempUnit, status.clock24h, status.ip);
    quotePage_.refresh();
    newsPage_.refresh();
    lastClockMs_ = now;
    lastWifi_ = status.wifi;
    lastMqtt_ = status.mqtt;
  }
  if (readingChanged || unitChanged || linkChanged || lastReadingMs_ == 0) {
    refresh(status);
    lastReadingMs_ = status.readings->updatedMs == 0 ? 1 : status.readings->updatedMs;
    lastUnit_ = status.tempUnit;
  }

  const Settings& cfg = settings();
  uint32_t quiet = touchLastActivityMs();
  uint32_t intervalMs = (uint32_t)cfg.pageIntervalS * 1000UL;
  // Wi-Fi scanner: async scan triggered on entering the page (and every 25 s
  // while untouched), results cached and auto-paged 10 per screen at 5 s.
  if (wifiScanPending_) {
    int res = WiFi.scanComplete();
    if (res >= 0) {
      int n = res < kWifiMax ? res : kWifiMax;
      // Carry each BSSID's first-seen time across rescans.
      struct Old { char bssid[18]; uint32_t first; uint8_t histCount; uint8_t histHead; int8_t rssiHist[24]; };
      static Old* old = nullptr;
      if (old == nullptr) old = static_cast<Old*>(heap_caps_calloc(48, sizeof(Old), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
      int oldN = old ? (wifiNetCount_ < 48 ? wifiNetCount_ : 48) : 0;
      for (int i = 0; i < oldN; i++) {
        strlcpy(old[i].bssid, wifiNets_[i].bssid, sizeof(old[i].bssid));
        old[i].first = wifiNets_[i].firstEpoch;
        old[i].histCount = wifiNets_[i].histCount;
        old[i].histHead = wifiNets_[i].histHead;
        memcpy(old[i].rssiHist, wifiNets_[i].rssiHist, sizeof(old[i].rssiHist));
      }
      uint32_t nowEp = (uint32_t)time(nullptr);
      wifiNetCount_ = 0;
      for (int i = 0; i < n; i++) {
        String ssid = WiFi.SSID(i);
        WifiNet& w = wifiNets_[wifiNetCount_];
        w.ssid[0] = 0;
        w.hidden = true;
        size_t sl = strnlen(ssid.c_str(), sizeof(w.ssid) - 1);
        bool pr = sl > 0;
        for (size_t k = 0; k < sl; k++) {
          unsigned char ch = (unsigned char)ssid[k];
          if (ch < 0x20 || ch > 0x7E) { pr = false; break; }
        }
        if (pr) {
          memcpy(w.ssid, ssid.c_str(), sl);
          w.ssid[sl] = 0;
          w.hidden = false;
        }
        strlcpy(w.bssid, WiFi.BSSIDstr(i).c_str(), sizeof(w.bssid));
        w.rssi = WiFi.RSSI(i);
        w.ch = (uint8_t)WiFi.channel(i);
        w.enc = (uint8_t)WiFi.encryptionType(i);
        w.firstEpoch = nowEp;
        w.histCount = 0;
        w.histHead = 0;
        bool restored = false;
        for (int k = 0; k < oldN; k++) {
          if (strcmp(old[k].bssid, w.bssid) == 0) {
            if (old[k].first > 0) w.firstEpoch = old[k].first;
            w.histCount = old[k].histCount;
            w.histHead = old[k].histHead;
            memcpy(w.rssiHist, old[k].rssiHist, sizeof(w.rssiHist));
            restored = true;
            break;
          }
        }
        if (!restored) {
          for (int k = 0; k < wifiSavedCount_; k++) {
            if (strcmp(wifiSaved_[k].bssid, w.bssid) == 0) {
              if (wifiSaved_[k].firstEpoch > 0) w.firstEpoch = wifiSaved_[k].firstEpoch;
              w.histCount = wifiSaved_[k].count;
              w.histHead = wifiSaved_[k].head;
              memcpy(w.rssiHist, wifiSaved_[k].rssi, sizeof(w.rssiHist));
              break;
            }
          }
        }
        int rs = w.rssi;
        if (rs < -128) rs = -128;
        if (rs > 127) rs = 127;
        w.rssiHist[w.histHead] = (int8_t)rs;
        w.histHead = (uint8_t)((w.histHead + 1) % 24);
        if (w.histCount < 24) w.histCount++;
        wifiNetCount_++;
      }
      // sort strongest first
      for (int i = 1; i < wifiNetCount_; i++) {
        WifiNet key = wifiNets_[i];
        int j = i - 1;
        while (j >= 0 && wifiNets_[j].rssi < key.rssi) {
          wifiNets_[j + 1] = wifiNets_[j];
          j--;
        }
        wifiNets_[j + 1] = key;
      }
      WiFi.scanDelete();
      wifiScanPending_ = false;
      if (page_ == kWiFiPage) refreshWifiPage();
      publishWifiScan();
      evlog("WIFI scan %d networks", wifiNetCount_);
    } else if (res == WIFI_SCAN_FAILED) {
      wifiScanPending_ = false;
      WiFi.scanDelete();
    } else if (now - wifiScanAtMs_ > 15000UL) {
      // Async scan never completed (radio busy / disconnected): cancel it so
      // the Wi-Fi page doesn't stay stuck on "Scanning..." forever.
      WiFi.scanDelete();
      wifiScanPending_ = false;
      evlog("WIFI scan timeout");
      if (page_ == kWiFiPage) refreshWifiPage();
    }
  }
  if (page_ == kWiFiPage) {
    if (wifiLastPage_ != kWiFiPage) {
      wifiLastPage_ = kWiFiPage;
      wifiPage_ = 0;
      wifiPageAtMs_ = now;
      refreshWifiPage();
      if (!wifiScanPending_ && network().wifiRadioOn()) {
        WiFi.scanNetworks(true, true);
        wifiScanPending_ = true;
        wifiScanAtMs_ = now;
        refreshWifiPage();
      }
    } else {
      int pages = wifiNetCount_ > 0 ? (wifiNetCount_ + kWifiRows - 1) / kWifiRows : 1;
      if ((now - wifiScanAtMs_) >= 60000 && (now - quiet) >= 5000 && !wifiScanPending_ && network().wifiRadioOn()) {
        WiFi.scanNetworks(true, true);
        wifiScanPending_ = true;
        wifiScanAtMs_ = now;
        refreshWifiPage();
      }
      if (pages > 1 && (now - wifiPageAtMs_) >= 10000 && (now - quiet) >= 10000) {
        wifiPage_ = (wifiPage_ + 1) % pages;
        wifiPageAtMs_ = now;
        evlog("WIFI list page %d/%d", wifiPage_ + 1, pages);
        refreshWifiPage();
      }
    }
  } else {
    wifiLastPage_ = -1;
  }
  if (!wifiHistLoaded_ && time(nullptr) >= 1700000000) loadWifiHist();
  if (lastWifiSaveMs_ == 0) lastWifiSaveMs_ = now - 540000UL;  // first save ~1 min after boot
  if (wifiHistLoaded_ && wifiNetCount_ > 0 && (now - lastWifiSaveMs_) >= 600000UL) {
    lastWifiSaveMs_ = now;
    saveWifiHist();
  }
  // Wi-Fi scanning is on-demand only (when the Wi-Fi page is open). The old
  // 5-minute background poll was removed: active scans hop off-channel and
  // stall the main loop 2-6 s every cycle, and could wedge the radio.
  // Bluetooth list auto-pages through the up-to-32 devices: 10 per screen,
  // advancing every 5 s while the page is left untouched; any touch freezes it.
  if (page_ == kBlePage) {
    if (bleLastPage_ != kBlePage) {
      bleLastPage_ = kBlePage;
      blePage_ = 0;
      blePageAtMs_ = now;
      refreshBle();
    } else {
      int count = ble().discoveredCount();
      int pages = count > 0 ? (count + kBleRows - 1) / kBleRows : 1;
      if (pages > 1 && (now - blePageAtMs_) >= 10000 && (now - quiet) >= 10000) {
        blePage_ = (blePage_ + 1) % pages;
        blePageAtMs_ = now;
        evlog("BLE list page %d/%d", blePage_ + 1, pages);
        refreshBle();
      }
    }
  } else {
    bleLastPage_ = -1;
  }
  if (alertLocked_ && alertOnScreen_) {
    // Hold the current page; the alert overlay covers it anyway.
  } else if (!cfg.pageRotation || cfg.pageIntervalS == 0) {
    if (!heldMain_) {
      if (page_ != kAirPage) showPage(kAirPage, "hold-main");
      heldMain_ = true;
    }
  } else {
    heldMain_ = false;
    if ((now - quiet) > intervalMs && (now - lastAutoMs_) > intervalMs) swapDataPages();
  }
  lv_timer_handler();
}
