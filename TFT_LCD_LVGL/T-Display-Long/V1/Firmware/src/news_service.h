#pragma once

#include <stddef.h>
#include <stdint.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// Headlines and a daily quote from public feeds over HTTPS, independent of
// Home Assistant: SBS (Australian) and BBC (international) RSS, ZenQuotes
// for the quote. Fetched on a task so the UI loop never blocks on TLS.
constexpr int kNewsMax = 4;

struct NewsItem {
  char title[120] = "";
  char summary[420] = "";
  char when[28] = "";
  char source[20] = "";
};

struct NewsData {
  bool valid = false;
  uint32_t fetchedMs = 0;
  int nLocal = 0;
  int nIntl = 0;
  NewsItem local[kNewsMax];
  NewsItem intl[kNewsMax];
  char quote[220] = "";
  char author[60] = "";
};

enum class NewsState : uint8_t { NoWifi, Loading, Ok, Failed };

class NewsService {
 public:
  void begin();
  bool snapshot(NewsData& out) const;
  uint32_t version() const { return version_; }
  NewsState state() const { return state_; }
  void requestRefresh() { refreshWanted_ = true; }
  void requestQuote() { quoteWanted_ = true; }

 private:
  static void taskEntry(void* arg);
  void run();
  bool fetchFeed(const char* url, const char* source, NewsItem* items, int maxItems);
  bool fetchQuote();

  SemaphoreHandle_t lock_ = nullptr;
  NewsData data_;
  volatile uint32_t version_ = 0;
  volatile NewsState state_ = NewsState::NoWifi;
  volatile bool refreshWanted_ = false;
  volatile bool quoteWanted_ = false;
  uint32_t lastQuoteMs_ = 0;
  uint8_t failures_ = 0;
};

NewsService& newsSvc();
