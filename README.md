# Nico — Mobile Version

A custom e-paper "ePhone" built with an ESP32-C3 Super Mini and Waveshare 2.7" e-Paper HAT V2. Features a home launcher with 5 apps: Photo viewer, E-Book reader, Habit tracker, Games (Tic-Tac-Toe, 2048, Minesweeper), and a Stopwatch — all inside a 3D-printed case.

---

## Hardware

| Component | Details |
|---|---|
| MCU | ESP32-C3 Super Mini (QFN32, 4 MB Flash, USB-C) |
| Display | Waveshare 2.7" e-Paper HAT **V2** (SKU 13354, SSD1680, 176×264 px, B/W) |
| Interface | Software SPI (bit-bang) |
| Power | USB-C (5 V) |

> ⚠️ Make sure you have the **V2** (SSD1680), not V1 (SSD1675B) — they use different init sequences.

---

## Wiring

| E-Paper Pin | ESP32-C3 GPIO |
|---|---|
| VCC | 3.3 V |
| GND | GND |
| DIN (MOSI) | GPIO 4 |
| CLK (SCK) | GPIO 6 |
| CS | GPIO 7 |
| DC | GPIO 1 |
| RST | GPIO 2 |
| BUSY | GPIO 3 |

### Buttons (active LOW, internal pull-up)

| Function | GPIO |
|---|---|
| BTN_PREV (◀) | GPIO 5 |
| BTN_NEXT (▶) | GPIO 10 |
| BTN_MODE (⏎ / Back) | GPIO 0 |
| BTN_EXTRA (OK / Action) | GPIO 9 |

---

## Software Setup

### 1. Install PlatformIO

Install [VS Code](https://code.visualstudio.com/) and the [PlatformIO extension](https://platformio.org/install/ide?install=vscode).

### 2. Clone this repo

```bash
git clone https://github.com/gokulraj381/Nico---Mobile-Version.git
cd Nico---Mobile-Version
```

### 3. Create your config file

```bash
cp src/config.h.example src/config.h
```

Edit `src/config.h` and fill in:

```c
#define WIFI_SSID "your_wifi_name"
#define WIFI_PASS "your_wifi_password"
#define TIMEZONE_OFFSET 19800   // seconds from UTC (IST = 19800)

#define HABIT_1 "Your habit 1"
#define HABIT_2 "Your habit 2"
#define HABIT_3 "Your habit 3"
```

### 4. Build and upload firmware

```bash
pio run -t upload
```

### 5. Upload filesystem (books + photos)

```bash
pio run -t uploadfs
```

---

## Adding Your Own Photos

Photos are stored as raw 1-bit binary files (176×264 px = 5 808 bytes each) in `data/images/`.

### Convert an image

```bash
# Install Pillow if needed
pip install Pillow

# Convert your image → data/images/1.bin
python tools/img2epd.py your_photo.jpg data/images/1.bin
```

Add multiple photos as `1.bin`, `2.bin`, `3.bin` … The device scans the folder automatically.

After adding images, re-upload the filesystem:

```bash
pio run -t uploadfs
```

---

## Adding E-Books

Drop any plain `.txt` file into `data/books/` then re-upload the filesystem.

```bash
pio run -t uploadfs
```

Books are displayed page by page. BTN_NEXT / BTN_PREV turn pages.

---

## App Modes

| App | Icon | Controls |
|---|---|---|
| **Photos** | Camera | ◀ / ▶ browse, MODE back |
| **E-Book** | Book | ▶ select, ◀ / ▶ page turn, MODE back |
| **Habits** | Checkmark | ▶ next habit, ◀ prev, OK toggle, MODE calendar/back |
| **Games** | Joystick | Tic-Tac-Toe, 2048, Minesweeper |
| **Stopwatch** | Watch | OK start/stop, ▶ lap, ◀ reset, MODE back |

Home screen navigation: ◀ / ▶ to cycle icons, OK to open, MODE unused on home.

---

## Intro Animation

On boot the device:
1. Connects to WiFi and syncs time via NTP
2. Plays a 2-frame "Nico" splash screen
3. Goes to the home launcher

If WiFi is unavailable the clock shows `--:--` until the next boot with WiFi.

---

## 3D Printed Case

The case files are in the repo root:

| File | Description |
|---|---|
| `front_case.scad` | OpenSCAD source — front panel with screen window & button holes |
| `front_case_fit_check.scad` | OpenSCAD source — layout / alignment check version |
| `front_case_FINAL.stl` | Print-ready front panel |
| `front_case_fit_check_FINAL.stl` | Print-ready fit-check version |

### Print settings (recommended)

| Setting | Value |
|---|---|
| Layer height | 0.2 mm |
| Infill | 20 % |
| Supports | No |
| Material | PLA or PETG |

Open `front_case.scad` in [OpenSCAD](https://openscad.org/) to adjust dimensions and re-export.

---

## Project Structure

```
Nico---Mobile-Version/
├── src/
│   ├── main.cpp          # All firmware
│   ├── config.h          # Your credentials (gitignored)
│   └── config.h.example  # Template — copy to config.h
├── data/
│   ├── books/            # .txt e-books
│   └── images/           # .bin photos (gitignored, add your own)
├── tools/
│   ├── img2epd.py        # Image → .bin converter
│   └── download_portraits.py
├── front_case.scad       # 3D case source
├── front_case_FINAL.stl  # 3D case ready to print
├── platformio.ini        # PlatformIO build config
└── GUIDE.md              # Low-level e-paper driver notes
```

---

## Dependencies

Declared in `platformio.ini`, installed automatically by PlatformIO:

- [Adafruit GFX Library](https://github.com/adafruit/Adafruit-GFX-Library)
- LittleFS (bundled with ESP32 Arduino core)
- Preferences (bundled with ESP32 Arduino core)
- WiFi (bundled with ESP32 Arduino core)

---

## License

MIT — free to use, modify, and distribute.
