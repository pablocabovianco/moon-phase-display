# Moon Phase Display

A decorative smart frame that shows the current moon phase in real time using a 13.3" e-ink display and an ESP32. Low power consumption: the device updates once a day and sleeps the rest of the time.

## How it works

The ESP32 wakes up daily, connects to Wi-Fi to sync the time via NTP, calculates the current lunar phase using the Julian Day algorithm, and displays one of 29 pre-rendered images on the e-ink screen. The image stays visible without any power draw until the next update.

The 29 images were rendered in Blender using real NASA lunar surface textures, processed with Python (Atkinson dithering), and converted to 1-bit BMP for the e-ink display.

---

## Hardware

| Component | Details |
|-----------|---------|
| Microcontroller | ESP32-WROOM-32 |
| Display | Waveshare 13.3" e-ink tri-color — GDEM133Z91 (960×680 px) |
| Resolution | 960×680 px |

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
├── firmware/               Arduino sketch for the ESP32
│   ├── moon_phase_esp32.ino
│   ├── BmpMono.h           BMP 1-bit parser and renderer
│   ├── partitions.csv      Flash partition table (2.6 MB LittleFS)
│   └── data/               29 moon images (moon_01.bmp … moon_29.bmp)
├── scripts/
│   ├── moon_index.py       Lunar phase index calculator (Python)
│   └── moon_dither.py      Image pipeline: contrast → resize → Atkinson dither
├── blender/
│   ├── moon_model.blend    3D moon model
│   └── lunar_maps/         NASA/USGS surface textures (see Credits)
└── LICENSE
```

---

## Setup and flashing

### Requirements

- Arduino IDE 2.x
- ESP32 board package (`espressif/arduino-esp32`)
- Libraries (install via Library Manager):
  - [GxEPD2](https://github.com/ZinggJM/GxEPD2)
  - LittleFS (included with the ESP32 package)
- Python 3 + Pillow (`pip install Pillow`) — only needed to re-run the image pipeline

### Steps

1. **Clone the repository**
   ```bash
   git clone https://github.com/pablocabovianco/lunar-phase-display.git
   ```

2. **Configure Wi-Fi credentials**

   Open `firmware/moon_phase_esp32.ino` and set your network credentials:
   ```cpp
   const char* SSID = "YOUR_WIFI_SSID";
   const char* PASS = "YOUR_WIFI_PASSWORD";
   ```
   Adjust `GMT_OFFSET` for your timezone (default: UTC-3, Buenos Aires).

3. **Upload the filesystem image**

   In Arduino IDE: *Tools → ESP32 Sketch Data Upload* (or use the LittleFS plugin).  
   This uploads the 29 BMP files from `firmware/data/` to the ESP32's flash.

4. **Flash the firmware**

   Select *ESP32 Dev Module* as the board and upload `moon_phase_esp32.ino`.

---

## Image pipeline

The 29 images cover one full lunar cycle (synodic month ≈ 29.53 days). Image 01 is full moon, image 15 is new moon.

```
Blender render (29 PNG frames, 680×960 px)
  ↓  composite with starfield background (not included)
scripts/moon_dither.py
  ↓  contrast ×1.25 → resize to 960×680 → Atkinson dithering → 1-bit PNG
Manual conversion
  ↓  PNG → BMP 1-bit (80 KB each)
firmware/data/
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

## Credits

Lunar surface textures from NASA/USGS:

- **Color map**: [LROC Color Poles](https://astrogeology.usgs.gov/search/map/Moon/LRO/LROC_WAC/Lunar_LRO_LROC-WAC_Mosaic_global_100m_June2013) — `lroc_color_poles_4k.tif`
- **Elevation map (DEM)**: [LDEM 16](https://astrogeology.usgs.gov/search/map/Moon/LRO/LOLA/Lunar_LRO_LOLA_Global_LDEM_118m_Mar2014) — `ldem_16.tif`

---

## License

MIT — see [LICENSE](LICENSE).
