#include "news_service.h"
#include <freertos/task.h>

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <string.h>

#include "event_log.h"
#include "network_service.h"
#include "pages_ca.h"
#include "tls_lock.h"
#include <esp_heap_caps.h>

namespace {
NewsService g_news;
constexpr uint32_t kRefreshMs = 10 * 60 * 1000UL;
constexpr uint32_t kQuoteMs = 10 * 60 * 1000UL;
constexpr uint32_t kMinGapMs = 60000;
constexpr size_t kBodyCap = 16384;

void strCopy(char* dst, size_t n, const char* src) {
  if (n == 0) return;
  if (src == nullptr || src[0] == 0) { dst[0] = 0; return; }
  strncpy(dst, src, n - 1);
  dst[n - 1] = 0;
}

// Extract the text between <tag>...</tag> (first occurrence after pos).
bool extractTag(const String& body, size_t pos, const char* tag, String& out) {
  String open = "<";
  open += tag;
  open += ">";
  String close = "</";
  close += tag;
  close += ">";
  int a = body.indexOf(open, (int)pos);
  if (a < 0) return false;
  a += open.length();
  int b = body.indexOf(close, a);
  if (b < 0) return false;
  out = body.substring(a, b);
  return true;
}

void unescape(String& s) {
  s.replace("&amp;", "&");
  s.replace("&lt;", "<");
  s.replace("&gt;", ">");
  s.replace("&quot;", "\"");
  s.replace("&#39;", "'");
  s.replace("&apos;", "'");
  s.replace("&nbsp;", " ");
  s.replace("&#8211;", "-");
  s.replace("&#8212;", "-");
  s.replace("&#8216;", "'");
  s.replace("&#8217;", "'");
  s.replace("&#8220;", "\"");
  s.replace("&#8221;", "\"");
  s.replace("&#8230;", "...");
}

// Remove <...> markup, collapsing runs of whitespace.
String stripTags(const String& in) {
  String out;
  out.reserve(in.length());
  bool inTag = false;
  for (char c : in) {
    if (c == '<') { inTag = true; continue; }
    if (c == '>') { inTag = false; continue; }
    if (!inTag) out += c;
  }
  String collapsed;
  bool space = false;
  for (char c : out) {
    if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    if (c == ' ') {
      if (space) continue;
      space = true;
    } else {
      space = false;
    }
    collapsed += c;
  }
  return collapsed;
}

// GET over HTTPS into a capped buffer. Returns false on any failure.
bool httpsGet(const char* url, String& body, int timeoutMs) {
  for (int attempt = 0; attempt < 2; attempt++) {
    if (attempt > 0) delay(2000);
    // One TLS handshake at a time: mbedTLS needs a large contiguous
    // internal block; competing with MQTT's TLS connect or the update
    // check starves both.
    TlsGuard tls(25000);
    if (!tls.ok()) {
      evlog("NEWS tls busy %s attempt=%d", url, attempt);
      continue;
    }
    struct TlsBorrowed {
      TlsBorrowed() { network().tlsBorrow(); }
      ~TlsBorrowed() { network().tlsRelease(); }
    } borrowed;
    WiFiClientSecure client;
    if (attempt == 0) {
      client.setCACert(kPagesCa);
    } else {
      // Public headline feeds only; fall back to unverified TLS when the
      // server chain does not verify on this board.
      client.setInsecure();
    }
    client.setHandshakeTimeout(timeoutMs);
    client.setTimeout(timeoutMs / 1000 + 1);
    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setTimeout(timeoutMs);
    if (!http.begin(client, url)) {
      evlog("NEWS begin fail %s attempt=%d", url, attempt);
      continue;
    }
    int code = http.GET();
    if (code != 200) {
      evlog("NEWS http %s -> %d attempt=%d", url, code, attempt);
      http.end();
      if (code == 429) break;  // rate limited: skip the retry attempt
      continue;
    }
    body = "";
    body.reserve((int)kBodyCap);
    WiFiClient* stream = http.getStreamPtr();
    uint8_t buf[512];
    // Bounded: a stalled or walled socket used to spin here forever while the
    // whole cycle held the TLS borrow, leaving MQTT disconnected (until a
    // Wi-Fi bounce killed the socket). Give the body timeoutMs.
    uint32_t rdStart = millis();
    while (http.connected() && body.length() < kBodyCap) {
      if (millis() - rdStart > (uint32_t)timeoutMs) {
        evlog("NEWS read timeout %s len=%d", url, (int)body.length());
        break;
      }
      size_t avail = stream->available();
      if (avail == 0) {
        delay(10);
        continue;
      }
      int n = stream->read(buf, min<uint16_t>((uint16_t)avail, sizeof(buf)));
      if (n <= 0) break;
      body.concat((const char*)buf, n);
    }
    http.end();
    if (body.length() > 100) return true;
    evlog("NEWS short body %s len=%d", url, (int)body.length());
  }
  return false;
}
}  // namespace

NewsService& newsSvc() { return g_news; }

void NewsService::begin() {
  lock_ = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(taskEntry, "news", 9216, this, 1, nullptr, 0);
}

void NewsService::taskEntry(void* arg) { static_cast<NewsService*>(arg)->run(); }

void NewsService::run() {
  vTaskDelay(pdMS_TO_TICKS(20000));  // let Wi-Fi settle first
  uint32_t lastFetch = 0;
  for (;;) {
    stackHwm_ = (uint16_t)uxTaskGetStackHighWaterMark(nullptr);
    uint32_t now = millis();
    if (refreshWanted_ || lastFetch == 0 || now - lastFetch >= kRefreshMs) {
      refreshWanted_ = false;
      lastFetch = now;
      bool cycleOk = false;
      network().tlsBorrow();  // one borrow for the whole fetch cycle
      if (!network().wifiConnected()) {
        state_ = NewsState::NoWifi;
      } else {
        state_ = NewsState::Loading;
        // PSRAM: these are large and used once per fetch; keeping them
        // out of internal RAM leaves contiguous space for TLS handshakes.
        static NewsItem* au = (NewsItem*)heap_caps_calloc(kTopNews, sizeof(NewsItem), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        static NewsItem* world = (NewsItem*)heap_caps_calloc(kTopNews, sizeof(NewsItem), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        // No internal-RAM fallback arrays (~11 KB of .bss): without PSRAM the
        // fetch is simply skipped.
        bool okAu = false, okWorld = false;
        if (au != nullptr && world != nullptr) {
          okAu = fetchFeed("https://www.abc.net.au/news/feed/45910/rss.xml", "ABC", au, kTopNews);
          okWorld = fetchFeed("https://news.google.com/rss/headlines/section/topic/WORLD/edition/AU:en", "World", world, kTopNews);
        }
        if (okAu || okWorld) {
          static NewsData* nextP = (NewsData*)heap_caps_calloc(1, sizeof(NewsData), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
          if (nextP != nullptr) {
            // Merge newest-first feeds into one top-6 list, interleaving
            // Australian and international stories regardless of origin.
            NewsData& next = *nextP;
            next = data_;
            int li = 0, wi = 0, out = 0;
            while (out < kTopNews && (li < kTopNews || wi < kTopNews)) {
              const NewsItem* pick = nullptr;
              if (li < kTopNews && au[li].title[0] && (!okWorld || wi >= kTopNews || world[wi].title[0] == 0 || (out % 2 == 0))) {
                pick = &au[li++];
              } else if (wi < kTopNews && world[wi].title[0]) {
                pick = &world[wi++];
              } else if (li < kTopNews && au[li].title[0]) {
                pick = &au[li++];
              } else {
                break;
              }
              next.items[out++] = *pick;
            }
            next.nItems = out;
            next.valid = true;
            next.fetchedMs = millis();
            if (xSemaphoreTake(lock_, pdMS_TO_TICKS(500)) == pdTRUE) {
              data_ = next;
              version_++;
              xSemaphoreGive(lock_);
            }
            failures_ = 0;
            state_ = NewsState::Ok;
            cycleOk = true;
            evlog("NEWS ok items=%d au=%d world=%d", out, okAu ? 1 : 0, okWorld ? 1 : 0);
          } else {
            state_ = NewsState::Failed;
          }
        } else {
          if (failures_ < 250) failures_++;
          if (!data_.valid) state_ = NewsState::Failed;
        }
      }
      network().tlsRelease();
      if (cycleOk) {
        // Spread the fleet's fetches: 0-45 s extra so four units do not hit
        // Google News in the same second (429 rate limiting).
        lastFetch += (uint32_t)(esp_random() % 45000UL);
      } else {
        // Wi-Fi was still joining (hotel -> hotspot fallback) or the fetch
        // failed: retry in 60 s instead of waiting the full 10 minutes.
        lastFetch = now - kRefreshMs + 60000UL;
      }
    }
    if ((quoteWanted_ || lastQuoteMs_ == 0 || now - lastQuoteMs_ >= kQuoteMs) &&
        network().wifiConnected()) {
      quoteWanted_ = false;
      if (fetchQuote()) {
        lastQuoteMs_ = now;
      } else {
        // TLS handshakes are heap-tight at boot (MQTT connect competes);
        // retry in ~60 s instead of leaving the page blank for 10 min.
        lastQuoteMs_ = now - kQuoteMs + 60000UL;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(30000));
  }
}

bool NewsService::snapshot(NewsData& out) const {
  if (lock_ == nullptr) return false;
  if (xSemaphoreTake((SemaphoreHandle_t)lock_, pdMS_TO_TICKS(100)) != pdTRUE) return false;
  out = data_;
  xSemaphoreGive((SemaphoreHandle_t)lock_);
  // Quote and headlines arrive independently; a failed news fetch must
  // not hide a quote that was fetched fine (and vice versa).
  return data_.valid || data_.quote[0] != 0;
}

bool NewsService::fetchFeed(const char* url, const char* source, NewsItem* items, int maxItems) {
  String body;
  if (!httpsGet(url, body, 20000)) return false;
  int found = 0;
  size_t pos = 0;
  while (found < maxItems) {
    int itemStart = body.indexOf("<item>", (int)pos);
    if (itemStart < 0) break;
    int itemEnd = body.indexOf("</item>", itemStart);
    if (itemEnd < 0) break;
    String title, desc, pub;
    if (extractTag(body, (size_t)itemStart, "title", title) &&
        extractTag(body, (size_t)itemStart, "description", desc)) {
      unescape(title);
      int dash = title.lastIndexOf(" - ");
      if (dash > 12) title = title.substring(0, dash);
      String clean = stripTags(desc);
      unescape(clean);
      NewsItem& it = items[found];
      strCopy(it.title, sizeof(it.title), title.c_str());
      strCopy(it.summary, sizeof(it.summary), clean.c_str());
      strCopy(it.source, sizeof(it.source), source);
      if (extractTag(body, (size_t)itemStart, "pubDate", pub)) {
        unescape(pub);
        strCopy(it.when, sizeof(it.when), pub.c_str());
      } else {
        it.when[0] = 0;
      }
      found++;
    }
    pos = (size_t)itemEnd + 7;
  }
  return found > 0;
}

bool NewsService::fetchQuote() {
  String body;
  if (!httpsGet("https://zenquotes.io/api/random", body, 15000)) return false;
  JsonDocument filter;
  filter[0]["q"] = true;
  filter[0]["a"] = true;
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) return false;
  const char* q = doc[0]["q"] | "";
  const char* a = doc[0]["a"] | "";
  if (q[0] == 0) return false;
  if (xSemaphoreTake(lock_, pdMS_TO_TICKS(500)) == pdTRUE) {
    strCopy(data_.quote, sizeof(data_.quote), q);
    strCopy(data_.author, sizeof(data_.author), a);
    version_++;
    xSemaphoreGive(lock_);
  }
  evlog("QUOTE ok %.40s -- %s", q, a);
  return true;
}
