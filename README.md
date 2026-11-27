# Moon Phase Display

A decorative smart frame that shows the current moon phase in real time using a 13.3" e-ink display and an ESP32. Low power consumption: the device updates once a day and sleeps the rest of the time.

## How it works

The ESP32 wakes up daily, connects to Wi-Fi to sync the time via NTP, calculates the current lunar phase using the Julian Day algorithm, and displays one of 29 pre-rendered images on the e-ink screen. The image stays visible without any power draw until the next update.

- Wakes up every day at **02:00 local time** and goes back to deep sleep right after drawing.
- Wi-Fi and NTP have timeouts (10 s each). If the network is unavailable, the time kept by the ESP32's RTC is used (valid only if it was synced before and power was not lost).
- If there is no valid time at all, the display is **not** touched (it keeps showing the last moon) and the ESP32 retries in 1 hour.
- A full refresh of the panel takes **22 s** for black and white images and **34 s** when there is a red layer (measured: 22.06 s and 34.28 s, repeatable to the millisecond).

The 29 images were rendered in Blender using real NASA lunar surface textures, processed with Python (Atkinson dithering), and compressed with zlib: the 29 images take 275 KB of flash instead of 2.3 MB.

---

## Hardware

| Component | Details |
|-----------|---------|
| Microcontroller | ESP32-WROOM-32 |
| Display | Waveshare 13.3inch e-Paper HAT (B), black/white/red — GxEPD2 driver `GDEM133Z91` (960×680 px) |

### Wiring (ESP32 → e-ink HAT)

| ESP32 GPIO | HAT pin |
|------------|---------|
| 13 (SCK)   | CLK     |
| 14 (MOSI)  | DIN     |
| 5           | CS      |
| 25          | BUSY    |
| 26          | RST     |
| 27          | DC      |
| 32          | PWR     |

---

## Repository structure

```
├── firmware/
│   └── moon_phase_esp32/       Arduino sketch for the ESP32
│       ├── moon_phase_esp32.ino
│       ├── ZbmImage.h          Reader for the compressed images
│       ├── secrets.example.h   Wi-Fi credentials template (copy to secrets.h)
│       ├── partitions.csv      Flash partition table (2.6 MB LittleFS)
│       └── data/               29 compressed moon images (moon_01.zbm … moon_29.zbm)
├── assets/
│   └── moons/              Source images, 1-bit BMP (moon_01.bmp … moon_29.bmp)
├── scripts/
│   ├── moon_index.py       Lunar phase index calculator (Python)
│   ├── moon_dither.py      Contrast → resize → Atkinson dithering
│   └── convert_images.py   Black and white images → compressed .zbm files
├── blender/
│   ├── moon_model.blend    3D moon model
│   └── lunar_maps/         NASA/USGS surface textures (see Credits)
└── LICENSE
```

---

## Setup and flashing

### Requirements

- Arduino IDE 2.x
- ESP32 board package (`espressif/arduino-esp32`) **3.x** (tested with 3.3.0)
- [arduino-littlefs-upload](https://github.com/earlephilhower/arduino-littlefs-upload) plugin, to upload the images
- Libraries (install via Library Manager):
  - [GxEPD2](https://github.com/ZinggJM/GxEPD2)
  - LittleFS (included with the ESP32 package)
- Python 3 + Pillow and NumPy (`pip install Pillow numpy`) — only needed to change the images

### Steps

1. **Clone the repository**
   ```bash
   git clone https://github.com/pablocabovianco/moon-phase-display.git
   ```

2. **Configure Wi-Fi credentials**

   Copy `firmware/moon_phase_esp32/secrets.example.h` to `secrets.h` in the same folder and set your network credentials:
   ```cpp
   #define WIFI_SSID "YOUR_WIFI_SSID"
   #define WIFI_PASS "YOUR_WIFI_PASSWORD"
   ```
   `secrets.h` is listed in `.gitignore`, so your credentials are never committed. The sketch won't compile without it.

   Adjust `GMT_OFFSET` in `moon_phase_esp32.ino` for your timezone (default: UTC-3, Buenos Aires).

3. **Upload the filesystem image**

   Open `firmware/moon_phase_esp32/moon_phase_esp32.ino` in Arduino IDE, close the Serial Monitor (it holds the port), then press `Ctrl+Shift+P` → **Upload LittleFS to Pico/ESP8266/ESP32**.  
   This uploads the 29 `.zbm` files from `data/` to the ESP32's flash. It replaces the whole LittleFS content but doesn't touch the firmware.

4. **Flash the firmware**

   Select *ESP32 Dev Module* as the board, set *Tools → Flash Mode* to **DIO**, and upload the sketch.  
   The `partitions.csv` in the sketch folder is picked up automatically by the ESP32 core.

---

## Image pipeline

The 29 images cover one full lunar cycle (synodic month ≈ 29.53 days). Image 01 is full moon, image 15 is new moon.

```
Blender render (29 PNG frames, 680×960 px)
  ↓  composite with starfield background (not included)
scripts/moon_dither.py
  ↓  contrast ×1.25 → resize → Atkinson dithering → 1-bit image (kept in assets/moons/)
scripts/convert_images.py
  ↓  rotate portrait images to 960×680 → zlib → .zbm (2–16 KB each)
firmware/moon_phase_esp32/data/
  ↓  LittleFS on ESP32
Waveshare 13.3" e-ink display
```

To re-run the image pipeline from the Blender renders:

```bash
python scripts/moon_dither.py \
  --inputdir <input_folder> \
  --outdir <output_folder> \
  --resize 960x680 \
  --contrast 1.25
```

To convert the images for the firmware:

```bash
python scripts/convert_images.py assets/moons --outdir firmware/moon_phase_esp32/data
```

### Using your own images

No firmware changes are needed as long as the source images meet these requirements:

| Requirement | Details |
|-------------|---------|
| Size | **680×960** (portrait, as the frame hangs) or **960×680** (the panel's native orientation). Portrait images are rotated 90° clockwise by the script |
| Colors | **Black and white only**, any format Pillow reads (PNG, BMP...). Gray levels are rejected: dither them first |
| Ink | Black pixels are drawn; white pixels are left blank. The palette order doesn't matter |
| Names | `moon_01` … `moon_29`. Image 01 is the full moon, image 15 the new moon |
| Red layer (optional) | `moon_XX_r`, same requirements; its black pixels are drawn in red, on top of the black layer |

The `.zbm` format is documented at the top of `scripts/convert_images.py`.

---

## Lunar phase algorithm

The firmware calculates the moon phase using the Julian Day Number. A reference new moon epoch is hardcoded (`JD = 2460851.93819`, corresponding to June 25, 2025 at 10:31 UTC). The elapsed time modulo the synodic month (29.5306 days) gives the current lunar age, which maps to one of 29 image indices.

```cpp
double age    = fmod(julianDay(now) - JD_NEW_2000, SYNODIC_MONTH);
double shifted = age + HALF_CYCLE;   // shift so index 1 = full moon
int    index  = (int)(shifted / STEP) + 1;  // 1–29
```

The same algorithm is available as a standalone Python script in `scripts/moon_index.py`.

---

## Troubleshooting

- **Serial log**: the firmware prints a timestamped log at 115200 baud (reset reason, Wi-Fi/NTP timings, image, drawing and refresh time, next wake-up).
- **`Image: /moon_XX.zbm: could not open`**: the images weren't uploaded to LittleFS, or `data/` still has the old BMP files (upload again after converting).
- **`Busy Timeout!`**: GxEPD2 waits at most 25 s for the panel's BUSY signal. A black and white refresh takes 22 s, but with a red layer it takes 34 s, and the refresh is cut short when the wait expires. The sketch raises the limit to 60 s (`EPD_BUSY_TIMEOUT_MS`) through a driver subclass, without modifying the library. A high limit costs nothing as long as BUSY works, since the wait ends as soon as the panel releases it. If you do see the message, check the BUSY wiring.
- **Boot loop after flashing**: set *Flash Mode* to DIO (QIO caused a reboot loop with core 3.3.0).
- **Panel care** (Waveshare recommendation): wait at least 3 minutes between refreshes when testing, and refresh tri-color panels at least once every 24 h.

---

## Credits

Lunar surface textures from NASA/USGS:

- **Color map**: [LROC Color Poles](https://astrogeology.usgs.gov/search/map/Moon/LRO/LROC_WAC/Lunar_LRO_LROC-WAC_Mosaic_global_100m_June2013) — `lroc_color_poles_4k.tif`
- **Elevation map (DEM)**: [LDEM 16](https://astrogeology.usgs.gov/search/map/Moon/LRO/LOLA/Lunar_LRO_LOLA_Global_LDEM_118m_Mar2014) — `ldem_16.tif`

---

## License

MIT — see [LICENSE](LICENSE).
