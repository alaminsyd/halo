#pragma once

#include <stdint.h>

#include <lvgl.h>

#include "readings.h"
#include "weather_page.h"
#include "news_page.h"
#include "stock_page.h"

struct UiStatus {
  const Readings* readings;
  bool wifi;
  bool mqtt;
  bool mqttConfigured;
  bool bleOn;
  bool bleAdv;
  bool bleScan;
  int bleFound;
  bool bleProxyLive;  // advertising + scanning + MQTT up: proxy pipeline live
  int portalState;  // 0 idle, 1 online, 2 login ok, 3 login failed
  bool clock24h;
  uint8_t tempUnit;
  const char* ip;
  const char* hostname;
  uint32_t uptimeSec;
};

class HaloUi {
 public:
  void begin();
  void loop(const UiStatus& status);
  void nextPage();
  void prevPage();
  void showAlert(const char* message);
  void releaseAlert();
  bool alertLocked() const { return alertLocked_; }
  const char* alertText() const { return alertText_; }

 private:
  void buildMenu(lv_obj_t* tile, int slot);
  void buildStock(lv_obj_t* tile);
  void buildWeather(lv_obj_t* tile);
  void buildNews(lv_obj_t* tile);
  void buildQuote(lv_obj_t* tile);
  void buildDetailOverlay();
  void hideWeatherDetail();
  void buildReportOverlay();
  void hideReport();
  void openWeatherReport(int day);
  void openWeatherDetail(int day);
  void buildAir(lv_obj_t* tile);
  void buildGases(lv_obj_t* tile);
  void buildDevice(lv_obj_t* tile);
  void buildBle(lv_obj_t* tile);
  void refreshBle();
  void buildSettings(lv_obj_t* tile);
  void buildSettings2(lv_obj_t* tile);
  void buildSettings5(lv_obj_t* tile);
  void buildCustomOverlay();  // CUSTOM NETWORK subpage: overlay, not a tile
  void buildRemoteOverlay();  // REMOTE MQTT SERVER settings: overlay
  void buildAlertOverlay();   // full-screen red alert lock overlay
  void refreshWifiStatus();
  void refresh(const UiStatus& status);
  void refreshClock(const UiStatus& status);
  void updateDots();
  void showPage(int page, const char* why = "?");
  void swapDataPages();
  void openBias(int id);
  void closeBias();
  void stepBias(int dir);
  void showBiasValue();
  void watchTap(lv_obj_t* obj, int id);
  void setUnit(uint8_t unit);
  void updateUnitButtons();
  enum ToggleId : uint8_t { TglNight = 0, TglRotation, TglClock, TglAsc, TglBle, TglBlink, TglHistory, TglBleProxy };
  void toggleSetting(ToggleId id);
  void updateToggles();
  void stepCycle(int dir);
  void setLocationFromDevice();
  void toggleRing();
  void applyBrightness(int pct, bool persist);
  void applyRingBrightness(int pct);
  static void onUnitTap(lv_event_t* e);
  static void onRingTap(lv_event_t* e);
  static void onBrightChange(lv_event_t* e);
  static void onBrightRelease(lv_event_t* e);
  static void onRingBrightChange(lv_event_t* e);
  static void onTaFocus(lv_event_t* e);
  static void onKbReady(lv_event_t* e);
  static void onWifiModeTap(lv_event_t* e);
  static void onCustomOpen(lv_event_t* e);
  static void onCustomConnect(lv_event_t* e);
  static void onCustomBack(lv_event_t* e);
  static void onRemoteOpen(lv_event_t* e);
  static void onRemoteBack(lv_event_t* e);
  static void onRemoteSave(lv_event_t* e);
  static void onToggleTap(lv_event_t* e);
  static void onLocSetTap(lv_event_t* e);
  static void onCycleStep(lv_event_t* e);
  static void onEffectStep(lv_event_t* e);
  static void onUnitStep(lv_event_t* e);
  static void onHistStep(lv_event_t* e);
  static void onWeatherRefreshTap(lv_event_t* e);
  static void onRebootHold(lv_event_t* e);
  static void onTileTap(lv_event_t* e);
  static void onBiasStep(lv_event_t* e);
  static void onBiasClose(lv_event_t* e);

  lv_obj_t* tv_ = nullptr;
  UiStatus lastStatus_{};
  bool haveStatus_ = false;
  // Page order, left to right. Air stays the home page.
  static constexpr int kPages = 11;
  static constexpr int kNewsPage = 0;
  static constexpr int kQuotePage = 1;
  static constexpr int kStockPage = 2;
  static constexpr int kWeatherPage = 3;
  static constexpr int kAirPage = 4;
  static constexpr int kGasPage = 5;
  static constexpr int kDevicePage = 6;
  static constexpr int kBlePage = 7;
  static constexpr int kSettingsPage = 8;
  static constexpr int kSettings2Page = 9;
  static constexpr int kSettings5Page = 10;
  static constexpr int kOverlaySlot = 11;  // detail overlay header icons
  static constexpr int kReportSlot = 12;   // written-report overlay header icons
  lv_obj_t* tiles_[kPages] = {};
  lv_obj_t* dots_[kPages] = {};
  StockPage stockPage_;
  WeatherPage weatherPage_;
  QuotePage quotePage_;
  NewsPage newsPage_;
  uint32_t biasOpenMs_ = 0;
  int page_ = kAirPage;
  uint32_t lastClockMs_ = 0;
  uint32_t lastReadingMs_ = 0;
  uint32_t lastAutoMs_ = 0;
  bool heldMain_ = false;
  bool lastWifi_ = false;
  bool lastMqtt_ = false;
  uint8_t lastUnit_ = 255;

  lv_obj_t* timeLabel_[kPages + 3] = {};
  lv_obj_t* wifiIcon_[kPages + 3] = {};
  lv_obj_t* mqttIcon_[kPages + 3] = {};
  lv_obj_t* bleIcon_[kPages + 3] = {};
  lv_obj_t* detailOverlay_ = nullptr;
  lv_obj_t* reportOverlay_ = nullptr;

  lv_obj_t* aqiValue_ = nullptr;
  lv_obj_t* aqiCat_ = nullptr;
  lv_obj_t* aqiRail_ = nullptr;
  lv_obj_t* tempRail_ = nullptr;
  lv_obj_t* humRail_ = nullptr;
  lv_obj_t* presRail_ = nullptr;
  lv_obj_t* co2Rail_ = nullptr;
  lv_obj_t* pmRail_[4] = {};
  lv_obj_t* vocRail_ = nullptr;
  lv_obj_t* tempValue_ = nullptr;
  lv_obj_t* tempUnit_ = nullptr;
  lv_obj_t* humValue_ = nullptr;
  lv_obj_t* pressureValue_ = nullptr;
  lv_obj_t* co2Value_ = nullptr;
  lv_obj_t* pmValue_[4] = {};
  lv_obj_t* vocValue_ = nullptr;
  lv_obj_t* vocWord_ = nullptr;
  lv_obj_t* vocTag_ = nullptr;
  lv_obj_t* gasValue_[7] = {};
  lv_obj_t* gasPip_[7] = {};
  lv_obj_t* devBody_ = nullptr;
  lv_obj_t* unitBtn_[2] = {};  // [0] = F, [1] = C
  lv_obj_t* ringBtn_ = nullptr;
  lv_obj_t* ringBtnLabel_ = nullptr;
  lv_obj_t* brightSlider_ = nullptr;
  lv_obj_t* brightPct_ = nullptr;
  lv_obj_t* ringBrightSlider_ = nullptr;
  lv_obj_t* ringBrightPct_ = nullptr;
  lv_obj_t* ringEffectVal_ = nullptr;
  lv_obj_t* unitVal_ = nullptr;
  lv_obj_t* histIntVal_ = nullptr;
  struct BleRow { lv_obj_t* box = nullptr; lv_obj_t* name = nullptr; lv_obj_t* mac = nullptr; lv_obj_t* rssi = nullptr; };
  static constexpr int kBleRows = 10;
  BleRow bleRows_[kBleRows];
  lv_obj_t* bleStatus_ = nullptr;
  lv_obj_t* bleEmpty_ = nullptr;
  lv_obj_t* connSsid_ = nullptr;
  lv_obj_t* connIp_ = nullptr;
  lv_obj_t* wifiModeLbl_ = nullptr;
  lv_obj_t* custOverlay_ = nullptr;
  lv_obj_t* remoteOverlay_ = nullptr;
  uint32_t alertBg_ = 0xFF0000;
  uint32_t alertFg_ = 0xFFFFFF;
  uint16_t alertFlashMs_ = 500;
  lv_obj_t* alertOverlay_ = nullptr;
  lv_obj_t* alertTextLbl_ = nullptr;
  bool alertLocked_ = false;
  bool alertOnScreen_ = false;      // text/both show the overlay; light-only does not
  bool alertLedActive_ = false;
  bool alertRingWasOn_ = false;
  uint8_t alertLedPhase_ = 0;
  uint32_t alertFlashAt_ = 0;
  char alertText_[256] = {};
  lv_obj_t* remoteHostTa_ = nullptr;
  lv_obj_t* remotePortTa_ = nullptr;
  lv_obj_t* remoteUserTa_ = nullptr;
  lv_obj_t* remotePassTa_ = nullptr;
  lv_obj_t* wifiStatusLbl_ = nullptr;
  lv_obj_t* wifiPills_[5] = {};
  lv_obj_t* wifiPillLbl_[5] = {};
  lv_obj_t* custSsidTa_ = nullptr;
  lv_obj_t* custPassTa_ = nullptr;
  lv_obj_t* portalStatus_ = nullptr;
  lv_obj_t* kb_ = nullptr;
  lv_obj_t* tglBtn_[8] = {};
  lv_obj_t* tglLabel_[8] = {};
  lv_obj_t* locTa_ = nullptr;
  lv_obj_t* locStatus_ = nullptr;
  lv_obj_t* cycleVal_ = nullptr;
  lv_obj_t* biasShade_ = nullptr;
  lv_obj_t* biasTitle_ = nullptr;
  lv_obj_t* biasValue_ = nullptr;
  int biasEdit_ = -1;
};

HaloUi& ui();
