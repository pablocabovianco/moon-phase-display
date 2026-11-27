/*
 * Moon phase display: 13.3" tri-color e-paper + ESP32
 * Board: ESP32 Dev Module. Images are read from LittleFS and drawn with GxEPD2
 * using a 160-line page buffer (~38 kB of RAM).
 */
#include <WiFi.h>
#include <time.h>
#include <LittleFS.h>
#include <esp_sntp.h>
#include <driver/gpio.h>

#include <SPI.h>
#include <GxEPD2_3C.h>
#include <gdem3c/GxEPD2_1330c_GDEM133Z91.h>
#include "ZbmImage.h"

// ---------- Serial log ----------
// Each line is prefixed with the milliseconds since wake-up
#define LOG(fmt, ...) Serial.printf("[%7lu ms] " fmt "\n", (unsigned long)millis(), ##__VA_ARGS__)

RTC_DATA_ATTR static uint32_t bootCount = 0;   // kept across deep sleep, lost on power loss

// ---------- HAT pins ----------
#define EPD_SCK   13
#define EPD_MOSI  14
#define EPD_CS     5
#define EPD_BUSY  25
#define EPD_RST   26
#define EPD_DC    27
#define EPD_PWR   32          // booster enable

// ---------- Wi-Fi / NTP ----------
// Credentials live in secrets.h, which is not committed (see secrets.example.h)
#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "secrets.h not found: copy secrets.example.h to secrets.h and set your Wi-Fi credentials"
#endif
const char* SSID = WIFI_SSID;
const char* PASS = WIFI_PASS;
const int   GMT_OFFSET = -3 * 3600;   // Buenos Aires (UTC-3)
const uint32_t WIFI_TIMEOUT_MS = 10000;
const uint32_t NTP_TIMEOUT_MS  = 10000;
const time_t   RETRY_SECONDS   = 3600;         // retry delay when there is no valid time
const time_t   VALID_TIME      = 1609459200;   // 2021-01-01; anything earlier means the clock was never set

// ---------- Display ----------
// The GxEPD2 driver gives up waiting for BUSY after 25 s, but a full refresh of
// this panel takes about 34 s, so it was being cut short. 60 s leaves room for
// cold weather, which slows the refresh down. The wait still ends as soon as BUSY
// is released. Subclassing avoids patching the library.
const uint32_t EPD_BUSY_TIMEOUT_MS = 60000;

class GDEM133Z91_LongBusy : public GxEPD2_1330c_GDEM133Z91
{
  public:
    GDEM133Z91_LongBusy(int16_t cs, int16_t dc, int16_t rst, int16_t busy)
      : GxEPD2_1330c_GDEM133Z91(cs, dc, rst, busy)
    {
      _busy_timeout = EPD_BUSY_TIMEOUT_MS * 1000UL;   // the library expects microseconds
    }
};

GxEPD2_3C<
  GDEM133Z91_LongBusy,
  160> display(GDEM133Z91_LongBusy(EPD_CS, EPD_DC, EPD_RST, EPD_BUSY));

// ---------- Moon phase ----------
#include <cmath>
// Unix time to Julian Day
static inline double julianDay(time_t tUTC)
{
  // the Unix epoch is JD 2440587.5
  return double(tUTC) / 86400.0 + 2440587.5;
}

// Image index 1-29, where image 01 is the full moon.
// If ageOut is given, it receives the moon's age in days.
uint8_t moonIndex(time_t tUTC, double *ageOut = nullptr)
{
  constexpr double SYNODIC_MONTH = 29.530588853;          // days
  constexpr double HALF_CYCLE    = SYNODIC_MONTH / 2.0;   // 14.7652944
  constexpr double STEP          = SYNODIC_MONTH / 29.0;  // 1.01829617
  constexpr double JD_NEW_2000   = 2460851.93819;         // 2025-06-25 10:31 UTC

  double age = fmod(julianDay(tUTC) - JD_NEW_2000, SYNODIC_MONTH);
  if (age < 0) age += SYNODIC_MONTH;        // keep it in 0..29.53
  if (ageOut) *ageOut = age;

  double shifted = age + HALF_CYCLE;        // 0 = full moon
  int index = (int)(shifted / STEP) + 1;    // 1-29, starting at full moon
  index = (index - 1) % 29 + 1;             // wrap around in case of rounding

  return (uint8_t)index;
}


// ---------- Log helpers ----------
// These return a static buffer, so don't use the same one twice in a single LOG call
static const char* fmtLocal(time_t t)
{
  static char buf[24];
  tm ti;  localtime_r(&t, &ti);
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &ti);
  return buf;
}

static const char* fmtUTC(time_t t)
{
  static char buf[24];
  tm ti;  gmtime_r(&t, &ti);
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &ti);
  return buf;
}

static const char* resetReasonStr(esp_reset_reason_t r)
{
  switch (r) {
    case ESP_RST_POWERON:   return "power-on / EN button";
    case ESP_RST_EXT:       return "external reset";
    case ESP_RST_SW:        return "software restart";
    case ESP_RST_DEEPSLEEP: return "deep sleep wake-up (timer)";
    case ESP_RST_PANIC:     return "PANIC (exception)";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:       return "WATCHDOG";
    case ESP_RST_BROWNOUT:  return "BROWNOUT (low voltage)";
    default:                return "other";
  }
}

static const char* wifiStatusStr(wl_status_t s)
{
  switch (s) {
    case WL_NO_SSID_AVAIL:   return "network not found";
    case WL_CONNECT_FAILED:  return "connection failed (wrong password?)";
    case WL_CONNECTION_LOST: return "connection lost";
    case WL_DISCONNECTED:    return "disconnected";
    case WL_IDLE_STATUS:     return "idle";
    default:                 return "other";
  }
}

// ---------- Main steps ----------
// Syncs the clock over NTP, with a time limit for both Wi-Fi and NTP.
// Returns true if the time can be trusted: either just synced, or kept by the
// RTC from an earlier sync (the RTC keeps running in deep sleep, but not
// through a power loss).
static uint32_t wifiStartMs = 0;

bool syncTime()
{
  LOG("Wi-Fi: connecting to \"%s\"...", SSID);
  wifiStartMs = millis();
  WiFi.mode(WIFI_STA);
  WiFi.begin(SSID, PASS);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_TIMEOUT_MS) delay(200);

  // also sets the time zone, which is needed even without network
  configTime(GMT_OFFSET, 0, "pool.ntp.org", "time.nist.gov");

  wl_status_t ws = WiFi.status();
  if (ws == WL_CONNECTED) {
    LOG("Wi-Fi: connected in %lu ms (IP %s, signal %d dBm)",
        (unsigned long)(millis() - t0), WiFi.localIP().toString().c_str(), WiFi.RSSI());

    // Checking time() >= 2021 is not enough: after deep sleep the RTC already
    // has a time, so the loop would exit without waiting for NTP.
    // Reading COMPLETED resets the status, hence the immediate return.
    LOG("NTP: waiting for sync...");
    t0 = millis();
    while (millis() - t0 < NTP_TIMEOUT_MS) {
      if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
        LOG("NTP: time updated in %lu ms", (unsigned long)(millis() - t0));
        return true;
      }
      delay(200);
    }
    LOG("NTP: no response after %lu ms", (unsigned long)NTP_TIMEOUT_MS);
  } else {
    LOG("Wi-Fi: no connection after %lu ms (status %d: %s)",
        (unsigned long)WIFI_TIMEOUT_MS, (int)ws, wifiStatusStr(ws));
  }

  if (time(nullptr) >= VALID_TIME) {
    LOG("Clock: using the RTC time, not synced (it may have drifted)");
    return true;
  }
  LOG("Clock: no valid time (the RTC was never set)");
  return false;
}

// Turns the radio off. Safe to call more than once.
void wifiOff()
{
  if (WiFi.getMode() == WIFI_OFF) return;
  WiFi.disconnect(true, true);
  WiFi.mode(WIFI_OFF);
  LOG("Wi-Fi: off (it was on for %lu ms)", (unsigned long)(millis() - wifiStartMs));
}

// Draws the black layer and the optional red layer in a single page loop.
// firstPage() clears the buffer, so two separate loops would wipe the first
// layer and refresh the panel twice.
bool drawMoon(uint8_t idx)
{
  char name[24];
  ZbmImage black, red;

  // black layer
  snprintf(name, sizeof(name), "/moon_%02u.zbm", idx);
  bool hasBlack = black.open(LittleFS, name);
  if (hasBlack) LOG("Image: %s (%ux%u)", name, black.width(), black.height());
  else          LOG("Image: %s: %s", name, black.error());

  // optional red layer; checking first avoids an error message from LittleFS
  snprintf(name, sizeof(name), "/moon_%02u_r.zbm", idx);
  bool hasRed = false;
  if (!LittleFS.exists(name))           LOG("Red layer: none");
  else if ((hasRed = red.open(LittleFS, name))) LOG("Red layer: %s (%ux%u)", name, red.width(), red.height());
  else                                  LOG("Red layer: %s: %s", name, red.error());

  if (!hasBlack && !hasRed) return false;
  LOG("Memory: %u kB free, largest block %u kB",
      (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getMaxAllocHeap() / 1024));

  // Timing: 'decode' is decompressing and calling drawPixel; 'send' is
  // nextPage(), which writes to the panel over SPI. The last page also
  // includes the refresh.
  LOG("Display: drawing in %u pages of %u lines...", display.pages(), display.pageHeight());
  uint32_t tDecode = 0, tSend = 0, tStart = millis();
  uint16_t page = 0;
  bool more;
  display.setFullWindow();
  display.firstPage();
  do {
    uint32_t t = millis();
    bool ok = true;
    if (hasBlack) ok = drawZbmPage(display, black, page, 0, 0, GxEPD_BLACK);
    if (hasRed && ok) ok = drawZbmPage(display, red, page, 0, 0, GxEPD_RED);
    uint32_t dDecode = millis() - t;

    if (!ok) {
      // Stop before the last nextPage(), which is the one that refreshes:
      // the panel keeps showing the previous image instead of a broken one.
      LOG("  page %u: ERROR while decompressing (%s), drawing cancelled",
          page, black.error()[0] ? black.error() : red.error());
      return false;
    }

    t = millis();
    more = display.nextPage();
    uint32_t dSend = millis() - t;

    LOG("  page %u: decode %lu ms | send%s %lu ms", page,
        (unsigned long)dDecode, more ? "" : " + refresh", (unsigned long)dSend);
    if (!more && dSend >= EPD_BUSY_TIMEOUT_MS)
      LOG("  WARNING: BUSY not released in %lu ms (Busy Timeout), the refresh may have been cut short",
          (unsigned long)EPD_BUSY_TIMEOUT_MS);
    tDecode += dDecode;  tSend += dSend;  page++;
  } while (more);

  uint32_t tTotal = millis() - tStart;
  LOG("Display: done in %lu ms -> decode %lu ms (%lu%%) | send + refresh %lu ms",
      (unsigned long)tTotal, (unsigned long)tDecode,
      (unsigned long)(tTotal ? tDecode * 100 / tTotal : 0), (unsigned long)tSend);

  // The CRC is checked after the refresh, so a mismatch can't stop a bad
  // image from being shown, but it tells whether decompression is exact.
  if (hasBlack) LOG("Check: %s", black.crcOk() ? "CRC ok" : "CRC MISMATCH");
  if (hasRed)   LOG("Red layer check: %s", red.crcOk() ? "CRC ok" : "CRC MISMATCH");
  return true;
}

// Powers down the display and radio, then deep sleeps for 'seconds'
void goToSleep(time_t seconds)
{
  LOG("Powering down the display");
  display.hibernate();
  digitalWrite(EPD_PWR, LOW);
  gpio_hold_en((gpio_num_t)EPD_PWR);  // otherwise the pin floats during deep sleep
  wifiOff();                          // usually already off by now

  time_t now = time(nullptr);
  if (now >= VALID_TIME) LOG("Sleep: next wake-up %s (in %ld s)", fmtLocal(now + seconds), (long)seconds);
  else                   LOG("Sleep: next wake-up in %ld s", (long)seconds);
  LOG("Sleep: was awake %lu ms. Entering deep sleep", (unsigned long)millis());
  Serial.flush();
  esp_sleep_enable_timer_wakeup(uint64_t(seconds) * 1000000ULL);
  esp_deep_sleep_start();
}

void setup()
{
  Serial.begin(115200);
  bootCount++;
  pinMode(EPD_PWR, OUTPUT);       digitalWrite(EPD_PWR, HIGH);
  gpio_hold_dis((gpio_num_t)EPD_PWR);   // release the hold set before sleeping

  Serial.println();
  LOG("===== Wake-up (#%lu since power-on) =====", (unsigned long)bootCount);
  LOG("Reason: %s", resetReasonStr(esp_reset_reason()));

  SPI.begin(EPD_SCK, -1, EPD_MOSI);
  if (LittleFS.begin(false))      // don't auto-format on failure
    LOG("LittleFS: mounted (%u of %u kB used)",
        (unsigned)(LittleFS.usedBytes() / 1024), (unsigned)(LittleFS.totalBytes() / 1024));
  else
    LOG("LittleFS: mount ERROR (were the images uploaded?)");
  display.init(115200);           // GxEPD2 prints its own messages too (_PowerOn, _Update_Full...)

  bool timeOk = syncTime();
  wifiOff();                      // no need to keep the radio on while drawing (~30 s)

  if (!timeOk) {
    // leave the display alone so it keeps showing the last moon
    LOG("No valid time: the display is not updated, retrying in %ld s", (long)RETRY_SECONDS);
    goToSleep(RETRY_SECONDS);
  }

  time_t now = time(nullptr);
  double age;
  uint8_t idx = moonIndex(now, &age);

  LOG("Local time: %s", fmtLocal(now));
  LOG("UTC time:   %s", fmtUTC(now));
  LOG("Moon: age %.2f days -> image %02u", age, idx);
  if (drawMoon(idx)) LOG("Image %02u shown", idx);
  else               LOG("Display: nothing was drawn, the previous image is kept");

  // Wake up at 02:00 local time the next day. The time is read again because
  // drawing takes tens of seconds on this panel.
  now = time(nullptr);
  tm timeinfo;  localtime_r(&now, &timeinfo);
  timeinfo.tm_mday += 1;  timeinfo.tm_hour = 2;  timeinfo.tm_min = 0;  timeinfo.tm_sec = 0;
  time_t wake = mktime(&timeinfo);

  goToSleep(wake - now);
}

void loop() {}
