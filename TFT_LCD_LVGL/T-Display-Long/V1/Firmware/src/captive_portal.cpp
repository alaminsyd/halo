#if !defined(HALO_HOME_BUILD)
#include "captive_portal.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <string.h>

#include "event_log.h"
#include "settings.h"

namespace {
// Probe at most every 30 s; full login attempts at most every 2 min, so a
// stubborn portal costs at most one extra HTTP round-trip a minute.
constexpr uint32_t kProbeMs = 30000;
constexpr uint32_t kAttemptMs = 120000;
constexpr size_t kMaxBody = 4096;

bool ciContains(const String& hay, const char* needle) {
  if (hay.length() < strlen(needle)) return false;
  for (size_t i = 0; i + strlen(needle) <= hay.length(); i++) {
    bool match = true;
    for (size_t j = 0; needle[j]; j++) {
      if (tolower((unsigned char)hay[i + j]) != tolower((unsigned char)needle[j])) {
        match = false;
        break;
      }
    }
    if (match) return true;
  }
  return false;
}

void urlEncode(const char* in, String& out) {
  static const char hex[] = "0123456789ABCDEF";
  for (; *in; in++) {
    unsigned char c = (unsigned char)*in;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
}

// Extract attr="value" (or attr='value') from a tag starting at pos. Returns
// false when the attribute is absent.
bool attrValue(const String& tag, const char* attr, String& value) {
  String key = String(attr);
  key.toLowerCase();
  size_t p = 0;
  while ((p = tag.indexOf(key, p)) != -1) {
    if (p > 0 && isalnum((unsigned char)tag[p - 1])) {  // e.g. data-name
      p += key.length();
      continue;
    }
    size_t eq = tag.indexOf('=', p + key.length());
    if (eq == -1) return false;
    size_t q = eq + 1;
    while (q < tag.length() && (tag[q] == ' ' || tag[q] == '\t')) q++;
    if (q >= tag.length()) return false;
    char quote = tag[q];
    if (quote != '"' && quote != '\'') return false;
    size_t end = tag.indexOf(quote, q + 1);
    if (end == -1) return false;
    value = tag.substring(q + 1, end);
    return true;
  }
  return false;
}

String resolveUrl(const String& base, const String& action) {
  if (action.startsWith("http://") || action.startsWith("https://")) return action;
  // Strip scheme+host from base.
  size_t schemeEnd = base.indexOf("://");
  if (schemeEnd == -1) return action;
  size_t pathStart = base.indexOf('/', schemeEnd + 3);
  String origin = pathStart == -1 ? base : base.substring(0, pathStart);
  if (action.startsWith("/")) return origin + action;
  if (pathStart == -1) return origin + "/" + action;
  size_t lastSlash = base.lastIndexOf('/');
  return base.substring(0, lastSlash + 1) + action;
}
}  // namespace

CaptivePortal& captive() {
  static CaptivePortal portal;
  return portal;
}

bool CaptivePortal::probe(String& body, String& location) {
  WiFiClient client;
  HTTPClient http;
  http.setTimeout(3000);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.useHTTP10(true);
  if (!http.begin(client, "http://captive.apple.com/hotspot-detect.html")) return false;
  // HTTPClient::header() only returns keys registered here - without this the
  // Location header of a captive-portal 302 read back as an empty string and
  // the portal was never detected.
  static const char* kLocHdr[] = {"Location"};
  http.collectHeaders(kLocHdr, 1);
  int status = http.GET();
  location = http.header("Location");
  if (status == 200) body = http.getString();
  http.end();
  return status == 200 || (status >= 300 && status < 400 && location.length() > 0);
}

bool CaptivePortal::verify() {
  String body, location;
  if (!probe(body, location)) return false;
  return ciContains(body, "<title>Success</title>");
}

bool CaptivePortal::submitForm(const String& page, const String& baseUrl) {
  size_t formPos = 0;
  bool inForm = false;
  String action, method;
  struct Field { String name; String value; };
  Field fields[16];
  int fieldCount = 0;
  bool sawPassword = false, sawUser = false;

  while (true) {
    size_t nextForm = page.indexOf("<form", formPos);
    size_t nextInput = page.indexOf("<input", formPos);
    size_t nextButton = page.indexOf("<button", formPos);
    bool isButton = false;
    if (nextButton != -1 && (nextInput == -1 || nextButton < nextInput)) {
      nextInput = nextButton;
      isButton = true;
    }
    if (!inForm) {
      if (nextForm == -1) break;
      size_t tagEnd = page.indexOf('>', nextForm);
      if (tagEnd == -1) break;
      String tag = page.substring(nextForm, tagEnd);
      attrValue(tag, "action", action);
      String m;
      if (attrValue(tag, "method", m)) method = m;
      method.toLowerCase();
      inForm = true;
      formPos = tagEnd + 1;
      continue;
    }
    size_t formEnd = page.indexOf("</form", formPos);
    if (nextInput == -1 || (formEnd != -1 && nextInput > formEnd)) break;
    size_t tagEnd = page.indexOf('>', nextInput);
    if (tagEnd == -1) break;
    String tag = page.substring(nextInput, tagEnd);
    String name, type, val;
    if (attrValue(tag, "name", name) && name.length() > 0) {
      attrValue(tag, "type", type);
      attrValue(tag, "value", val);
      if (isButton) {
        if (type.length() == 0) type = "submit";
        if (val.length() == 0) {
          size_t endb = page.indexOf("</button", tagEnd);
          if (endb != -1) val = page.substring(tagEnd + 1, endb);
          val.trim();
        }
      }
      type.toLowerCase();
      bool hidden = type == "hidden";
      bool password = type == "password";
      bool userLike = type == "text" || type == "email" || type == "tel" ||
                      type == "username" || type == "" ||
                      ciContains(name, "user") || ciContains(name, "email") ||
                      ciContains(name, "login") || ciContains(name, "account");
      bool checkbox = type == "checkbox" || type == "radio";
      bool submit = type == "submit" || type == "button";
      String fill;
      if (password) { fill = settings().portalPass; sawPassword = true; }
      else if (hidden) { fill = val; }
      else if (checkbox) { fill = val.length() ? val : "on"; }
      else if (submit) { fill = val.length() ? val : "1"; }
      else if (userLike && !sawUser) { fill = settings().portalUser; sawUser = true; }
      else continue;
      if (fieldCount < 16) {
        fields[fieldCount].name = name;
        fields[fieldCount].value = fill;
        fieldCount++;
      }
    }
    formPos = tagEnd + 1;
  }

  if (!inForm || fieldCount == 0) return false;
  bool needCreds = sawUser || sawPassword;
  if (needCreds && settings().portalUser[0] == 0 && settings().portalPass[0] == 0) return false;

  String target = resolveUrl(baseUrl, action);
  String payload;
  for (int i = 0; i < fieldCount; i++) {
    if (i > 0) payload += '&';
    urlEncode(fields[i].name.c_str(), payload);
    payload += '=';
    urlEncode(fields[i].value.c_str(), payload);
  }
  WiFiClient client;
  HTTPClient http;
  http.setTimeout(5000);
  http.useHTTP10(true);
  int status;
  if (method == "get" || method == "") {
    String url = target;
    if (payload.length() > 0) url += (url.indexOf('?') == -1 ? '?' : '&') + payload;
    if (!http.begin(client, url)) return false;
    status = http.GET();
  } else {
    if (!http.begin(client, target)) return false;
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");
    status = http.POST(payload);
  }
  http.end();
  evlog("PORTAL submitted %s -> http=%d", target.c_str(), status);
  return status >= 200 && status < 400;
}

void CaptivePortal::poll() {
  if (WiFi.status() != WL_CONNECTED) return;
  uint32_t now = millis();

  if (verifying_) {
    if (now < verifyAtMs_) return;
    verifying_ = false;
    state_ = verify() ? PortalState::LoginOk : PortalState::Failed;
    evlog("PORTAL verify %s", state_ == PortalState::LoginOk ? "ok" : "failed");
    lastAttemptMs_ = now;
    return;
  }

  if (now - lastProbeMs_ < kProbeMs) return;
  lastProbeMs_ = now;

  String body, location;
  if (!probe(body, location)) {
    state_ = PortalState::Idle;
    return;
  }
  if (ciContains(body, "<title>Success</title>")) {
    if (state_ != PortalState::Online) evlog("PORTAL online (no portal)");
    state_ = PortalState::Online;
    return;
  }
  // Not the Apple success page: a portal is intercepting. Fetch its form if
  // we were redirected elsewhere.
  if (state_ != PortalState::Failed && state_ != PortalState::LoginOk) {
    String lshort = location.length() > 56 ? location.substring(0, 56) : location;
    evlog("PORTAL detected loc=%s", lshort.length() ? lshort.c_str() : "(none)");
  }
  String page = body, base = "http://captive.apple.com/hotspot-detect.html";
  if (location.length() > 0) {
    String fetched;
    String target = location;
    // Follow up to 6 redirect hops to the real portal page. https targets are
    // fetched over https directly (downgrading to http made the server 301
    // back to itself -> loop); page-level JS redirectors
    // ("getQueryVariable('redirect')", guestinternet.com) are decoded here.
    for (int hop = 0; hop < 6 && fetched.length() == 0; hop++) {
      bool tlsNeeded = target.startsWith("https://");
      int code = -1;
      String nextLoc;
      HTTPClient h;
      static const char* kLoc[] = {"Location"};
      h.collectHeaders(kLoc, 1);
      h.setTimeout(4000);
      h.useHTTP10(true);
      if (tlsNeeded) {
        WiFiClientSecure tls;
        tls.setInsecure();
        tls.setTimeout(6);
        if (h.begin(tls, target)) {
          code = h.GET();
          if (code == 200) fetched = h.getString();
          else if (code >= 300 && code < 400) nextLoc = h.header("Location");
          h.end();
        }
      } else {
        WiFiClient client;
        if (h.begin(client, target)) {
          code = h.GET();
          if (code == 200) fetched = h.getString();
          else if (code >= 300 && code < 400) nextLoc = h.header("Location");
          h.end();
        }
      }
      String nlshow = nextLoc.length() > 90 ? nextLoc.substring(0, 90) : nextLoc;
      evlog("PORTAL hop%d code=%d next=%s", hop, code, nlshow.length() ? nlshow.c_str() : "-");
      if (nextLoc.length() > 90) {
        String more = nextLoc.substring(90, 180);
        evlog("PORTAL hop%d more=%s", hop, more.c_str());
      }
      if (nextLoc.length() > 0) {
        target = resolveUrl(target, nextLoc);
        continue;
      }
      // A JS redirector page (no Location header, script sets window.location
      // from the redirect= query parameter).
      if (fetched.length() > 0 && fetched.indexOf("getQueryVariable") >= 0) {
        int q = target.indexOf("redirect=");
        if (q >= 0) {
          String v = target.substring(q + 9);
          int amp = v.indexOf('&');
          if (amp >= 0) v = v.substring(0, amp);
          String dec;
          for (int i = 0; i < (int)v.length(); i++) {
            char c = v[i];
            if (c == '%' && i + 2 < (int)v.length()) {
              auto hv = [](char ch) -> int {
                if (ch >= '0' && ch <= '9') return ch - '0';
                if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
                if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
                return -1;
              };
              int hi = hv(v[i + 1]), lo = hv(v[i + 2]);
              if (hi >= 0 && lo >= 0) { dec += (char)((hi << 4) | lo); i += 2; continue; }
            }
            dec += c;
          }
          evlog("PORTAL js-redirect %s", dec.length() > 60 ? dec.substring(0, 60).c_str() : dec.c_str());
          if (dec.startsWith("http")) {
            target = dec;
            fetched = "";
            continue;
          }
        }
      }
      break;
    }
    if (fetched.length() > 0) { page = fetched; base = location; }
  }
  if (page.length() > kMaxBody) page = page.substring(0, kMaxBody);
  {
    char snip[72];
    int sn = 0;
    for (int i = 0; i < (int)page.length() && sn < 66; i++) {
      char c = page[i];
      if (c == '\n' || c == '\r' || c == '\t') c = ' ';
      if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7e) c = '.';
      snip[sn++] = c;
    }
    snip[sn] = 0;
    evlog("PORTAL page len=%d [%s]", (int)page.length(), snip);
  }
  // First detected portal is submitted at once; retries are rate-limited.
  if (lastAttemptMs_ != 0 && now - lastAttemptMs_ < kAttemptMs) return;
  if (submitForm(page, base)) {
    verifying_ = true;
    verifyAtMs_ = now + 1500;
  } else {
    state_ = PortalState::Failed;
    lastAttemptMs_ = now;
    evlog("PORTAL login attempt failed (no usable form/creds)");
  }
}
#endif  // !HALO_HOME_BUILD
