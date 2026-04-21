#pragma once
#include <FS.h>
#include <GxEPD2.h>

// ── helpers para leer valores little-endian ─────────────────────────
static inline uint16_t rd16(File &f)
{
  uint16_t v = f.read();           // LSB
  v |= uint16_t(f.read()) << 8;    // MSB
  return v;
}
static inline uint32_t rd32(File &f)
{
  uint32_t v = f.read();
  v |= uint32_t(f.read()) << 8;
  v |= uint32_t(f.read()) << 16;
  v |= uint32_t(f.read()) << 24;
  return v;
}

// ── dibuja BMP monocromo (1-bit) en (x0,y0) ─────────────────────────
//  • display   → referencia a tu objeto GxEPD2
//  • file      → fichero ya abierto (LittleFS/SPIFFS/SD)
//  • redLayer  → true = dibuja en rojo, false = negro
//  • invert    → true = invierte b/n
template<typename DISP>
bool drawBmpMono(DISP &display, File &file,
                 int16_t x0, int16_t y0,
                 bool redLayer = false, bool invert = false)
{
  if (!file) return false;
  if (rd16(file) != 0x4D42) return false;   // firma “BM”

  rd32(file);          // file size
  rd32(file);          // reserved
  uint32_t dataOff = rd32(file);

  rd32(file);          // DIB header size
  int32_t  w  = int32_t(rd32(file));
  int32_t  h  = int32_t(rd32(file));
  bool flip  = h > 0;                      // BMP almacenado de abajo-arriba
  if (!flip) h = -h;

  if (rd16(file) != 1)  return false;      // planes
  uint16_t bpp = rd16(file);
  if (bpp != 1)        return false;       // solo 1-bit soportado
  rd32(file);                             // compression (0)

  uint32_t rowBytes = ((w + 31) / 32) * 4;  // filas alineadas a 4 bytes
  file.seek(dataOff);

  // recorta fuera de pantalla
  if (x0 < 0) { w += x0; x0 = 0; }
  if (y0 < 0) { h += y0; y0 = 0; }
  if (x0 + w > display.width())  w = display.width()  - x0;
  if (y0 + h > display.height()) h = display.height() - y0;
  if (w <= 0 || h <= 0) return false;

  display.setPartialWindow(x0, y0, w, h);
  display.firstPage();
  do {
    for (int32_t row = 0; row < h; row++) {
      uint32_t pos = dataOff + (flip ? (h - 1 - row) : row) * rowBytes;
      file.seek(pos);
      for (int32_t col = 0; col < w; col += 8) {
        uint8_t byte = file.read();
        for (int bit = 0; bit < 8 && (col + bit) < w; bit++) {
          bool pix = byte & (0x80 >> bit);
          if (invert) pix = !pix;
          if (pix) {
            display.drawPixel(x0 + col + bit,
                              y0 + row,
                              redLayer ? GxEPD_RED : GxEPD_BLACK);
          }
        }
      }
    }
  } while (display.nextPage());

  return true;
}
