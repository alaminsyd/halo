#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <time.h>

#include "aqi.h"
#include "backlight.h"
#include "board_pins.h"
#include "ble_hub.h"
#include "display_port.h"
#include "event_log.h"
#include "halo_ui.h"
#include "halo_version.h"
#include "network_service.h"
#include "night_mode.h"
#include "pmu.h"
#include "ring_light.h"
#include "sensor_hub.h"
#include "trend_history.h"
#include "settings.h"
#include "touch_in.h"
#include "weather_service.h"
#include "news_service.h"

namespace {
uint32_t bootDownAt = 0;
uint32_t lastLoopMs = 0;
int lastWifi = -1;
int lastMqtt = -1;
volatile uint32_t g_loopBeatMs = 0;

// Hang watchdog: the main loop can block forever (seen 2026-12-21: all three
// LAN units froze together, MQTT keepalive expired, no WDT reset). A stalled
// loop leaves no log line, so a second task logs the stage and restarts.
// The RTC ring survives a software reset, so the HANG line is readable after.
void loopDogTask(void*) {
  uint32_t heldSecs = 0;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    if (evlogWatchdogHeld()) heldSecs++;
    else heldSecs = 0;
    uint32_t beat = g_loopBeatMs;
    if (beat == 0) continue;
    uint32_t stalled = millis() - beat;
    // A held op (TLS connect ≤120 s, OTA download) may stall the loop without
    // being a hang; only give up holding after 10 minutes.
    if (stalled > 180000UL && (!evlogWatchdogHeld() || heldSecs > 600)) {
      evlog("HANG loop stalled %lums stage=%u heap=%u min=%u intmax=%u mqtt=%d wifi=%d up=%lu",
            (unsigned long)stalled, (unsigned)ring().stage(), (unsigned)ESP.getFreeHeap(),
            (unsigned)ESP.getMinFreeHeap(),
            (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
            (int)network().mqttConnected(), (int)network().wifiConnected(),
            (unsigned long)(millis() / 1000UL));
      evlogSaveNow();
      vTaskDelay(pdMS_TO_TICKS(500));
      ESP.restart();
    }
  }
}

// Any loop stage that blocks this long is worth a line in the event log.
void noteStage(const char* name, uint32_t startUs) {
  uint32_t us = micros() - startUs;
  if (us >= 1000000UL) evlog("STALL %s %lums", name, (unsigned long)(us / 1000UL));
}
bool bootHoldFired = false;
}

void setup() {
  Serial.begin(115200);
  delay(250);
  evlogBegin();
  setCpuFrequencyMhz(240);
  Serial.printf("\n%s %s\n", HALO_FW_NAME, HALO_FW_VERSION);

  settings().load();
  backlight().begin();
  // A screen left at 0 (off) must not boot dark after a restart/power cycle:
  // bring it up at the 15% night floor. Any non-zero saved value is kept.
  if (settings().backlight == 0) {
    settings().backlight = 38;
    settings().save();
  }
  backlight().setLevel(settings().backlight);
  ring().begin();
  ring().setPower(settings().ringOn);
  if (settings().ringBrightness) ring().setBrightness(settings().ringBrightness);
  displayBegin();
  touchBegin();
  pmuBegin();
  ui().begin();
  displayPump();
  sensors().begin();
  // BLE before Wi-Fi: the BT controller aborts in coex_core_enable when it
  // is enabled after Wi-Fi is already up.
  ble().begin();
  network().begin();
  weather().begin();
  newsSvc().begin();
  pinMode(PIN_BOOT, INPUT_PULLUP);
  displayPump();
  xTaskCreatePinnedToCore(loopDogTask, "loopdog", 2048, nullptr, 1, nullptr, 0);
}

void loop() {
  uint32_t loopNow = millis();
  g_loopBeatMs = loopNow;
  ring().markStage(0, 0);
  if (lastLoopMs != 0 && loopNow - lastLoopMs >= 1500) evlog("LOOPGAP %lums", (unsigned long)(loopNow - lastLoopMs));
  lastLoopMs = loopNow;
  backlight().refresh();
  uint32_t mark = micros();
  network().loop();
  noteStage("net", mark);
  ring().markStage(1, micros() - mark);
  mark = micros();
  sensors().poll(network().mqttConnected());
  trend().sample(sensors().latest(), (uint32_t)time(nullptr));
  noteStage("sensor", mark);
  ring().markStage(2, micros() - mark);
  ring().loop(settings().startupBlink, network().mqttConnected(), network().wifiConnected());
  nightMode().loop();
  pmuLoop();
  const Readings& air = sensors().latest();
  uint8_t airR = 0;
  uint8_t airG = 0;
  uint8_t airB = 0;
  if (haloRingColor(air.aqiOk, air.aqi, air.aqiEvac, air.co2Ok, air.co2, airR, airG, airB)) {
    ring().showAir(airR, airG, airB);
  }

  bool bootDown = digitalRead(PIN_BOOT) == LOW;
  if (bootDown) {
    if (bootDownAt == 0) bootDownAt = millis();
    if (!bootHoldFired && millis() - bootDownAt >= 5000) {
      bootHoldFired = true;
      Serial.println("BOOT held, clearing Wi-Fi");
      network().forgetWifi();
    }
  } else {
    bootDownAt = 0;
    bootHoldFired = false;
  }

  UiStatus status;
  status.readings = &sensors().latest();
  status.wifi = network().wifiConnected();
  status.mqtt = network().mqttConnected();
  status.mqttConfigured = network().mqttConfigured();
  status.bleOn = settings().bleEnabled;
  status.bleAdv = ble().advertising();
  status.bleScan = ble().scanning();
  status.bleFound = ble().discoveredCount();
  status.bleProxyLive = settings().bleEnabled && ble().advertising() && ble().scanning() &&
                        network().mqttConnected();
  status.clock24h = settings().clock24h;
  status.tempUnit = settings().tempUnit;
  status.ip = network().ip();
  status.hostname = network().hostname();
  status.uptimeSec = millis() / 1000UL;
  status.portalState = network().portalState();
  mark = micros();
  ui().loop(status);
  noteStage("ui", mark);
  ring().markStage(3, micros() - mark);
  mark = micros();
  ble().poll();
  noteStage("ble", mark);
  if ((int)status.wifi != lastWifi || (int)status.mqtt != lastMqtt) {
    evlog("LINK wifi=%d mqtt=%d rssi=%d", status.wifi, status.mqtt, status.wifi ? WiFi.RSSI() : 0);
    lastWifi = status.wifi;
    lastMqtt = status.mqtt;
  }
  evlogTick();

  if (network().takeReboot()) {
    evlog("RESTART requested by portal or update");
    Serial.println("Restarting");
    delay(250);
    ESP.restart();
  }
}
