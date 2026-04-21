/********** 13.3" e-Paper Fases Lunares  **********
 *  ESP32 Dev Module  |  LittleFS + GxEPD2 (tri-color)
 *  Buffer parcial: 160 líneas  (≈38 kB RAM)
 ***************************************************/
#include <WiFi.h>
#include <time.h>
#include <LittleFS.h>

#include <SPI.h>
#include <GxEPD2_3C.h>
#include <gdem3c/GxEPD2_1330c_GDEM133Z91.h>
#include "BmpMono.h"

// ---------- Pines del HAT ----------
#define EPD_SCK   13
#define EPD_MOSI  14
#define EPD_CS     5
#define EPD_BUSY  25
#define EPD_RST   26
#define EPD_DC    27
#define EPD_PWR   32          // booster EN

// ---------- Wi-Fi / NTP ----------
const char* SSID = "YOUR_WIFI_SSID";         // ← configurar antes de flashear
const char* PASS = "YOUR_WIFI_PASSWORD";     // ← configurar antes de flashear
const int   GMT_OFFSET = -3 * 3600;   // Buenos Aires (UTC-3)

// ---------- Objeto display ----------
GxEPD2_3C<
  GxEPD2_1330c_GDEM133Z91,
  160> display(GxEPD2_1330c_GDEM133Z91(EPD_CS, EPD_DC, EPD_RST, EPD_BUSY));

// ---------- Algoritmo de fase lunar ----------
#include <cmath>
//--------------------------------------------------------------------
// Conversión Unix-time → Día Juliano (referencia 1970-01-01 00:00 UTC)
//--------------------------------------------------------------------
static inline double julianDay(time_t tUTC)
{
  //  Unix epoch (2440587.5 JD) -> cada día son 86400 s
  return double(tUTC) / 86400.0 + 2440587.5;
}

//--------------------------------------------------------------------
// Índice de imagen 1-29, comenzando en la Luna llena (imagen 01)
//--------------------------------------------------------------------
uint8_t moonIndex(time_t tUTC)
{
  constexpr double SYNODIC_MONTH = 29.530588853;          // días
  constexpr double HALF_CYCLE    = SYNODIC_MONTH / 2.0;   // 14.7652944
  constexpr double STEP          = SYNODIC_MONTH / 29.0;  // 1.01829617
  constexpr double JD_NEW_2000   = 2460851.93819;         // 2025-06-25 10:31 UTC

  double age = fmod(julianDay(tUTC) - JD_NEW_2000, SYNODIC_MONTH);
  if (age < 0) age += SYNODIC_MONTH;        // asegura 0…29.53

  double shifted = age + HALF_CYCLE;        // 0 → Luna llena
  int index = (int)(shifted / STEP) + 1;    // 1-29 empezando llena
  index = (index - 1) % 29 + 1;             // normaliza por si STEP redondea

  return (uint8_t)index;
}


// ---------- Funciones ----------
void wifiAndTime()
{
  WiFi.mode(WIFI_STA);
  WiFi.begin(SSID, PASS);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 8000) delay(200);

  configTime(GMT_OFFSET, 0, "pool.ntp.org", "time.nist.gov");
  while (time(nullptr) < 1609459200) delay(200);     // espera fecha ≥2021
}

void drawMoon(uint8_t idx)
{
  char name[24];
  //bn
  sprintf(name, "/moon_%02u.bmp", idx);
  if (File f = LittleFS.open(name, "r")) {
    drawBmpMono(display, f, 0, 0, false, true);
    f.close();
  }
  //opcional rojo
  sprintf(name, "/moon_%02u_r.bmp", idx);
  if (File fr = LittleFS.open(name, "r")) {
    drawBmpMono(display, fr, 0, 0, true, true);
    fr.close();
  }
}

void setup()
{
  Serial.begin(115200);
  pinMode(EPD_PWR, OUTPUT);       digitalWrite(EPD_PWR, HIGH);
  SPI.begin(EPD_SCK, -1, EPD_MOSI);
  LittleFS.begin(false);          // formatea manual si da error
  display.init(115200);

  wifiAndTime();                  // ajusta reloj vía NTP
  time_t now = time(nullptr);
  uint8_t idx = moonIndex(now);

  Serial.printf("Fecha UTC: %s  ->  imagen %u\n", ctime(&now), idx);
  drawMoon(idx);

  // Ahorro de energía
  display.hibernate();
  digitalWrite(EPD_PWR, LOW);
  WiFi.disconnect(true, true);
  WiFi.mode(WIFI_OFF);

  // Programa despertador: a las 02:00 locales del día siguiente
  tm timeinfo;  localtime_r(&now, &timeinfo);
  timeinfo.tm_mday += 1;  timeinfo.tm_hour = 2;  timeinfo.tm_min = 0;  timeinfo.tm_sec = 0;
  time_t wake = mktime(&timeinfo);
  uint64_t microsToWake = (wake - now) * 1000000ULL;

  esp_sleep_enable_timer_wakeup(microsToWake);
  esp_deep_sleep_start();
}

void loop() {}
