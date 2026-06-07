// E-Paper 2.7" V2 (SSD1680) - E-Book Reader + Motivational Quotes
// ESP32-C3 Super Mini + Software SPI + LittleFS
// Modes: QUOTES (motivational quotes) | EBOOK (read .txt books)
// KEY1=Prev  KEY2=Next  KEY3=Switch Mode  KEY4=Open/Action

#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <time.h>
#include <vector>
#include <algorithm>
#include "config.h"

// ============================================
// WIRING (E-Paper):
//   DIN (MOSI) → GPIO4
//   CLK (SCK)  → GPIO6
//   CS         → GPIO7
//   DC         → GPIO1
//   RST        → GPIO2
//   BUSY       → GPIO3
// ============================================

#define EPD_CS   7
#define EPD_DC   1
#define EPD_RST  2
#define EPD_BUSY 3
#define EPD_MOSI 4
#define EPD_CLK  6
#define LED_PIN  8

// ============================================
// BUTTONS (active LOW, internal pull-up)
// ============================================
#define BTN_PREV   5   // KEY2 - Previous
#define BTN_NEXT   10  // KEY4 - Next
#define BTN_MODE   0   // KEY1 - Switch mode
#define BTN_EXTRA  9   // KEY3 - Extra (open book, etc.)

#define EPD_WIDTH  176
#define EPD_HEIGHT 264

// Frame buffer
#define BUF_SIZE ((EPD_WIDTH / 8) * EPD_HEIGHT)
uint8_t framebuffer[BUF_SIZE];
uint8_t oldFramebuffer[BUF_SIZE];

// GFX canvas
class EPD_Canvas : public Adafruit_GFX {
public:
    EPD_Canvas() : Adafruit_GFX(EPD_WIDTH, EPD_HEIGHT) {}
    void drawPixel(int16_t x, int16_t y, uint16_t color) override {
        if (x < 0 || x >= EPD_WIDTH || y < 0 || y >= EPD_HEIGHT) return;
        uint16_t idx = y * (EPD_WIDTH / 8) + x / 8;
        uint8_t bit = 7 - (x % 8);
        if (color == 0) framebuffer[idx] &= ~(1 << bit);
        else framebuffer[idx] |= (1 << bit);
    }
};

EPD_Canvas canvas;
Preferences prefs;

// ==================== APP STATE ====================

enum AppMode { MODE_HOME, MODE_PHOTO, MODE_EBOOK_LIST, MODE_EBOOK_READ, MODE_HABIT,
               MODE_GAMES_MENU, MODE_GAME_TTT, MODE_GAME_2048, MODE_GAME_MINES, MODE_STOPWATCH };
AppMode appMode = MODE_HOME;
int homeSelection = 0;  // 0=Photos, 1=E-Book, 2=Habits, 3=Games, 4=Stopwatch
int gameMenuSelection = 0;

// Tic-Tac-Toe state
int tttBoard[9];         // 0=empty, 1=X(player), 2=O(AI)
int tttCursor = 0;       // 0-8
bool tttGameOver = false;
int tttWinner = 0;       // 0=draw, 1=player, 2=AI

// 2048 state
int grid2048[4][4];
int score2048 = 0;
bool game2048Over = false;
int moveDir = 0;         // 0=up, 1=right, 2=down, 3=left (cycles with PREV/NEXT)

// Stopwatch state
bool swRunning = false;
unsigned long swStartTime = 0;
unsigned long swElapsed = 0;
#define SW_MAX_LAPS 4
unsigned long swLaps[SW_MAX_LAPS];
int swLapCount = 0;
unsigned long swLastRefresh = 0;

// Minesweeper state
#define MINE_W 8
#define MINE_H 10
#define MINE_COUNT 10
int mineField[MINE_H][MINE_W];    // -1=mine, 0-8=adjacent count
bool mineRevealed[MINE_H][MINE_W];
bool mineFlagged[MINE_H][MINE_W];
int mineCurX = 0, mineCurY = 0;
bool mineGameOver = false;
bool mineWon = false;

// Habit Tracker state
#define NUM_HABITS 3
const char* habitNames[NUM_HABITS] = {HABIT_1, HABIT_2, HABIT_3};
uint32_t habitBits[NUM_HABITS] = {0, 0, 0};  // bitmask per habit: bit0=day1...
int habitCursor = 0;           // currently selected habit (0-2)
bool habitShowCal = false;     // true = show calendar summary
int habitMonth = 0;            // 0-11
int habitYear = 2026;

// E-Book state
std::vector<String> bookFiles;
int currentBookIndex = 0;
int currentPage = 0;
int totalPages = 0;
std::vector<uint32_t> pageOffsets;

// Photo state
std::vector<String> photoFiles;
int currentPhotoIndex = 0;

// Debounce
#define DEBOUNCE_MS 300
uint8_t btnPins[] = {BTN_PREV, BTN_NEXT, BTN_MODE, BTN_EXTRA};
bool btnLastState[4] = {HIGH, HIGH, HIGH, HIGH};
unsigned long btnLastChange[4] = {0, 0, 0, 0};

// Forward declarations
bool buttonPressed(int pin);

// ==================== SOFTWARE SPI ====================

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

// ==================== EPD DRIVER ====================

void epd_init() {
    digitalWrite(EPD_RST, HIGH); delay(20);
    digitalWrite(EPD_RST, LOW);  delay(2);
    digitalWrite(EPD_RST, HIGH); delay(20);
    waitBusy();

    epd_command(0x12); // SW Reset
    delay(20);
    waitBusy();

    epd_command(0x45); // RAM Y start/end
    epd_data(0x00);
    epd_data(0x00);
    epd_data(0x07);    // 263 & 0xFF
    epd_data(0x01);    // 263 >> 8

    epd_command(0x4F); // RAM Y counter
    epd_data(0x00);
    epd_data(0x00);

    epd_command(0x11); // Data Entry Mode
    epd_data(0x03);    // X inc, Y inc
}

void epd_display() {
    epd_command(0x24);
    digitalWrite(EPD_DC, HIGH);
    digitalWrite(EPD_CS, LOW);
    for (int i = 0; i < BUF_SIZE; i++) {
        spi_write(framebuffer[i]);
    }
    digitalWrite(EPD_CS, HIGH);
}

void epd_refresh(bool partial = false) {
    epd_command(0x22);
    epd_data(partial ? 0xFF : 0xF7);
    epd_command(0x20);
    waitBusy(15000);
}

void epd_writeOldData() {
    epd_command(0x26);
    digitalWrite(EPD_DC, HIGH);
    digitalWrite(EPD_CS, LOW);
    for (int i = 0; i < BUF_SIZE; i++) {
        spi_write(oldFramebuffer[i]);
    }
    digitalWrite(EPD_CS, HIGH);
}

void epd_sleep() {
    epd_command(0x10);
    epd_data(0x01);
}

void updateScreen(bool partial = false) {
    epd_init();
    if (partial) {
        epd_writeOldData();
    }
    epd_display();
    epd_refresh(partial);
    memcpy(oldFramebuffer, framebuffer, BUF_SIZE);
    epd_sleep();
}

// ==================== HOME SCREEN ====================

// Draw a camera icon (Photos)
void drawIconPhoto(int cx, int cy, uint16_t col) {
    uint16_t inner = col == 0 ? 1 : 0;
    // Camera body
    canvas.fillRoundRect(cx - 14, cy - 6, 28, 20, 3, col);
    // Viewfinder bump
    canvas.fillRect(cx - 5, cy - 11, 10, 6, col);
    // Lens
    canvas.fillCircle(cx, cy + 3, 7, inner);
    canvas.fillCircle(cx, cy + 3, 4, col);
}

// Draw an open book icon (E-Book)
void drawIconBook(int cx, int cy, uint16_t col) {
    // Left page
    canvas.fillRect(cx - 14, cy - 10, 13, 20, col);
    // Right page
    canvas.fillRect(cx + 1, cy - 10, 13, 20, col);
    // Spine
    canvas.drawFastVLine(cx, cy - 12, 24, col);
    // Page lines
    uint16_t inner = col == 0 ? 1 : 0;
    for (int i = 0; i < 4; i++) {
        canvas.drawFastHLine(cx - 12, cy - 6 + i * 5, 9, inner);
        canvas.drawFastHLine(cx + 3, cy - 6 + i * 5, 9, inner);
    }
}

// Draw a checkbox/habit icon (Habits)
void drawIconHabits(int cx, int cy, uint16_t col) {
    // 2x2 grid of checkboxes
    int sz = 9;
    int gap = 3;
    int ox = cx - sz - gap / 2;
    int oy = cy - sz - gap / 2;
    for (int r = 0; r < 2; r++) {
        for (int c = 0; c < 2; c++) {
            int bx = ox + c * (sz + gap);
            int by = oy + r * (sz + gap);
            canvas.drawRect(bx, by, sz, sz, col);
        }
    }
    // Checkmarks in top-left and bottom-right
    uint16_t inner = col;
    canvas.drawLine(ox + 2, oy + 4, ox + 4, oy + 6, inner);
    canvas.drawLine(ox + 4, oy + 6, ox + 7, oy + 2, inner);
    int bx2 = ox + sz + gap;
    int by2 = oy + sz + gap;
    canvas.drawLine(bx2 + 2, by2 + 4, bx2 + 4, by2 + 6, inner);
    canvas.drawLine(bx2 + 4, by2 + 6, bx2 + 7, by2 + 2, inner);
}

// Draw a gamepad icon (Games)
void drawIconGames(int cx, int cy, uint16_t col) {
    // Body
    canvas.fillRoundRect(cx - 16, cy - 8, 32, 16, 6, col);
    // D-pad
    uint16_t inner = col == 0 ? 1 : 0;
    canvas.fillRect(cx - 12, cy - 2, 8, 4, inner);  // horizontal
    canvas.fillRect(cx - 10, cy - 4, 4, 8, inner);  // vertical
    // Buttons (A, B)
    canvas.fillCircle(cx + 8, cy - 2, 2, inner);
    canvas.fillCircle(cx + 12, cy + 2, 2, inner);
}

// Draw a stopwatch icon
void drawIconStopwatch(int cx, int cy, uint16_t col) {
    // Circle body
    canvas.drawCircle(cx, cy + 2, 13, col);
    canvas.drawCircle(cx, cy + 2, 12, col);
    // Crown / button on top
    canvas.fillRect(cx - 3, cy - 12, 6, 4, col);
    // Hands
    canvas.drawFastVLine(cx, cy + 2, -8, col);
    canvas.drawLine(cx, cy + 2, cx + 6, cy + 6, col);
}

void drawAppIcon(int x, int y, int w, int h, bool selected, int appId) {
    uint16_t bg, fg;
    if (selected) {
        // Selected: filled rounded rect background
        canvas.fillRoundRect(x, y, w, h, 8, 0);
        bg = 0; fg = 1;
    } else {
        // Unselected: just a subtle rounded border
        canvas.drawRoundRect(x, y, w, h, 8, 0);
        bg = 1; fg = 0;
    }

    // Icon center
    int cx = x + w / 2;
    int cy = y + h / 2 - 6;
    uint16_t iconCol = selected ? 1 : 0;

    switch (appId) {
        case 0: drawIconPhoto(cx, cy, iconCol); break;
        case 1: drawIconBook(cx, cy, iconCol); break;
        case 2: drawIconHabits(cx, cy, iconCol); break;
        case 3: drawIconGames(cx, cy, iconCol); break;
        case 4: drawIconStopwatch(cx, cy, iconCol); break;
    }

    // Label below icon
    const char* labels[] = {"Photos", "E-Book", "Habits", "Games", "Timer"};
    canvas.setTextSize(1);
    canvas.setTextColor(fg);
    int labelW = strlen(labels[appId]) * 6;
    canvas.setCursor(x + (w - labelW) / 2, y + h - 12);
    canvas.print(labels[appId]);
    canvas.setTextColor(0);
}

void renderHome() {
    memset(framebuffer, 0xFF, BUF_SIZE);
    canvas.setTextColor(0);
    canvas.setTextWrap(false);

    // --- Time display (big, centered) ---
    struct tm ti;
    bool timeOk = getLocalTime(&ti, 200);
    if (!timeOk) memset(&ti, 0, sizeof(ti));
    {
        char timeBuf[6];
        if (timeOk)
            snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d", ti.tm_hour, ti.tm_min);
        else
            strncpy(timeBuf, "--:--", sizeof(timeBuf));
        canvas.setTextSize(4);
        int timeW = 5 * 24;
        canvas.setCursor((EPD_WIDTH - timeW) / 2, 10);
        canvas.print(timeBuf);

        // Date below time
        char dateBuf[20];
        const char* days[] = {"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
        const char* months[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
        snprintf(dateBuf, sizeof(dateBuf), "%s, %s %d", days[ti.tm_wday], months[ti.tm_mon], ti.tm_mday);
        canvas.setTextSize(1);
        int dateW = strlen(dateBuf) * 6;
        canvas.setCursor((EPD_WIDTH - dateW) / 2, 48);
        canvas.print(dateBuf);
    }

    // --- Thin separator ---
    canvas.drawFastHLine(20, 62, EPD_WIDTH - 40, 0);

    // --- App icons (2+2+1 grid for 5 apps) ---
    int iconW = 78;
    int iconH = 58;
    int gapX = 8;
    int gapY = 4;
    int startX = (EPD_WIDTH - iconW * 2 - gapX) / 2;
    int iconY = 68;

    drawAppIcon(startX,           iconY,              iconW, iconH, homeSelection == 0, 0);
    drawAppIcon(startX+iconW+gapX,iconY,              iconW, iconH, homeSelection == 1, 1);
    drawAppIcon(startX,           iconY+iconH+gapY,   iconW, iconH, homeSelection == 2, 2);
    drawAppIcon(startX+iconW+gapX,iconY+iconH+gapY,   iconW, iconH, homeSelection == 3, 3);
    // 5th icon centered
    int icon5X = (EPD_WIDTH - iconW) / 2;
    drawAppIcon(icon5X,           iconY+2*(iconH+gapY),iconW, iconH, homeSelection == 4, 4);

    // --- Bottom dock: page dots ---
    int dotY = EPD_HEIGHT - 10;
    int dotSpacing = 10;
    int dotsW = 5 * dotSpacing;
    int dotStartX = (EPD_WIDTH - dotsW) / 2;
    for (int i = 0; i < 5; i++) {
        int dx = dotStartX + i * dotSpacing + 3;
        if (i == homeSelection) {
            canvas.fillCircle(dx, dotY, 3, 0);
        } else {
            canvas.drawCircle(dx, dotY, 2, 0);
        }
    }

    // --- Status bar (top-right corner, subtle) ---
    canvas.setTextSize(1);
    canvas.setCursor(EPD_WIDTH - 30, 2);
    canvas.print("WiFi");
}

// ==================== PHOTO VIEWER ====================

void scanPhotos() {
    photoFiles.clear();
    File root = LittleFS.open("/images");
    if (!root || !root.isDirectory()) {
        LittleFS.mkdir("/images");
        return;
    }
    File file = root.openNextFile();
    while (file) {
        String name = String(file.name());
        if (name.endsWith(".bin")) {
            photoFiles.push_back("/images/" + name);
        }
        file = root.openNextFile();
    }
    std::sort(photoFiles.begin(), photoFiles.end());
}

void renderPhoto(int idx) {
    memset(framebuffer, 0xFF, BUF_SIZE);
    canvas.setTextColor(0);
    canvas.setTextWrap(false);

    if (photoFiles.empty()) {
        canvas.setTextSize(2);
        canvas.setCursor(10, 70);
        canvas.print("No Photos!");
        canvas.setTextSize(1);
        canvas.setCursor(10, 100);
        canvas.print("Convert image with:");
        canvas.setCursor(10, 114);
        canvas.print("tools/img2epd.py");
        canvas.setCursor(10, 128);
        canvas.print("Place .bin in /images/");
        canvas.setCursor(10, 142);
        canvas.print("then: pio run -t uploadfs");
        return;
    }

    if (idx < 0 || idx >= (int)photoFiles.size()) return;

    File f = LittleFS.open(photoFiles[idx], "r");
    if (!f) {
        canvas.setTextSize(1);
        canvas.setCursor(10, 100);
        canvas.print("File not found!");
        return;
    }

    if ((size_t)f.size() == BUF_SIZE) {
        f.read(framebuffer, BUF_SIZE);
    }
    f.close();

    // Index overlay at bottom
    canvas.fillRect(0, EPD_HEIGHT - 12, EPD_WIDTH, 12, 1);
    String label = String(idx + 1) + "/" + String(photoFiles.size());
    canvas.setTextSize(1);
    canvas.setTextColor(0);
    canvas.setCursor((EPD_WIDTH - (int)label.length() * 6) / 2, EPD_HEIGHT - 10);
    canvas.print(label);
}


// ==================== E-BOOK ENGINE ====================

#define FONT_W      6
#define FONT_H      8
#define LINE_SPACING 2
#define MARGIN_X    4
#define MARGIN_Y    4
#define CHARS_PER_LINE ((EPD_WIDTH - 2 * MARGIN_X) / FONT_W)
#define LINES_PER_PAGE ((EPD_HEIGHT - 2 * MARGIN_Y - FONT_H - 6) / (FONT_H + LINE_SPACING))

void paginateBook(const char* path) {
    pageOffsets.clear();
    pageOffsets.push_back(0);

    File f = LittleFS.open(path, "r");
    if (!f) { totalPages = 0; return; }

    int line = 0;
    while (f.available()) {
        String textLine = "";
        bool hitNewline = false;

        while (f.available() && (int)textLine.length() < CHARS_PER_LINE) {
            char c = f.read();
            if (c == '\r') continue;
            if (c == '\n') { hitNewline = true; break; }
            textLine += c;
        }

        if (!hitNewline && (int)textLine.length() >= CHARS_PER_LINE) {
            int lastSpace = textLine.lastIndexOf(' ');
            if (lastSpace > CHARS_PER_LINE / 3) {
                int backtrack = textLine.length() - lastSpace - 1;
                f.seek(f.position() - backtrack);
            }
        }

        line++;
        if (line >= LINES_PER_PAGE) {
            pageOffsets.push_back(f.position());
            line = 0;
        }
    }

    totalPages = pageOffsets.size();
    f.close();
}

void renderPage(const char* path, int page) {
    memset(framebuffer, 0xFF, BUF_SIZE);
    if (page < 0 || page >= totalPages) return;

    File f = LittleFS.open(path, "r");
    if (!f) return;
    f.seek(pageOffsets[page]);

    canvas.setTextSize(1);
    canvas.setTextColor(0);
    canvas.setTextWrap(false);

    int linesDrawn = 0;
    while (f.available() && linesDrawn < LINES_PER_PAGE) {
        String line = "";
        bool hitNewline = false;

        while (f.available() && (int)line.length() < CHARS_PER_LINE) {
            char c = f.read();
            if (c == '\r') continue;
            if (c == '\n') { hitNewline = true; break; }
            line += c;
        }

        if (!hitNewline && (int)line.length() >= CHARS_PER_LINE) {
            int lastSpace = line.lastIndexOf(' ');
            if (lastSpace > CHARS_PER_LINE / 3) {
                int backtrack = line.length() - lastSpace - 1;
                f.seek(f.position() - backtrack);
                line = line.substring(0, lastSpace);
            }
        }

        int y = MARGIN_Y + linesDrawn * (FONT_H + LINE_SPACING);
        canvas.setCursor(MARGIN_X, y);
        canvas.print(line);
        linesDrawn++;
    }
    f.close();

    canvas.drawFastHLine(0, EPD_HEIGHT - FONT_H - 6, EPD_WIDTH, 0);
    String pageStr = String(page + 1) + "/" + String(totalPages);
    int px = EPD_WIDTH - MARGIN_X - pageStr.length() * FONT_W;
    canvas.setCursor(px, EPD_HEIGHT - FONT_H - 1);
    canvas.print(pageStr);

    int barWidth = EPD_WIDTH / 2;
    int filled = (page * barWidth) / max(totalPages - 1, 1);
    canvas.drawRect(MARGIN_X, EPD_HEIGHT - FONT_H - 1, barWidth, FONT_H, 0);
    canvas.fillRect(MARGIN_X, EPD_HEIGHT - FONT_H - 1, filled, FONT_H, 0);
}

void renderBookList() {
    memset(framebuffer, 0xFF, BUF_SIZE);
    canvas.setTextSize(1);
    canvas.setTextColor(0);
    canvas.setTextWrap(false);

    canvas.setCursor(MARGIN_X, MARGIN_Y);
    canvas.print("=== E-Book Reader ===");
    canvas.drawFastHLine(0, MARGIN_Y + FONT_H + 2, EPD_WIDTH, 0);

    if (bookFiles.empty()) {
        canvas.setCursor(MARGIN_X, MARGIN_Y + 30);
        canvas.print("No books found!");
        canvas.setCursor(MARGIN_X, MARGIN_Y + 50);
        canvas.print("Place .txt in data/books/");
        canvas.setCursor(MARGIN_X, MARGIN_Y + 65);
        canvas.print("then: pio run -t uploadfs");
    } else {
        int maxShow = LINES_PER_PAGE - 4;
        int startIdx = max(0, currentBookIndex - maxShow + 1);

        for (int i = 0; i < maxShow && (startIdx + i) < (int)bookFiles.size(); i++) {
            int idx = startIdx + i;
            int y = MARGIN_Y + (i + 2) * (FONT_H + LINE_SPACING);
            canvas.setCursor(MARGIN_X, y);

            String prefix = (idx == currentBookIndex) ? "> " : "  ";
            String name = bookFiles[idx];
            if (name.startsWith("/books/")) name = name.substring(7);
            if (name.endsWith(".txt")) name = name.substring(0, name.length() - 4);
            if ((int)(prefix.length() + name.length()) > CHARS_PER_LINE)
                name = name.substring(0, CHARS_PER_LINE - prefix.length() - 2) + "..";
            canvas.print(prefix + name);
        }

        canvas.drawFastHLine(0, EPD_HEIGHT - 2 * (FONT_H + LINE_SPACING) - 4, EPD_WIDTH, 0);
        canvas.setCursor(MARGIN_X, EPD_HEIGHT - 2 * FONT_H - 4);
        canvas.print("PREV/NEXT=select");
        canvas.setCursor(MARGIN_X, EPD_HEIGHT - FONT_H - 1);
        canvas.print("KEY1=open  ");
        canvas.print(String(bookFiles.size()) + " book(s)");
    }
}

// ==================== HABIT TRACKER ====================

int daysInMonth(int month, int year) {
    const int dim[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int d = dim[month];
    if (month == 1 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) d = 29;
    return d;
}

int dayOfWeek(int day, int month, int year) {
    // Tomohiko Sakamoto's algorithm (0=Sun, 1=Mon, ..., 6=Sat)
    static int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (month < 2) year--;
    return (year + year/4 - year/100 + year/400 + t[month] + day) % 7;
}

void loadHabit() {
    prefs.begin("habit", true);
    habitBits[0] = prefs.getUInt("h0", 0);
    habitBits[1] = prefs.getUInt("h1", 0);
    habitBits[2] = prefs.getUInt("h2", 0);
    habitMonth = prefs.getInt("month", 0);
    habitYear = prefs.getInt("year", 2026);
    prefs.end();

    // If month changed, reset all habits
    struct tm ti;
    if (getLocalTime(&ti, 100)) {
        if (ti.tm_mon != habitMonth || (ti.tm_year + 1900) != habitYear) {
            habitBits[0] = habitBits[1] = habitBits[2] = 0;
            habitMonth = ti.tm_mon;
            habitYear = ti.tm_year + 1900;
        }
    }
    habitCursor = 0;
}

void saveHabit() {
    prefs.begin("habit", false);
    prefs.putUInt("h0", habitBits[0]);
    prefs.putUInt("h1", habitBits[1]);
    prefs.putUInt("h2", habitBits[2]);
    prefs.putInt("month", habitMonth);
    prefs.putInt("year", habitYear);
    prefs.end();
}

void renderHabit() {
    memset(framebuffer, 0xFF, BUF_SIZE);
    canvas.setTextColor(0);
    canvas.setTextWrap(false);

    // --- Today's date as title ---
    struct tm ti;
    int today = 0;
    if (getLocalTime(&ti, 200)) {
        today = ti.tm_mday - 1;
        const char* months[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
        const char* days[] = {"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
        char dateBuf[32];
        snprintf(dateBuf, sizeof(dateBuf), "%s, %s %d", days[ti.tm_wday], months[ti.tm_mon], ti.tm_mday);
        canvas.setTextSize(1);
        int dw = strlen(dateBuf) * 6;
        canvas.setCursor((EPD_WIDTH - dw) / 2, 8);
        canvas.print(dateBuf);
    }

    // --- Title ---
    canvas.setTextSize(2);
    const char* title = "Habits";
    int tw = strlen(title) * 12;
    canvas.setCursor((EPD_WIDTH - tw) / 2, 24);
    canvas.print(title);

    canvas.drawFastHLine(10, 44, EPD_WIDTH - 20, 0);

    // --- Habit list ---
    int rowH = 52;
    int startY = 52;
    int boxSize = 20;

    for (int i = 0; i < NUM_HABITS; i++) {
        int y = startY + i * rowH;
        bool checked = (habitBits[i] >> today) & 1;
        bool selected = (i == habitCursor);

        // Selection highlight (full-width rounded rect)
        if (selected) {
            canvas.fillRoundRect(4, y, EPD_WIDTH - 8, rowH - 4, 6, 0);
            canvas.setTextColor(1);
        } else {
            canvas.drawRoundRect(4, y, EPD_WIDTH - 8, rowH - 4, 6, 0);
            canvas.setTextColor(0);
        }

        // Checkbox
        int cbX = 14;
        int cbY = y + (rowH - 4 - boxSize) / 2;
        if (selected) {
            canvas.drawRoundRect(cbX, cbY, boxSize, boxSize, 3, 1);
        } else {
            canvas.drawRoundRect(cbX, cbY, boxSize, boxSize, 3, 0);
        }

        // Checkmark if done
        if (checked) {
            uint16_t chkCol = selected ? 1 : 0;
            canvas.drawLine(cbX + 4, cbY + 10, cbX + 8, cbY + 15, chkCol);
            canvas.drawLine(cbX + 8, cbY + 15, cbX + 16, cbY + 5, chkCol);
            canvas.drawLine(cbX + 4, cbY + 11, cbX + 8, cbY + 16, chkCol);
            canvas.drawLine(cbX + 8, cbY + 16, cbX + 16, cbY + 6, chkCol);
        }

        // Habit name
        canvas.setTextSize(1);
        int textX = cbX + boxSize + 10;
        int textY = y + (rowH - 4 - 8) / 2;
        canvas.setCursor(textX, textY);
        canvas.print(habitNames[i]);

        canvas.setTextColor(0);
    }

    // --- Weekly dots at bottom (last 7 days) ---
    int dotY = EPD_HEIGHT - 24;
    canvas.drawFastHLine(10, dotY - 4, EPD_WIDTH - 20, 0);

    canvas.setTextSize(1);
    canvas.setCursor(4, dotY);
    // Count today's completed habits
    int doneToday = 0;
    for (int i = 0; i < NUM_HABITS; i++) {
        if ((habitBits[i] >> today) & 1) doneToday++;
    }
    String prog = String(doneToday) + "/" + String(NUM_HABITS) + " today";
    canvas.print(prog);

    // Monthly streak (days with all 3 done)
    int perfectDays = 0;
    int numDays = daysInMonth(habitMonth, habitYear);
    for (int d = 0; d < numDays; d++) {
        bool allDone = true;
        for (int h = 0; h < NUM_HABITS; h++) {
            if (!((habitBits[h] >> d) & 1)) { allDone = false; break; }
        }
        if (allDone) perfectDays++;
    }
    String streakStr = String(perfectDays) + " perfect";
    canvas.setCursor(EPD_WIDTH - streakStr.length() * 6 - 4, dotY);
    canvas.print(streakStr);

    // Bottom hint
    canvas.setCursor(4, EPD_HEIGHT - 10);
    canvas.print("[OK] toggle   [<>] select");
}

void renderHabitCalendar() {
    memset(framebuffer, 0xFF, BUF_SIZE);
    canvas.setTextColor(0);
    canvas.setTextWrap(false);

    // --- Title ---
    const char* monthNames[] = {"January","February","March","April","May","June",
                                "July","August","September","October","November","December"};
    canvas.setTextSize(1);
    String title = String(monthNames[habitMonth]) + " " + String(habitYear);
    int titleW = title.length() * 6;
    canvas.setCursor((EPD_WIDTH - titleW) / 2, 4);
    canvas.print(title);

    // "All Done!" banner
    canvas.setTextSize(2);
    const char* banner = "All Done!";
    int bw = strlen(banner) * 12;
    canvas.setCursor((EPD_WIDTH - bw) / 2, 16);
    canvas.print(banner);

    canvas.drawFastHLine(10, 36, EPD_WIDTH - 20, 0);

    // --- Day-of-week headers ---
    const char* dayHeaders[] = {"S","M","T","W","T","F","S"};
    int cellW = 24;
    int cellH = 28;
    int gridX = (EPD_WIDTH - cellW * 7) / 2;
    int gridY = 42;

    canvas.setTextSize(1);
    for (int d = 0; d < 7; d++) {
        int x = gridX + d * cellW + (cellW - 6) / 2;
        canvas.setCursor(x, gridY);
        canvas.print(dayHeaders[d]);
    }
    gridY += 12;

    // --- Calendar grid ---
    int numDays = daysInMonth(habitMonth, habitYear);
    int startDay = dayOfWeek(1, habitMonth, habitYear);
    int row = 0, col = startDay;

    struct tm ti;
    int today = -1;
    if (getLocalTime(&ti, 200)) today = ti.tm_mday - 1;

    for (int day = 0; day < numDays; day++) {
        int x = gridX + col * cellW;
        int y = gridY + row * cellH;

        // Check if all 3 habits done this day
        bool perfect = true;
        for (int h = 0; h < NUM_HABITS; h++) {
            if (!((habitBits[h] >> day) & 1)) { perfect = false; break; }
        }

        if (perfect) {
            canvas.fillRoundRect(x + 1, y + 1, cellW - 2, cellH - 2, 3, 0);
            canvas.setTextColor(1);
            // Checkmark
            canvas.drawLine(x + 6, y + 14, x + 9, y + 19, 1);
            canvas.drawLine(x + 9, y + 19, x + 17, y + 8, 1);
            canvas.drawLine(x + 6, y + 15, x + 9, y + 20, 1);
            canvas.drawLine(x + 9, y + 20, x + 17, y + 9, 1);
        } else {
            canvas.drawRoundRect(x + 1, y + 1, cellW - 2, cellH - 2, 3, 0);
            canvas.setTextColor(0);
        }

        // Day number
        canvas.setTextSize(1);
        String ds = String(day + 1);
        int dw = ds.length() * 6;
        canvas.setCursor(x + (cellW - dw) / 2, y + 3);
        canvas.print(ds);

        // Highlight today
        if (day == today) {
            canvas.drawRoundRect(x, y, cellW, cellH, 3, 0);
        }

        canvas.setTextColor(0);
        col++;
        if (col >= 7) { col = 0; row++; }
    }

    // --- Stats at bottom ---
    int perfectDays = 0;
    for (int d = 0; d < numDays; d++) {
        bool allDone = true;
        for (int h = 0; h < NUM_HABITS; h++) {
            if (!((habitBits[h] >> d) & 1)) { allDone = false; break; }
        }
        if (allDone) perfectDays++;
    }

    canvas.setTextSize(1);
    canvas.setCursor(4, EPD_HEIGHT - 10);
    String stats = String(perfectDays) + "/" + String(numDays) + " days complete";
    canvas.print(stats);
    canvas.setCursor(EPD_WIDTH - 54, EPD_HEIGHT - 10);
    canvas.print("[OK] back");
}

void handleHabit() {
    bool needRefresh = false;

    // Get today's day index
    struct tm ti;
    int today = 0;
    if (getLocalTime(&ti, 200)) today = ti.tm_mday - 1;

    // Calendar view: any button goes back to checklist
    if (habitShowCal) {
        if (buttonPressed(BTN_EXTRA) || buttonPressed(BTN_NEXT) || buttonPressed(BTN_PREV)) {
            habitShowCal = false;
            renderHabit();
            updateScreen(true);
        }
        return;
    }

    if (buttonPressed(BTN_NEXT)) {
        habitCursor = (habitCursor + 1) % NUM_HABITS;
        needRefresh = true;
    }
    if (buttonPressed(BTN_PREV)) {
        habitCursor = (habitCursor + NUM_HABITS - 1) % NUM_HABITS;
        needRefresh = true;
    }
    if (buttonPressed(BTN_EXTRA)) {
        // Only allow checking, not unchecking
        if ((habitBits[habitCursor] >> today) & 1) return;  // already done
        habitBits[habitCursor] |= (1U << today);
        saveHabit();

        // Check if all 3 done → show calendar
        bool allDone = true;
        for (int i = 0; i < NUM_HABITS; i++) {
            if (!((habitBits[i] >> today) & 1)) { allDone = false; break; }
        }
        if (allDone) {
            habitShowCal = true;
            renderHabitCalendar();
            updateScreen(true);
            return;
        }
        needRefresh = true;
    }

    if (needRefresh) {
        renderHabit();
        updateScreen(true);
    }
}

// ==================== GAMES: TIC-TAC-TOE ====================

void tttReset() {
    memset(tttBoard, 0, sizeof(tttBoard));
    tttCursor = 4;
    tttGameOver = false;
    tttWinner = 0;
}

int tttCheckWin() {
    const int wins[8][3] = {{0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6}};
    for (int i = 0; i < 8; i++) {
        int a = tttBoard[wins[i][0]], b = tttBoard[wins[i][1]], c = tttBoard[wins[i][2]];
        if (a != 0 && a == b && b == c) return a;
    }
    return 0;
}

bool tttBoardFull() {
    for (int i = 0; i < 9; i++) if (tttBoard[i] == 0) return false;
    return true;
}

void tttAIMove() {
    // Simple AI: win > block > center > corner > random
    const int wins[8][3] = {{0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6}};
    // Try to win
    for (int i = 0; i < 8; i++) {
        int cells[3] = {tttBoard[wins[i][0]], tttBoard[wins[i][1]], tttBoard[wins[i][2]]};
        int empty = -1, count = 0;
        for (int j = 0; j < 3; j++) {
            if (cells[j] == 2) count++;
            else if (cells[j] == 0) empty = wins[i][j];
        }
        if (count == 2 && empty >= 0) { tttBoard[empty] = 2; return; }
    }
    // Block player
    for (int i = 0; i < 8; i++) {
        int cells[3] = {tttBoard[wins[i][0]], tttBoard[wins[i][1]], tttBoard[wins[i][2]]};
        int empty = -1, count = 0;
        for (int j = 0; j < 3; j++) {
            if (cells[j] == 1) count++;
            else if (cells[j] == 0) empty = wins[i][j];
        }
        if (count == 2 && empty >= 0) { tttBoard[empty] = 2; return; }
    }
    // Center
    if (tttBoard[4] == 0) { tttBoard[4] = 2; return; }
    // Corner
    int corners[] = {0, 2, 6, 8};
    for (int c : corners) if (tttBoard[c] == 0) { tttBoard[c] = 2; return; }
    // Any
    for (int i = 0; i < 9; i++) if (tttBoard[i] == 0) { tttBoard[i] = 2; return; }
}

void renderTTT() {
    memset(framebuffer, 0xFF, BUF_SIZE);
    canvas.setTextColor(0);
    canvas.setTextWrap(false);

    canvas.setTextSize(2);
    canvas.setCursor(20, 4);
    canvas.print("Tic-Tac-Toe");

    int cellSize = 50;
    int gridStartX = (EPD_WIDTH - cellSize * 3) / 2;
    int gridStartY = 35;

    // Draw grid lines
    for (int i = 1; i < 3; i++) {
        canvas.drawFastVLine(gridStartX + i * cellSize, gridStartY, cellSize * 3, 0);
        canvas.drawFastHLine(gridStartX, gridStartY + i * cellSize, cellSize * 3, 0);
    }

    // Draw X's and O's
    for (int i = 0; i < 9; i++) {
        int r = i / 3, c = i % 3;
        int cx = gridStartX + c * cellSize + cellSize / 2;
        int cy = gridStartY + r * cellSize + cellSize / 2;

        if (tttBoard[i] == 1) {
            // X
            int s = 16;
            canvas.drawLine(cx - s, cy - s, cx + s, cy + s, 0);
            canvas.drawLine(cx + s, cy - s, cx - s, cy + s, 0);
            canvas.drawLine(cx - s + 1, cy - s, cx + s + 1, cy + s, 0);
            canvas.drawLine(cx + s - 1, cy - s, cx - s - 1, cy + s, 0);
        } else if (tttBoard[i] == 2) {
            // O
            canvas.drawCircle(cx, cy, 17, 0);
            canvas.drawCircle(cx, cy, 16, 0);
            canvas.drawCircle(cx, cy, 15, 0);
        }

        // Cursor highlight
        if (i == tttCursor && !tttGameOver) {
            canvas.drawRect(gridStartX + c * cellSize + 2, gridStartY + r * cellSize + 2,
                           cellSize - 4, cellSize - 4, 0);
            canvas.drawRect(gridStartX + c * cellSize + 3, gridStartY + r * cellSize + 3,
                           cellSize - 6, cellSize - 6, 0);
        }
    }

    // Status
    canvas.setTextSize(1);
    int statusY = gridStartY + cellSize * 3 + 10;
    if (tttGameOver) {
        canvas.setTextSize(2);
        if (tttWinner == 1) {
            canvas.setCursor(30, statusY);
            canvas.print("You Win!");
        } else if (tttWinner == 2) {
            canvas.setCursor(30, statusY);
            canvas.print("AI Wins!");
        } else {
            canvas.setCursor(40, statusY);
            canvas.print("Draw!");
        }
        canvas.setTextSize(1);
        canvas.setCursor(20, statusY + 22);
        canvas.print("[OK] = New Game");
    } else {
        canvas.setCursor(10, statusY);
        canvas.print("<P  N>Move  [OK]=Place");
    }
}

void handleTTT() {
    bool needRefresh = false;

    if (tttGameOver) {
        if (buttonPressed(BTN_EXTRA)) {
            tttReset();
            needRefresh = true;
        }
    } else {
        if (buttonPressed(BTN_NEXT)) {
            do { tttCursor = (tttCursor + 1) % 9; } while (tttBoard[tttCursor] != 0 && !tttBoardFull());
            needRefresh = true;
        }
        if (buttonPressed(BTN_PREV)) {
            do { tttCursor = (tttCursor + 8) % 9; } while (tttBoard[tttCursor] != 0 && !tttBoardFull());
            needRefresh = true;
        }
        if (buttonPressed(BTN_EXTRA)) {
            if (tttBoard[tttCursor] == 0) {
                tttBoard[tttCursor] = 1;
                int w = tttCheckWin();
                if (w) { tttGameOver = true; tttWinner = w; }
                else if (tttBoardFull()) { tttGameOver = true; tttWinner = 0; }
                else {
                    tttAIMove();
                    w = tttCheckWin();
                    if (w) { tttGameOver = true; tttWinner = w; }
                    else if (tttBoardFull()) { tttGameOver = true; tttWinner = 0; }
                }
                needRefresh = true;
            }
        }
    }

    if (needRefresh) {
        renderTTT();
        updateScreen(true);
    }
}

// ==================== GAMES: 2048 ====================

void reset2048() {
    memset(grid2048, 0, sizeof(grid2048));
    score2048 = 0;
    game2048Over = false;
    moveDir = 0;
    // Place 2 random tiles
    for (int i = 0; i < 2; i++) {
        int empty[16], count = 0;
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++)
                if (grid2048[r][c] == 0) empty[count++] = r * 4 + c;
        if (count > 0) {
            int pos = empty[random(0, count)];
            grid2048[pos / 4][pos % 4] = (random(0, 10) < 9) ? 2 : 4;
        }
    }
}

void addRandomTile() {
    int empty[16], count = 0;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            if (grid2048[r][c] == 0) empty[count++] = r * 4 + c;
    if (count > 0) {
        int pos = empty[random(0, count)];
        grid2048[pos / 4][pos % 4] = (random(0, 10) < 9) ? 2 : 4;
    }
}

bool canMove2048() {
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) {
            if (grid2048[r][c] == 0) return true;
            if (c < 3 && grid2048[r][c] == grid2048[r][c+1]) return true;
            if (r < 3 && grid2048[r][c] == grid2048[r+1][c]) return true;
        }
    return false;
}

bool move2048(int dir) {
    // dir: 0=up, 1=right, 2=down, 3=left
    bool moved = false;
    int temp[4][4];
    memcpy(temp, grid2048, sizeof(grid2048));

    for (int i = 0; i < 4; i++) {
        int line[4] = {0};
        // Extract line based on direction
        for (int j = 0; j < 4; j++) {
            switch (dir) {
                case 0: line[j] = grid2048[j][i]; break;
                case 1: line[j] = grid2048[i][3-j]; break;
                case 2: line[j] = grid2048[3-j][i]; break;
                case 3: line[j] = grid2048[i][j]; break;
            }
        }
        // Compact and merge
        int merged[4] = {0};
        int pos = 0;
        for (int j = 0; j < 4; j++) {
            if (line[j] == 0) continue;
            if (pos > 0 && merged[pos-1] == line[j]) {
                merged[pos-1] *= 2;
                score2048 += merged[pos-1];
            } else {
                merged[pos++] = line[j];
            }
        }
        // Write back
        for (int j = 0; j < 4; j++) {
            switch (dir) {
                case 0: grid2048[j][i] = merged[j]; break;
                case 1: grid2048[i][3-j] = merged[j]; break;
                case 2: grid2048[3-j][i] = merged[j]; break;
                case 3: grid2048[i][j] = merged[j]; break;
            }
        }
    }
    // Check if anything moved
    moved = (memcmp(temp, grid2048, sizeof(grid2048)) != 0);
    return moved;
}

void render2048() {
    memset(framebuffer, 0xFF, BUF_SIZE);
    canvas.setTextColor(0);
    canvas.setTextWrap(false);

    // Title + score
    canvas.setTextSize(2);
    canvas.setCursor(4, 4);
    canvas.print("2048");
    canvas.setTextSize(1);
    canvas.setCursor(80, 8);
    canvas.print("Score:" + String(score2048));

    // Direction indicator
    const char* dirs[] = {"UP", "RIGHT", "DOWN", "LEFT"};
    const char* arrows[] = {"^", ">", "v", "<"};
    canvas.setTextSize(2);
    canvas.setCursor(EPD_WIDTH - 36, 4);
    canvas.print(arrows[moveDir]);

    // Grid
    int cellSize = 42;
    int gridX = (EPD_WIDTH - cellSize * 4) / 2;
    int gridY = 28;

    // Draw grid background
    canvas.drawRect(gridX - 2, gridY - 2, cellSize * 4 + 4, cellSize * 4 + 4, 0);

    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            int x = gridX + c * cellSize;
            int y = gridY + r * cellSize;
            int val = grid2048[r][c];

            canvas.drawRect(x, y, cellSize, cellSize, 0);

            if (val > 0) {
                // Fill tiles with higher values darker
                if (val >= 64) {
                    canvas.fillRect(x + 1, y + 1, cellSize - 2, cellSize - 2, 0);
                    canvas.setTextColor(1);
                } else if (val >= 8) {
                    // Hatched fill for medium values
                    for (int hy = y + 2; hy < y + cellSize - 2; hy += 3)
                        canvas.drawFastHLine(x + 2, hy, cellSize - 4, 0);
                }

                String numStr = String(val);
                int tw = numStr.length() * 12;
                canvas.setTextSize(2);
                if (val >= 1000) { canvas.setTextSize(1); tw = numStr.length() * 6; }
                canvas.setCursor(x + (cellSize - tw) / 2, y + (cellSize - 16) / 2);
                canvas.print(numStr);
                canvas.setTextColor(0);
            }
        }
    }

    // Bottom status
    int statusY = gridY + cellSize * 4 + 8;
    canvas.setTextSize(1);
    if (game2048Over) {
        canvas.setTextSize(2);
        canvas.setCursor(20, statusY);
        canvas.print("GAME OVER!");
        canvas.setTextSize(1);
        canvas.setCursor(20, statusY + 20);
        canvas.print("[OK] = New Game");
    } else {
        canvas.setCursor(4, statusY);
        canvas.print("<P N>Dir:" + String(dirs[moveDir]));
        canvas.setCursor(4, statusY + 10);
        canvas.print("[OK]=Move");
    }
}

void handle2048() {
    bool needRefresh = false;

    if (game2048Over) {
        if (buttonPressed(BTN_EXTRA)) {
            reset2048();
            needRefresh = true;
        }
    } else {
        if (buttonPressed(BTN_NEXT)) {
            moveDir = (moveDir + 1) % 4;
            needRefresh = true;
        }
        if (buttonPressed(BTN_PREV)) {
            moveDir = (moveDir + 3) % 4;
            needRefresh = true;
        }
        if (buttonPressed(BTN_EXTRA)) {
            if (move2048(moveDir)) {
                addRandomTile();
                if (!canMove2048()) game2048Over = true;
            }
            needRefresh = true;
        }
    }

    if (needRefresh) {
        render2048();
        updateScreen(true);
    }
}

// ==================== GAMES: MINESWEEPER ====================

void mineReset() {
    memset(mineField, 0, sizeof(mineField));
    memset(mineRevealed, 0, sizeof(mineRevealed));
    memset(mineFlagged, 0, sizeof(mineFlagged));
    mineCurX = 0; mineCurY = 0;
    mineGameOver = false;
    mineWon = false;

    // Place mines
    int placed = 0;
    while (placed < MINE_COUNT) {
        int r = random(0, MINE_H);
        int c = random(0, MINE_W);
        if (mineField[r][c] != -1) {
            mineField[r][c] = -1;
            placed++;
        }
    }
    // Calculate adjacency numbers
    for (int r = 0; r < MINE_H; r++) {
        for (int c = 0; c < MINE_W; c++) {
            if (mineField[r][c] == -1) continue;
            int count = 0;
            for (int dr = -1; dr <= 1; dr++)
                for (int dc = -1; dc <= 1; dc++) {
                    int nr = r + dr, nc = c + dc;
                    if (nr >= 0 && nr < MINE_H && nc >= 0 && nc < MINE_W && mineField[nr][nc] == -1)
                        count++;
                }
            mineField[r][c] = count;
        }
    }
}

void mineRevealFlood(int r, int c) {
    if (r < 0 || r >= MINE_H || c < 0 || c >= MINE_W) return;
    if (mineRevealed[r][c] || mineFlagged[r][c]) return;
    mineRevealed[r][c] = true;
    if (mineField[r][c] == 0) {
        for (int dr = -1; dr <= 1; dr++)
            for (int dc = -1; dc <= 1; dc++)
                mineRevealFlood(r + dr, c + dc);
    }
}

bool mineCheckWin() {
    for (int r = 0; r < MINE_H; r++)
        for (int c = 0; c < MINE_W; c++)
            if (mineField[r][c] != -1 && !mineRevealed[r][c]) return false;
    return true;
}

void renderMines() {
    memset(framebuffer, 0xFF, BUF_SIZE);
    canvas.setTextColor(0);
    canvas.setTextWrap(false);

    canvas.setTextSize(1);
    canvas.setCursor(4, 2);
    canvas.print("MINESWEEPER");

    // Count flags
    int flags = 0;
    for (int r = 0; r < MINE_H; r++)
        for (int c = 0; c < MINE_W; c++)
            if (mineFlagged[r][c]) flags++;
    canvas.setCursor(100, 2);
    canvas.print(String(MINE_COUNT - flags) + " mines");

    int cellW = EPD_WIDTH / MINE_W;    // 176/8 = 22
    int cellH = (EPD_HEIGHT - 30) / MINE_H;  // 234/10 = 23
    int gridX = (EPD_WIDTH - cellW * MINE_W) / 2;
    int gridY = 14;

    for (int r = 0; r < MINE_H; r++) {
        for (int c = 0; c < MINE_W; c++) {
            int x = gridX + c * cellW;
            int y = gridY + r * cellH;

            bool isCursor = (r == mineCurY && c == mineCurX);

            if (mineRevealed[r][c]) {
                // Revealed cell
                canvas.drawRect(x, y, cellW, cellH, 0);
                if (mineField[r][c] == -1) {
                    // Mine - filled circle
                    canvas.fillCircle(x + cellW/2, y + cellH/2, 6, 0);
                } else if (mineField[r][c] > 0) {
                    canvas.setTextSize(1);
                    canvas.setCursor(x + (cellW - 6)/2, y + (cellH - 8)/2);
                    canvas.print(String(mineField[r][c]));
                }
            } else if (mineFlagged[r][c]) {
                // Flagged - filled box with F
                canvas.fillRect(x, y, cellW, cellH, 0);
                canvas.setTextColor(1);
                canvas.setTextSize(1);
                canvas.setCursor(x + (cellW - 6)/2, y + (cellH - 8)/2);
                canvas.print("F");
                canvas.setTextColor(0);
            } else {
                // Hidden cell - filled
                canvas.fillRect(x, y, cellW, cellH, 0);
                canvas.drawRect(x + 2, y + 2, cellW - 4, cellH - 4, 1);
            }

            // Cursor
            if (isCursor) {
                canvas.drawRect(x - 1, y - 1, cellW + 2, cellH + 2, 0);
                canvas.drawRect(x - 2, y - 2, cellW + 4, cellH + 4, 0);
            }
        }
    }

    // Status at bottom
    int statusY = gridY + cellH * MINE_H + 4;
    canvas.setTextSize(1);
    if (mineGameOver) {
        canvas.setTextSize(2);
        canvas.setCursor(20, statusY);
        canvas.print(mineWon ? "YOU WON!" : "BOOM!");
        canvas.setTextSize(1);
        canvas.setCursor(20, statusY + 18);
        canvas.print("[OK] = New Game");
    } else {
        canvas.setCursor(4, statusY);
        canvas.print("<P N>Move [OK]=Dig");
        canvas.setCursor(4, statusY + 10);
        canvas.print("Long[OK]=Flag (hold P+OK)");
    }
}

void handleMines() {
    bool needRefresh = false;

    if (mineGameOver) {
        if (buttonPressed(BTN_EXTRA)) {
            mineReset();
            needRefresh = true;
        }
    } else {
        if (buttonPressed(BTN_NEXT)) {
            mineCurX++;
            if (mineCurX >= MINE_W) { mineCurX = 0; mineCurY = (mineCurY + 1) % MINE_H; }
            needRefresh = true;
        }
        if (buttonPressed(BTN_PREV)) {
            mineCurX--;
            if (mineCurX < 0) { mineCurX = MINE_W - 1; mineCurY = (mineCurY - 1 + MINE_H) % MINE_H; }
            needRefresh = true;
        }
        if (buttonPressed(BTN_EXTRA)) {
            // If PREV is also held, toggle flag
            if (digitalRead(BTN_PREV) == LOW) {
                mineFlagged[mineCurY][mineCurX] = !mineFlagged[mineCurY][mineCurX];
            } else {
                // Dig
                if (!mineFlagged[mineCurY][mineCurX] && !mineRevealed[mineCurY][mineCurX]) {
                    if (mineField[mineCurY][mineCurX] == -1) {
                        // Hit mine!
                        mineGameOver = true;
                        mineWon = false;
                        // Reveal all
                        for (int r = 0; r < MINE_H; r++)
                            for (int c = 0; c < MINE_W; c++)
                                mineRevealed[r][c] = true;
                    } else {
                        mineRevealFlood(mineCurY, mineCurX);
                        if (mineCheckWin()) { mineGameOver = true; mineWon = true; }
                    }
                }
            }
            needRefresh = true;
        }
    }

    if (needRefresh) {
        renderMines();
        updateScreen(true);
    }
}

// ==================== STOPWATCH ====================

void renderStopwatch() {
    memset(framebuffer, 0xFF, BUF_SIZE);
    canvas.setTextColor(0);
    canvas.setTextWrap(false);

    // Title
    canvas.setTextSize(2);
    int tw = 10 * 12;
    canvas.setCursor((EPD_WIDTH - tw) / 2, 8);
    canvas.print("Stopwatch");
    canvas.drawFastHLine(10, 30, EPD_WIDTH - 20, 0);

    // Compute current elapsed
    unsigned long elapsed = swElapsed;
    if (swRunning) elapsed += millis() - swStartTime;

    unsigned long totalSec = elapsed / 1000;
    unsigned long ms = (elapsed % 1000) / 10;  // centiseconds
    unsigned long mins = totalSec / 60;
    unsigned long secs = totalSec % 60;

    // Big time display
    char timeBuf[12];
    snprintf(timeBuf, sizeof(timeBuf), "%02lu:%02lu.%02lu", mins, secs, ms);
    canvas.setTextSize(3);
    int timeW = strlen(timeBuf) * 18;
    canvas.setCursor((EPD_WIDTH - timeW) / 2, 40);
    canvas.print(timeBuf);

    // Status
    canvas.setTextSize(1);
    const char* status = swRunning ? "[ RUNNING ]" : "[ STOPPED ]";
    int sw2 = strlen(status) * 6;
    canvas.setCursor((EPD_WIDTH - sw2) / 2, 72);
    canvas.print(status);

    // Lap times
    canvas.drawFastHLine(10, 82, EPD_WIDTH - 20, 0);
    canvas.setTextSize(1);
    for (int i = 0; i < swLapCount; i++) {
        unsigned long ls = swLaps[i] / 1000;
        unsigned long lms = (swLaps[i] % 1000) / 10;
        char lapBuf[20];
        snprintf(lapBuf, sizeof(lapBuf), "Lap %d:  %02lu:%02lu.%02lu", i + 1, ls / 60, ls % 60, lms);
        canvas.setCursor(10, 88 + i * 14);
        canvas.print(lapBuf);
    }

    // Controls
    canvas.drawFastHLine(10, EPD_HEIGHT - 26, EPD_WIDTH - 20, 0);
    canvas.setCursor(4, EPD_HEIGHT - 20);
    canvas.print("[OK]=Start/Stop");
    canvas.setCursor(4, EPD_HEIGHT - 10);
    canvas.print("[N]=Lap  [P]=Reset");
}

void handleStopwatch() {
    bool needRefresh = false;

    if (buttonPressed(BTN_EXTRA)) {
        if (swRunning) {
            swElapsed += millis() - swStartTime;
            swRunning = false;
        } else {
            swStartTime = millis();
            swRunning = true;
        }
        needRefresh = true;
    }
    if (buttonPressed(BTN_NEXT)) {
        if (swRunning && swLapCount < SW_MAX_LAPS) {
            swLaps[swLapCount++] = swElapsed + millis() - swStartTime;
            needRefresh = true;
        }
    }
    if (buttonPressed(BTN_PREV)) {
        swRunning = false; swElapsed = 0; swLapCount = 0;
        needRefresh = true;
    }

    // Auto-refresh every second when running
    if (swRunning && millis() - swLastRefresh >= 1000) {
        swLastRefresh = millis();
        needRefresh = true;
    }

    if (needRefresh) {
        renderStopwatch();
        updateScreen(true);
    }
}

// ==================== GAMES MENU ====================

void renderGamesMenu() {
    memset(framebuffer, 0xFF, BUF_SIZE);
    canvas.setTextColor(0);
    canvas.setTextWrap(false);

    canvas.setTextSize(2);
    canvas.setCursor(30, 10);
    canvas.print("Games");
    canvas.drawFastHLine(10, 30, EPD_WIDTH - 20, 0);

    const char* games[] = {"Tic-Tac-Toe", "2048", "Minesweeper"};
    const char* desc[] = {"Classic X vs O", "Slide & merge!", "Find the mines"};

    for (int i = 0; i < 3; i++) {
        int y = 50 + i * 65;
        bool sel = (i == gameMenuSelection);

        if (sel) {
            canvas.fillRoundRect(8, y, EPD_WIDTH - 16, 55, 5, 0);
            canvas.setTextColor(1);
        } else {
            canvas.drawRoundRect(8, y, EPD_WIDTH - 16, 55, 5, 0);
        }

        canvas.setTextSize(2);
        canvas.setCursor(18, y + 8);
        canvas.print(games[i]);

        canvas.setTextSize(1);
        canvas.setCursor(18, y + 32);
        canvas.print(desc[i]);

        canvas.setTextColor(0);
    }

    canvas.setTextSize(1);
    canvas.setCursor(10, EPD_HEIGHT - 12);
    canvas.print("<P N>Select  [OK]=Play");
}

void handleGamesMenu() {
    bool needRefresh = false;

    if (buttonPressed(BTN_NEXT)) {
        gameMenuSelection = (gameMenuSelection + 1) % 3;
        needRefresh = true;
    }
    if (buttonPressed(BTN_PREV)) {
        gameMenuSelection = (gameMenuSelection + 2) % 3;
        needRefresh = true;
    }
    if (buttonPressed(BTN_EXTRA)) {
        if (gameMenuSelection == 0) {
            appMode = MODE_GAME_TTT;
            tttReset();
            renderTTT();
        } else if (gameMenuSelection == 1) {
            appMode = MODE_GAME_2048;
            reset2048();
            render2048();
        } else {
            appMode = MODE_GAME_MINES;
            mineReset();
            renderMines();
        }
        updateScreen(true);
        return;
    }

    if (needRefresh) {
        renderGamesMenu();
        updateScreen(true);
    }
}

// ==================== FILE MANAGEMENT ====================

void scanBooks() {
    bookFiles.clear();
    File root = LittleFS.open("/books");
    if (!root || !root.isDirectory()) {
        LittleFS.mkdir("/books");
        return;
    }

    File file = root.openNextFile();
    while (file) {
        String name = String(file.name());
        if (name.endsWith(".txt") && name != "quotes.txt") {
            bookFiles.push_back("/books/" + name);
        }
        file = root.openNextFile();
    }
    std::sort(bookFiles.begin(), bookFiles.end());
}

// ==================== STATE PERSISTENCE ====================

void saveState() {
    prefs.begin("ebook", false);
    prefs.putInt("mode", (int)appMode);
    prefs.putInt("bookIdx", currentBookIndex);
    prefs.putInt("page", currentPage);
    prefs.putInt("photo", currentPhotoIndex);
    prefs.end();
}

void loadState() {
    prefs.begin("ebook", true);
    appMode = (AppMode)prefs.getInt("mode", MODE_HOME);
    currentBookIndex = prefs.getInt("bookIdx", 0);
    currentPage = prefs.getInt("page", 0);
    currentPhotoIndex = prefs.getInt("photo", 0);
    prefs.end();
}

// ==================== BUTTON HANDLING ====================

bool buttonPressed(int pin) {
    int idx = -1;
    for (int i = 0; i < 4; i++) {
        if (btnPins[i] == pin) { idx = i; break; }
    }
    if (idx < 0) return false;

    bool current = digitalRead(pin);
    if (current == LOW && btnLastState[idx] == HIGH) {
        if (millis() - btnLastChange[idx] > DEBOUNCE_MS) {
            btnLastChange[idx] = millis();
            btnLastState[idx] = current;
            return true;
        }
    }
    if (current == HIGH) {
        btnLastState[idx] = HIGH;
    }
    return false;
}

void switchMode() {
    // From inside a game, go back to games menu
    if (appMode == MODE_GAME_TTT || appMode == MODE_GAME_2048 || appMode == MODE_GAME_MINES) {
        appMode = MODE_GAMES_MENU;
        renderGamesMenu();
    } else {
        // Otherwise go to home screen
        appMode = MODE_HOME;
        renderHome();
    }
    updateScreen(true);
    saveState();
}

void handleHome() {
    bool needRefresh = false;

    if (buttonPressed(BTN_NEXT)) {
        homeSelection = (homeSelection + 1) % 5;
        needRefresh = true;
    }
    if (buttonPressed(BTN_PREV)) {
        homeSelection = (homeSelection + 4) % 5;
        needRefresh = true;
    }
    if (buttonPressed(BTN_EXTRA)) {
        // Open selected app
        if (homeSelection == 0) {
            appMode = MODE_PHOTO;
            renderPhoto(currentPhotoIndex);
        } else if (homeSelection == 1) {
            appMode = MODE_EBOOK_LIST;
            renderBookList();
        } else if (homeSelection == 2) {
            appMode = MODE_HABIT;
            loadHabit();
            // If all 3 already done today, show calendar
            struct tm ti;
            int today = 0;
            if (getLocalTime(&ti, 200)) today = ti.tm_mday - 1;
            bool allDone = true;
            for (int i = 0; i < NUM_HABITS; i++) {
                if (!((habitBits[i] >> today) & 1)) { allDone = false; break; }
            }
            if (allDone) {
                habitShowCal = true;
                renderHabitCalendar();
            } else {
                habitShowCal = false;
                renderHabit();
            }
        } else {
            appMode = MODE_GAMES_MENU;
            renderGamesMenu();
        }
        if (homeSelection == 4) {
            appMode = MODE_STOPWATCH;
            swRunning = false; swElapsed = 0; swLapCount = 0;
            renderStopwatch();
        }
        updateScreen(true);
        saveState();
        return;
    }

    if (needRefresh) {
        renderHome();
        updateScreen(true);
    }
}

void handlePhoto() {
    bool needRefresh = false;

    if (buttonPressed(BTN_NEXT)) {
        if (!photoFiles.empty()) {
            currentPhotoIndex = (currentPhotoIndex + 1) % photoFiles.size();
            needRefresh = true;
        }
    }
    if (buttonPressed(BTN_PREV)) {
        if (!photoFiles.empty()) {
            currentPhotoIndex = (currentPhotoIndex - 1 + photoFiles.size()) % photoFiles.size();
            needRefresh = true;
        }
    }

    if (needRefresh) {
        renderPhoto(currentPhotoIndex);
        updateScreen(false);
        saveState();
    }
}

void handleBookList() {
    bool needRefresh = false;

    if (buttonPressed(BTN_NEXT)) {
        Serial.println("BTN: NEXT (book list)");
        if (!bookFiles.empty()) {
            currentBookIndex = (currentBookIndex + 1) % bookFiles.size();
            needRefresh = true;
        }
    }
    if (buttonPressed(BTN_PREV)) {
        Serial.println("BTN: PREV (book list)");
        if (!bookFiles.empty()) {
            currentBookIndex = (currentBookIndex - 1 + bookFiles.size()) % bookFiles.size();
            needRefresh = true;
        }
    }
    if (buttonPressed(BTN_EXTRA)) {
        Serial.println("BTN: EXTRA (open book)");
        if (!bookFiles.empty()) {
            appMode = MODE_EBOOK_READ;
            paginateBook(bookFiles[currentBookIndex].c_str());
            if (currentPage >= totalPages) currentPage = 0;
            renderPage(bookFiles[currentBookIndex].c_str(), currentPage);
            updateScreen(true);
            saveState();
        }
        return;
    }

    if (needRefresh) {
        renderBookList();
        updateScreen(true);
    }
}

void handleReading() {
    if (buttonPressed(BTN_NEXT)) {
        Serial.println("BTN: NEXT (page+1)");
        if (currentPage < totalPages - 1) {
            currentPage++;
            renderPage(bookFiles[currentBookIndex].c_str(), currentPage);
            updateScreen(true);
            saveState();
        }
    }
    if (buttonPressed(BTN_PREV)) {
        Serial.println("BTN: PREV (page-1)");
        if (currentPage > 0) {
            currentPage--;
            renderPage(bookFiles[currentBookIndex].c_str(), currentPage);
            updateScreen(true);
            saveState();
        }
    }
    if (buttonPressed(BTN_EXTRA)) {
        Serial.println("BTN: EXTRA (back to list)");
        appMode = MODE_EBOOK_LIST;
        renderBookList();
        updateScreen(true);
        saveState();
    }
}

// ==================== EYE BLINK ANIMATION + TIME ====================

void drawEye(int cx, int cy, int eyeW, int openH, bool drawPupil) {
    // Draw eye outline as top/bottom arcs
    for (int x = -eyeW; x <= eyeW; x++) {
        float t = (float)x / eyeW;
        float curve = sqrt(1.0f - t * t);
        int yTop = (int)(-openH * curve);
        int yBot = (int)(openH * curve);
        canvas.drawPixel(cx + x, cy + yTop, 0);
        canvas.drawPixel(cx + x, cy + yBot, 0);
        canvas.drawPixel(cx + x, cy + yTop + 1, 0);
        canvas.drawPixel(cx + x, cy + yBot - 1, 0);
    }
    if (drawPupil && openH > 10) {
        int irisR = min(openH - 4, 18);
        canvas.fillCircle(cx, cy, irisR, 0);
        canvas.fillCircle(cx - irisR / 3, cy - irisR / 3, irisR / 4, 1);
    }
}

bool syncTimeNTP() {
    const char* ssid = WIFI_SSID;
    const char* pass = WIFI_PASS;
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, pass);
    Serial.print("WiFi connecting");
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 8000) {
        delay(300);
        Serial.print(".");
    }
    Serial.println();
    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("WiFi OK, syncing NTP...");
        configTime(TIMEZONE_OFFSET, 0, "pool.ntp.org", "time.nist.gov");
        struct tm ti;
        if (getLocalTime(&ti, 5000)) {
            Serial.printf("Time: %02d:%02d\n", ti.tm_hour, ti.tm_min);
            WiFi.disconnect(true);
            WiFi.mode(WIFI_OFF);
            return true;
        }
    }
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    return false;
}

// Draw a expanding circle frame (ring)
void drawRing(int cx, int cy, int r, int thickness) {
    for (int t = 0; t < thickness; t++) {
        for (int a = 0; a < 360; a += 1) {
            float rad = a * 3.14159f / 180.0f;
            int px = cx + (int)((r + t) * cos(rad));
            int py = cy + (int)((r + t) * sin(rad));
            if (px >= 0 && px < EPD_WIDTH && py >= 0 && py < EPD_HEIGHT)
                canvas.drawPixel(px, py, 0);
        }
    }
}

void drawNico(int cx, int cy) {
    // Custom block letters: ~110px wide, 40px tall, centered at (cx, cy)
    int startX = cx - 60;
    int y = cy - 20;

    // N
    canvas.fillRect(startX, y, 6, 40, 0);
    canvas.fillRect(startX + 24, y, 6, 40, 0);
    canvas.fillTriangle(startX + 6, y, startX + 6, y + 8, startX + 24, y + 32, 0);
    canvas.fillTriangle(startX + 6, y, startX + 24, y + 32, startX + 24, y + 40, 0);

    // i
    int ix = startX + 38;
    canvas.fillRect(ix, y + 12, 6, 28, 0);
    canvas.fillRect(ix, y, 6, 6, 0);

    // c
    int cxx = startX + 52;
    canvas.fillRect(cxx, y + 12, 6, 28, 0);
    canvas.fillRect(cxx + 6, y + 12, 18, 6, 0);
    canvas.fillRect(cxx + 6, y + 34, 18, 6, 0);

    // o
    int ox = startX + 82;
    canvas.fillRect(ox, y + 12, 6, 28, 0);
    canvas.fillRect(ox + 22, y + 12, 6, 28, 0);
    canvas.fillRect(ox + 6, y + 12, 16, 6, 0);
    canvas.fillRect(ox + 6, y + 34, 16, 6, 0);
}

void playIntroAnimation() {
    int cx = EPD_WIDTH / 2;
    int cy = EPD_HEIGHT / 2;

    // === Frame 1: Name reveal with double border + corner accents ===
    memset(framebuffer, 0xFF, BUF_SIZE);
    canvas.drawRect(4, 4, EPD_WIDTH - 8, EPD_HEIGHT - 8, 0);
    canvas.drawRect(8, 8, EPD_WIDTH - 16, EPD_HEIGHT - 16, 0);
    for (int i = 0; i < 4; i++) {
        int cornX = (i % 2 == 0) ? 12 : EPD_WIDTH - 22;
        int cornY = (i < 2) ? 12 : EPD_HEIGHT - 22;
        canvas.fillRect(cornX, cornY, 10, 10, 0);
        canvas.fillRect(cornX + 2, cornY + 2, 6, 6, 1);
    }
    drawNico(cx, cy - 10);
    canvas.fillRect(cx - 55, cy + 26, 110, 3, 0);
    updateScreen(false);

    // === Frame 2: Name + tagline + sparkles ===
    memset(framebuffer, 0xFF, BUF_SIZE);
    canvas.drawRect(4, 4, EPD_WIDTH - 8, EPD_HEIGHT - 8, 0);
    drawNico(cx, cy - 20);
    canvas.fillRect(cx - 55, cy + 16, 110, 2, 0);
    canvas.setTextSize(1);
    canvas.setTextColor(0);
    const char* tag = "your mobile companion";
    int tw = strlen(tag) * 6;
    canvas.setCursor((EPD_WIDTH - tw) / 2, cy + 26);
    canvas.print(tag);
    for (int i = 0; i < 12; i++) {
        int sx = random(20, EPD_WIDTH - 20);
        int sy = random(20, EPD_HEIGHT - 20);
        if (abs(sx - cx) < 70 && abs(sy - cy) < 35) continue;
        canvas.drawFastHLine(sx - 3, sy, 7, 0);
        canvas.drawFastVLine(sx, sy - 3, 7, 0);
    }
    updateScreen(true);

    delay(1500);
}

// ==================== SETUP & LOOP ====================

void setup() {
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, HIGH);
    pinMode(EPD_CS, OUTPUT);
    pinMode(EPD_DC, OUTPUT);
    pinMode(EPD_RST, OUTPUT);
    pinMode(EPD_MOSI, OUTPUT);
    pinMode(EPD_CLK, OUTPUT);
    pinMode(EPD_BUSY, INPUT);
    digitalWrite(EPD_CS, HIGH);
    digitalWrite(EPD_RST, HIGH);
    digitalWrite(EPD_CLK, LOW);

    pinMode(BTN_PREV, INPUT_PULLUP);
    pinMode(BTN_NEXT, INPUT_PULLUP);
    pinMode(BTN_MODE, INPUT_PULLUP);
    pinMode(BTN_EXTRA, INPUT_PULLUP);

    Serial.begin(115200);
    delay(3000);
    Serial.println("E-Paper v2.0 (Quotes + E-Book)");

    if (!LittleFS.begin(true)) {
        Serial.println("LittleFS mount failed!");
        return;
    }

    // Sync time via WiFi, then play intro animation
    syncTimeNTP();
    playIntroAnimation();

    scanPhotos();
    scanBooks();
    Serial.printf("Found %d photos, %d books\n", photoFiles.size(), bookFiles.size());

    loadState();
    if (currentPhotoIndex >= (int)photoFiles.size()) currentPhotoIndex = 0;
    if (currentBookIndex >= (int)bookFiles.size()) currentBookIndex = 0;

    loadHabit();

    // Start at home screen
    appMode = MODE_HOME;
    renderHome();
    updateScreen(false);

    digitalWrite(LED_PIN, LOW);
    Serial.println("Ready. Mode: HOME");
}

// Demo loop
unsigned long demoTimer = 0;

void loop() {
    if (buttonPressed(BTN_MODE)) {
        Serial.println("BTN: MODE pressed");
        switchMode();
        return;
    }

    switch (appMode) {
        case MODE_HOME:       handleHome();      break;
        case MODE_PHOTO:      handlePhoto();     break;
        case MODE_EBOOK_LIST: handleBookList();  break;
        case MODE_EBOOK_READ: handleReading();   break;
        case MODE_HABIT:      handleHabit();     break;
        case MODE_GAMES_MENU: handleGamesMenu(); break;
        case MODE_GAME_TTT:   handleTTT();       break;
        case MODE_GAME_2048:  handle2048();      break;
        case MODE_GAME_MINES: handleMines();     break;
        case MODE_STOPWATCH:  handleStopwatch(); break;
    }

    delay(50);
}
