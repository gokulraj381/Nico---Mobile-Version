# Waveshare 2.7" E-Paper HAT V2 + ESP32-C3 Super Mini — Guide

## Hardware

| Component | Details |
|-----------|---------|
| Display | Waveshare 2.7" e-Paper HAT V2 (SKU 13354) |
| Controller | SSD1680 (NOT SSD1675B — V1 uses SSD1675B) |
| Resolution | 176 × 264 pixels, B/W |
| Refresh | ~1.8 seconds (full refresh) |
| MCU | ESP32-C3 Super Mini (QFN32, 4MB Flash) |
| Interface | Software SPI (bit-bang) |

## Wiring

| E-Paper Pin | ESP32-C3 GPIO | Wire Color (typical) |
|-------------|---------------|---------------------|
| VCC | 3.3V | Red |
| GND | GND | Black |
| DIN (MOSI) | GPIO4 | Blue |
| CLK (SCK) | GPIO6 | Yellow |
| CS | GPIO7 | Orange |
| DC | GPIO1 | Green |
| RST | GPIO2 | White |
| BUSY | GPIO3 | Purple |

> **Why software SPI?** GPIO7 is the ESP32-C3's default hardware SPI MOSI pin. Using it as CS conflicts with the SPI peripheral, so we bit-bang instead.

## PlatformIO Configuration

```ini
; platformio.ini
[env:esp32c3]
platform = espressif32
board = esp32-c3-devkitm-1
framework = arduino
monitor_speed = 115200
build_flags =
    -DARDUINO_USB_MODE=1
    -DARDUINO_USB_CDC_ON_BOOT=1
lib_deps =
    adafruit/Adafruit GFX Library@^1.11.9
```

The USB flags enable Serial output over the USB-C port (ESP32-C3 Super Mini uses USB-Serial/JTAG mode).

## Critical Lessons Learned

### 1. SSD1680 vs SSD1675B
The V2 display (SKU 13354) uses the **SSD1680** controller. All SSD1675B commands (0x04 Power On, 0x0C Booster, 0x2C VCOM, 0x3A Dummy Line, 0x3B Gate Time) will be silently ignored or corrupt the display state.

### 2. Minimal Init is Essential
Do NOT send these commands — they corrupt the RAM X addressing:
- `0x01` (Driver Output Control)
- `0x21` (Display Update Control 1)  
- `0x44` (Set RAM X Address Start/End)
- `0x4E` (Set RAM X Address Counter)

The SSD1680's **defaults after SW Reset** are correct for this display. Only set:
- `0x45` — RAM Y address window
- `0x4F` — RAM Y counter
- `0x11` — Data Entry Mode

### 3. Data Entry Mode 0x03
- AM=0: X address increments first (left to right across a row)
- ID1=1: Y increments (top to bottom)
- ID0=1: X increments (left to right)
- Row stride: 22 bytes (176 pixels / 8)
- Total buffer: 5808 bytes (22 × 264)

### 4. Display Refresh Command
Use `0xF7` for Display Update Control 2 (full refresh with OTP LUT):
```
Command 0x22, Data 0xF7
Command 0x20 (Master Activation)
Wait BUSY low (~1.8 seconds)
```

## Complete Working Code

```cpp
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Fonts/FreeMonoBold12pt7b.h>

// Pin definitions
#define EPD_CS   7
#define EPD_DC   1
#define EPD_RST  2
#define EPD_BUSY 3
#define EPD_MOSI 4
#define EPD_CLK  6

#define EPD_WIDTH  176
#define EPD_HEIGHT 264
#define BUF_SIZE ((EPD_WIDTH / 8) * EPD_HEIGHT)  // 5808 bytes

uint8_t framebuffer[BUF_SIZE];

// --- GFX Canvas (writes to framebuffer) ---
class EPD_Canvas : public Adafruit_GFX {
public:
    EPD_Canvas() : Adafruit_GFX(EPD_WIDTH, EPD_HEIGHT) {}

    void drawPixel(int16_t x, int16_t y, uint16_t color) override {
        if (x < 0 || x >= EPD_WIDTH || y < 0 || y >= EPD_HEIGHT) return;
        uint16_t idx = y * (EPD_WIDTH / 8) + x / 8;
        uint8_t bit = 7 - (x % 8);
        if (color == 0)  // BLACK
            framebuffer[idx] &= ~(1 << bit);
        else             // WHITE
            framebuffer[idx] |= (1 << bit);
    }
};

EPD_Canvas canvas;

// --- Software SPI (bit-bang, SPI Mode 0) ---
void spi_write(uint8_t data) {
    for (int i = 7; i >= 0; i--) {
        digitalWrite(EPD_CLK, LOW);
        digitalWrite(EPD_MOSI, (data >> i) & 1);
        delayMicroseconds(2);
        digitalWrite(EPD_CLK, HIGH);
        delayMicroseconds(2);
    }
    digitalWrite(EPD_CLK, LOW);
}

void epd_command(uint8_t cmd) {
    digitalWrite(EPD_DC, LOW);
    digitalWrite(EPD_CS, LOW);
    spi_write(cmd);
    digitalWrite(EPD_CS, HIGH);
}

void epd_data(uint8_t dat) {
    digitalWrite(EPD_DC, HIGH);
    digitalWrite(EPD_CS, LOW);
    spi_write(dat);
    digitalWrite(EPD_CS, HIGH);
}

bool waitBusy(unsigned long timeout_ms = 10000) {
    delay(5);
    unsigned long start = millis();
    while (digitalRead(EPD_BUSY) == HIGH) {
        if (millis() - start > timeout_ms) return false;
        delay(10);
    }
    return true;
}

// --- Display Driver ---
void epd_init() {
    // Hardware reset
    digitalWrite(EPD_RST, HIGH); delay(20);
    digitalWrite(EPD_RST, LOW);  delay(2);
    digitalWrite(EPD_RST, HIGH); delay(20);
    waitBusy();

    // Software reset
    epd_command(0x12);
    delay(20);
    waitBusy();

    // MINIMAL init — only Y window + data entry mode
    epd_command(0x45);      // RAM Y start/end
    epd_data(0x00);         // Y start = 0
    epd_data(0x00);
    epd_data(0x07);         // Y end = 263 (0x107)
    epd_data(0x01);

    epd_command(0x4F);      // RAM Y counter = 0
    epd_data(0x00);
    epd_data(0x00);

    epd_command(0x11);      // Data Entry Mode
    epd_data(0x03);         // X inc, Y inc
}

void epd_display(uint8_t* buf, int len) {
    epd_command(0x24);      // Write B/W RAM
    digitalWrite(EPD_DC, HIGH);
    digitalWrite(EPD_CS, LOW);
    for (int i = 0; i < len; i++) {
        spi_write(buf[i]);
    }
    digitalWrite(EPD_CS, HIGH);
}

void epd_refresh() {
    epd_command(0x22);
    epd_data(0xF7);         // Full update sequence
    epd_command(0x20);      // Master Activation
    waitBusy(15000);        // Wait ~1.8s for refresh
}

void epd_sleep() {
    epd_command(0x10);      // Deep Sleep Mode
    epd_data(0x01);
}

// --- Main ---
void setup() {
    // Configure pins
    pinMode(EPD_CS, OUTPUT);   digitalWrite(EPD_CS, HIGH);
    pinMode(EPD_DC, OUTPUT);
    pinMode(EPD_RST, OUTPUT);  digitalWrite(EPD_RST, HIGH);
    pinMode(EPD_MOSI, OUTPUT);
    pinMode(EPD_CLK, OUTPUT);  digitalWrite(EPD_CLK, LOW);
    pinMode(EPD_BUSY, INPUT);

    Serial.begin(115200);
    delay(2000);

    epd_init();

    // Clear buffer to white
    memset(framebuffer, 0xFF, BUF_SIZE);

    // Draw with Adafruit GFX (176×264 portrait)
    canvas.setFont(&FreeMonoBold12pt7b);
    canvas.setTextColor(0);     // 0 = BLACK
    canvas.setCursor(10, 50);
    canvas.print("Hello");
    canvas.setCursor(10, 80);
    canvas.print("World!");

    // Send and refresh
    epd_display(framebuffer, BUF_SIZE);
    epd_refresh();
    epd_sleep();
}

void loop() {
    delay(10000);
}
```

## How to Use

1. **Clear buffer:** `memset(framebuffer, 0xFF, BUF_SIZE);`
2. **Draw:** Use `canvas` (Adafruit GFX) — all standard functions work:
   - `canvas.drawPixel(x, y, color)` — 0=black, 1=white
   - `canvas.print("text")` — with `setCursor()` and `setFont()`
   - `canvas.drawLine()`, `drawRect()`, `fillRect()`, `drawCircle()`, etc.
   - `canvas.drawBitmap()` for images
3. **Send to display:** `epd_display(framebuffer, BUF_SIZE);`
4. **Refresh:** `epd_refresh();` (takes ~1.8 seconds)
5. **Sleep:** `epd_sleep();` — always sleep after refresh to protect the display

## Framebuffer Layout

```
Byte index = y * 22 + x / 8
Bit position = 7 - (x % 8)     (MSB = leftmost pixel)

Bit = 1 → white pixel
Bit = 0 → black pixel

Row 0 = bytes [0..21]     → top of display (with connector at bottom)
Row 263 = bytes [5786..5807] → bottom of display
```

## Available Fonts (Adafruit GFX)

```cpp
#include <Fonts/FreeMonoBold9pt7b.h>   // small monospace
#include <Fonts/FreeMonoBold12pt7b.h>  // medium monospace
#include <Fonts/FreeMonoBold18pt7b.h>  // large monospace
#include <Fonts/FreeSansBold12pt7b.h>  // sans-serif
#include <Fonts/FreeSerifBold12pt7b.h> // serif

canvas.setFont(&FreeMonoBold12pt7b);   // set custom font
canvas.setFont(NULL);                   // built-in 5×7 font
canvas.setTextSize(2);                  // scale factor (1-4)
```

## Troubleshooting

| Symptom | Cause | Fix |
|---------|-------|-----|
| Blank display | Wrong controller commands (SSD1675B) | Use SSD1680 commands only |
| Scrambled noise | Extra init commands (0x01, 0x44, etc.) | Use minimal init |
| Horizontal stripes | Wrong RAM X window | Remove 0x44 command |
| No BUSY response | Wiring issue or wrong reset sequence | Check RST/BUSY pins |
| Port busy on upload | Serial monitor holding COM port | Kill monitor first |
