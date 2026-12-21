#pragma once

#include <Arduino.h>
#include <stdint.h>

// Captive-portal (hotel Wi-Fi) detection and auto-login.
// Probes captive.apple.com/hotspot-detect.html; when the response is not the
// Apple success page it is treated as a portal page, the first form is parsed,
// and the stored settings().portalUser/portalPass are submitted. Plain HTTP
// only. State is reported to the Settings page and /api/state.
enum class PortalState : uint8_t { Idle = 0, Online = 1, LoginOk = 2, Failed = 3 };

class CaptivePortal {
 public:
  // Call from the main loop whenever Wi-Fi is connected.
  void poll();
  PortalState state() const { return state_; }

 private:
  bool probe(String& body, String& location);
  bool submitForm(const String& page, const String& baseUrl);
  bool verify();

  PortalState state_ = PortalState::Idle;
  uint32_t lastProbeMs_ = 0;
  uint32_t lastAttemptMs_ = 0;
  uint32_t verifyAtMs_ = 0;
  bool verifying_ = false;
};

CaptivePortal& captive();
