#pragma once

#include <cardgfx.h>
#include <cstring>

// Shared drawing for the Cardputer's 240 x 135 panel. Keep the center 109 pixels
// available for all thirteen key rows or the seven full-size die labels.
namespace UI {
using namespace CardGFX;
using HAL::rgb565;

constexpr int BAR = 13;
constexpr int FOOT = SCREEN_H - BAR;
constexpr int BODY = FOOT - BAR;

// Enter is dispatched before printable navigation keys on the matrix.
// A simultaneous move takes precedence over selecting the previous row.
inline bool movingSelection(const InputManager& keys) {
    return keys.isKeyPressed(Key::UP) || keys.isKeyPressed(Key::DOWN) ||
           keys.isKeyPressed(';') || keys.isKeyPressed(':') ||
           keys.isKeyPressed('.') || keys.isKeyPressed('>');
}

inline Theme nightTheme() {
    Theme t = Themes::Dark;
    t.bgPrimary   = rgb565(5, 8, 20);
    t.bgSecondary = rgb565(15, 24, 44);
    t.bgTertiary  = rgb565(30, 43, 67);
    t.fgPrimary   = rgb565(222, 242, 255);
    t.fgSecondary = rgb565(154, 185, 214);
    t.accent      = rgb565(78, 255, 170);
    t.accentMuted = rgb565(14, 79, 71);
    t.success     = rgb565(255, 87, 158);
    t.warning     = rgb565(255, 204, 100);
    t.error       = rgb565(255, 99, 105);
    t.border      = rgb565(62, 80, 116);
    t.divider     = rgb565(36, 52, 79);
    return t;
}

inline void center(Canvas& fb, int y, const char* text, uint16_t color, int scale = 1) {
    fb.drawText((fb.width() - fb.textWidth(text, scale)) / 2, y, text, color, scale);
}

// A parallelogram with angled ends, used for labels and selection marks.
inline void band(Canvas& fb, int x, int y, int w, int h, int cut, uint16_t color) {
    if (h < 2 || w <= cut) return;
    for (int i = 0; i < h; ++i) {
        const int offset = cut * (h - 1 - i) / (h - 1);
        fb.drawHLine(x + offset, y + i, w - cut, color);
    }
}

inline void slashes(Canvas& fb, int x, int y, uint16_t color) {
    for (int i = 0; i < 3; ++i) band(fb, x + 5 * i, y, 6, 7, 3, color);
}

class Header : public Widget {
public:
    Header() { setBounds({0, 0, SCREEN_W, BAR}); }
    void setLeft(const char* text)   { set(left, text); }
    void setRight(const char* text)  { set(right, text); }
    void setCenter(const char* text) { set(title, text); }

    void onDraw(Canvas& fb, const Theme& t) override {
        fb.fill(t.bgSecondary);
        fb.drawHLine(0, BAR - 1, SCREEN_W, t.divider);
        const int width = fb.textWidth(title) + 22;
        band(fb, (SCREEN_W - width) / 2, 0, width, BAR, 6, t.accent);
        center(fb, 3, title, t.bgPrimary);
        if (*left) fb.drawText(5, 3, left, t.fgPrimary);
        else slashes(fb, 5, 3, t.success);
        if (*right) fb.drawText(SCREEN_W - 5 - fb.textWidth(right), 3, right, t.fgPrimary);
        else slashes(fb, SCREEN_W - 21, 3, t.success);
    }

private:
    using Segment = char[24];
    Segment left{}, title{}, right{};
    void set(Segment& dest, const char* text) {
        std::strncpy(dest, text, sizeof(dest) - 1);
        markDirty();
    }
};

// Reuse the existing [KEY] notation. A keycap takes exactly the space of
// the bracketed text, even on the 40-character key-view shortcut line.
inline void shortcuts(Canvas& fb, int y, const char* text, const Theme& t) {
    int x = (SCREEN_W - fb.textWidth(text)) / 2;
    bool key = false;
    for (const char* p = text; *p; ++p, x += 6) {
        if (*p == '[') {
            const char* end = std::strchr(p, ']');
            if (end) {
                fb.fillRect(x + 2, y - 2, (end - p + 1) * 6 - 5, 11, t.accent);
                key = true;
                continue;
            }
        }
        if (*p == ']' && key) {
            key = false;
            continue;
        }
        const char glyph[] = {*p, 0};
        fb.drawText(x, y, glyph, key ? t.bgPrimary : t.fgPrimary);
    }
}

class Hint : public Label {
public:
    Hint() { setBounds({0, FOOT, SCREEN_W, BAR}); }

    void onDraw(Canvas& fb, const Theme& t) override {
        fb.fill(t.bgSecondary);
        fb.drawHLine(0, 0, SCREEN_W, t.divider);
        shortcuts(fb, 3, text(), t);
    }
};

// Hand-lettered 29 x 7 wordmark with a one-in-three italic slant.
inline void logo(Canvas& fb, int x, int y, int scale, uint16_t ink) {
    static constexpr uint16_t letters[][7] = {
        {0b111111110, 0b110000011, 0b110000011, 0b111111110, 0b110011100, 0b110001110, 0b110000111},
        {0b111000011, 0b111100011, 0b111110011, 0b110111011, 0b110011111, 0b110001111, 0b110000111},
        {0b011111111, 0b110000000, 0b110000000, 0b110011111, 0b110000011, 0b110000011, 0b011111111}
    };
    for (const auto& letter : letters) {
        for (int i = 0; i < 7 * scale; ++i) {
            int start = x + (7 * scale - 1 - i) / 3;
            for (int j = 0; j < 9; ++j)
                if (letter[i / scale] & (256 >> j))
                    fb.drawHLine(start + j * scale, y + i, scale, ink);
        }
        x += 10 * scale;
    }
}

// Two layers of rooftops, antennae and lit windows. The pattern is fixed so
// selecting an item or returning to a screen doesn't move the skyline.
inline void skyline(Canvas& fb, int x, int base, int width, const Theme& t) {
    static constexpr uint8_t heights[] = {10, 15, 6, 12, 21, 14, 7, 10, 5, 16, 9, 23, 11, 17};
    for (int i = 0; i < width; i += 6) {
        const int h = 5 + (i * 7 % 13);
        fb.fillRect(x + i, base - h, width - i < 6 ? width - i : 6, h, rgb565(50, 34, 76));
    }
    for (int i = 0; i < width / 10; ++i) {
        const int h = heights[i % (sizeof(heights) / sizeof(heights[0]))];
        const int bx = x + i * 10, by = base - h;
        fb.fillRect(bx, by, 10, h, t.bgPrimary);
        fb.drawVLine(bx, by, h, t.bgTertiary);
        if (h >= 15) {
            fb.fillRect(bx + 2, by - 2, 6, 2, t.bgPrimary);
            fb.drawVLine(bx + 6, by - 7, 6, t.border);
            fb.setPixel(bx + 6, by - 8, t.success);
        }
        const uint16_t glow = i % 3 ? t.accentMuted : rgb565(154, 56, 111);
        for (int j = 2; j < h; j += 3) {
            if ((i + j) % 4) fb.drawHLine(bx + 2, by + j, 2, glow);
            if ((i * 2 + j) % 5) fb.drawHLine(bx + 6, by + j, 2, t.border);
        }
    }
}

} // namespace UI
