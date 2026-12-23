#include "settings.h"

#include <Preferences.h>
#include <math.h>
#include <string.h>

namespace {
Settings g_settings;
Preferences g_prefs;

void copyStr(char* dst, size_t n, const char* src) {
  if (n == 0) return;
  if (src == nullptr) {
    dst[0] = 0;
    return;
  }
  strncpy(dst, src, n - 1);
  dst[n - 1] = 0;
}
}  // namespace

Settings& settings() { return g_settings; }

void Settings::defaults() {
  memset(this, 0, sizeof(*this));
  mqttPort = 1883;
  copyStr(mqttHost, sizeof(mqttHost), "192.168.1.207");
  remoteMqttPort = 8883;
  copyStr(tz, sizeof(tz), "PST8PDT,M3.2.0,M11.1.0");
  tempUnit = TEMP_F;
  clock24h = false;
  sen55TempOffset = 6.0f;
  sen55HumOffset = 0.0f;
  no2Offset = 0.0f;
  co2Asc = false;
  startupBlink = true;
  ringOn = false;
  ringBrightness = 255;
  batteryFitted = false;
  backlight = 255;
  historyEnabled = true;
  historyIntervalS = 60;
  historyDays = 3.0f;
  pageRotation = false;
  pageIntervalS = 30;
  nightMode = false;
  nightLat = NAN;
  nightLon = NAN;
  place[0] = 0;
  nightStartMin = 0xFFFF;
  nightEndMin = 0xFFFF;
  bleEnabled = true;
  bleProxyEnabled = true;
  copyStr(bleProxyMacs, sizeof(bleProxyMacs), "A4:C1:38:B0:EB:10");
  portalUser[0] = 0;
  portalPass[0] = 0;
  wifiSsid3[0] = 0;
  wifiPass3[0] = 0;
  wifiMode = 0;
}

const char* Settings::tempUnitName() const {
  if (tempUnit == TEMP_C) return "Celsius";
  if (tempUnit == TEMP_K) return "Kelvin";
  return "Fahrenheit";
}

void Settings::setTempUnitName(const char* name) {
  if (name == nullptr) return;
  if (strcmp(name, "Celsius") == 0) tempUnit = TEMP_C;
  else if (strcmp(name, "Kelvin") == 0) tempUnit = TEMP_K;
  else if (strcmp(name, "Fahrenheit") == 0) tempUnit = TEMP_F;
}

void Settings::load() {
  defaults();
  if (!g_prefs.begin("halo", true)) return;
  g_prefs.getString("dname", deviceName, sizeof(deviceName));
  g_prefs.getString("ssid", wifiSsid, sizeof(wifiSsid));
  g_prefs.getString("pass", wifiPass, sizeof(wifiPass));
  g_prefs.getString("ssid2", wifiSsid2, sizeof(wifiSsid2));
  g_prefs.getString("pass2", wifiPass2, sizeof(wifiPass2));
  g_prefs.getString("ssid3", wifiSsid3, sizeof(wifiSsid3));
  g_prefs.getString("pass3", wifiPass3, sizeof(wifiPass3));
  g_prefs.getString("ssid4", wifiSsid4, sizeof(wifiSsid4));
  g_prefs.getString("pass4", wifiPass4, sizeof(wifiPass4));
  wifiMode = g_prefs.getUChar("wmode", wifiMode);
  g_prefs.getString("mhost", mqttHost, sizeof(mqttHost));
  mqttPort = g_prefs.getUShort("mport", mqttPort);
  g_prefs.getString("muser", mqttUser, sizeof(mqttUser));
  g_prefs.getString("mpass", mqttPass, sizeof(mqttPass));
  g_prefs.getString("rhost", remoteMqttHost, sizeof(remoteMqttHost));
  remoteMqttPort = g_prefs.getUShort("rport", remoteMqttPort);
  g_prefs.getString("ruser", remoteMqttUser, sizeof(remoteMqttUser));
  g_prefs.getString("rpass", remoteMqttPass, sizeof(remoteMqttPass));
  g_prefs.getString("tz", tz, sizeof(tz));
  tempUnit = g_prefs.getUChar("unit", tempUnit);
  clock24h = g_prefs.getBool("clk24", clock24h);
  sen55TempOffset = g_prefs.getFloat("tOff", sen55TempOffset);
  sen55HumOffset = g_prefs.getFloat("hOff", sen55HumOffset);
  no2Offset = g_prefs.getFloat("nOff", no2Offset);
  tempBias = g_prefs.getFloat("tBias", tempBias);
  humBias = g_prefs.getFloat("hBias", humBias);
  gasBias[0] = g_prefs.getFloat("gb0", gasBias[0]);
  gasBias[1] = g_prefs.getFloat("gb1", gasBias[1]);
  gasBias[2] = g_prefs.getFloat("gb2", gasBias[2]);
  gasBias[3] = g_prefs.getFloat("gb3", gasBias[3]);
  gasBias[4] = g_prefs.getFloat("gb4", gasBias[4]);
  gasBias[5] = g_prefs.getFloat("gb5", gasBias[5]);
  gasBias[6] = g_prefs.getFloat("gb6", gasBias[6]);
  co2Asc = g_prefs.getBool("asc", co2Asc);
  startupBlink = g_prefs.getBool("blink", startupBlink);
  ringOn = g_prefs.getBool("ring", ringOn);
  ringBrightness = g_prefs.getUChar("rbright", ringBrightness);
  batteryFitted = g_prefs.getBool("bat", batteryFitted);
  backlight = g_prefs.getUChar("bl", backlight);
  historyEnabled = g_prefs.getBool("hist", historyEnabled);
  historyIntervalS = g_prefs.getUShort("hint", historyIntervalS);
  historyDays = g_prefs.getFloat("hdays", historyDays);
  pageRotation = g_prefs.getBool("prot", pageRotation);
  pageIntervalS = g_prefs.getUShort("pint", pageIntervalS);
  nightMode = g_prefs.getBool("night", nightMode);
  nightLat = g_prefs.getFloat("nLat", nightLat);
  nightLon = g_prefs.getFloat("nLon", nightLon);
  g_prefs.getString("wplace", place, sizeof(place));
  nightStartMin = g_prefs.getUShort("nStart", nightStartMin);
  nightEndMin = g_prefs.getUShort("nEnd", nightEndMin);
  bleEnabled = g_prefs.getBool("ble", bleEnabled);
  bleProxyEnabled = g_prefs.getBool("bprox", bleProxyEnabled);
  g_prefs.getString("bmac", bleProxyMacs, sizeof(bleProxyMacs));
  g_prefs.getString("puser", portalUser, sizeof(portalUser));
  g_prefs.getString("ppass", portalPass, sizeof(portalPass));
  g_prefs.end();
  if (tz[0] == 0) copyStr(tz, sizeof(tz), "PST8PDT,M3.2.0,M11.1.0");
  if (mqttPort == 0) mqttPort = 1883;
  if (remoteMqttPort == 0) remoteMqttPort = 8883;
  // One-time migration for units provisioned before the split: their only
  // saved broker was the remote one (port 8883). Move it into the remote
  // fields and point the local fields at the LAN broker, keeping the
  // saved login (proven to work against the LAN broker too).
  if (remoteMqttHost[0] == 0 && mqttHost[0] != 0 && mqttPort == 8883) {
    copyStr(remoteMqttHost, sizeof(remoteMqttHost), mqttHost);
    remoteMqttPort = mqttPort;
    copyStr(remoteMqttUser, sizeof(remoteMqttUser), mqttUser);
    copyStr(remoteMqttPass, sizeof(remoteMqttPass), mqttPass);
    copyStr(mqttHost, sizeof(mqttHost), "192.168.1.207");
    mqttPort = 1883;
    if (g_prefs.begin("halo", false)) {
      g_prefs.putString("rhost", remoteMqttHost);
      g_prefs.putUShort("rport", remoteMqttPort);
      g_prefs.putString("ruser", remoteMqttUser);
      g_prefs.putString("rpass", remoteMqttPass);
      g_prefs.putString("mhost", mqttHost);
      g_prefs.putUShort("mport", mqttPort);
      g_prefs.end();
    }
  }
}

void Settings::save() const {
  if (!g_prefs.begin("halo", false)) return;
  g_prefs.putString("dname", deviceName);
  g_prefs.putString("ssid", wifiSsid);
  g_prefs.putString("pass", wifiPass);
  g_prefs.putString("ssid2", wifiSsid2);
  g_prefs.putString("pass2", wifiPass2);
  g_prefs.putString("ssid3", wifiSsid3);
  g_prefs.putString("pass3", wifiPass3);
  g_prefs.putString("ssid4", wifiSsid4);
  g_prefs.putString("pass4", wifiPass4);
  g_prefs.putUChar("wmode", wifiMode);
  g_prefs.putString("mhost", mqttHost);
  g_prefs.putUShort("mport", mqttPort);
  g_prefs.putString("muser", mqttUser);
  g_prefs.putString("mpass", mqttPass);
  g_prefs.putString("rhost", remoteMqttHost);
  g_prefs.putUShort("rport", remoteMqttPort);
  g_prefs.putString("ruser", remoteMqttUser);
  g_prefs.putString("rpass", remoteMqttPass);
  g_prefs.putString("tz", tz);
  g_prefs.putUChar("unit", tempUnit);
  g_prefs.putBool("clk24", clock24h);
  g_prefs.putFloat("tOff", sen55TempOffset);
  g_prefs.putFloat("hOff", sen55HumOffset);
  g_prefs.putFloat("nOff", no2Offset);
  g_prefs.putFloat("tBias", tempBias);
  g_prefs.putFloat("hBias", humBias);
  g_prefs.putFloat("gb0", gasBias[0]);
  g_prefs.putFloat("gb1", gasBias[1]);
  g_prefs.putFloat("gb2", gasBias[2]);
  g_prefs.putFloat("gb3", gasBias[3]);
  g_prefs.putFloat("gb4", gasBias[4]);
  g_prefs.putFloat("gb5", gasBias[5]);
  g_prefs.putFloat("gb6", gasBias[6]);
  g_prefs.putBool("asc", co2Asc);
  g_prefs.putBool("blink", startupBlink);
  g_prefs.putBool("ring", ringOn);
  g_prefs.putUChar("rbright", ringBrightness);
  g_prefs.putBool("bat", batteryFitted);
  g_prefs.putUChar("bl", backlight);
  g_prefs.putBool("hist", historyEnabled);
  g_prefs.putUShort("hint", historyIntervalS);
  g_prefs.putFloat("hdays", historyDays);
  g_prefs.putBool("prot", pageRotation);
  g_prefs.putUShort("pint", pageIntervalS);
  g_prefs.putBool("night", nightMode);
  g_prefs.putFloat("nLat", nightLat);
  g_prefs.putFloat("nLon", nightLon);
  g_prefs.putString("wplace", place);
  g_prefs.putUShort("nStart", nightStartMin);
  g_prefs.putUShort("nEnd", nightEndMin);
  g_prefs.putBool("ble", bleEnabled);
  g_prefs.putBool("bprox", bleProxyEnabled);
  g_prefs.putString("bmac", bleProxyMacs);
  g_prefs.putString("puser", portalUser);
  g_prefs.putString("ppass", portalPass);
  g_prefs.end();
}
