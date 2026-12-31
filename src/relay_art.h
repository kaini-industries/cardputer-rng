#pragma once

#include "arcade.h"

namespace RelayArt {
using CardGFX::Canvas;
using CardGFX::Theme;
using CardGFX::SCREEN_W;
using UI::rgb565;

constexpr int ACCEL_X = 28, GYRO_X = 211;

// Each widget clips the same fixed star field to its own rows.
inline void stars(Canvas& fb, const Theme& t, int top) {
    for (int i = 0; i < 64; ++i) {
        const int x = (13 + i * 53) % SCREEN_W;
        const int y = 16 + (i * i * 7 + i * 13) % 68;
        if (((x < 53 || x > 186) && y < 43) || (x > 90 && x < 149)) continue;
        fb.setPixel(x, y - top, i % 3 ? t.divider : t.border);
    }
}

struct Ink {
    uint16_t trail[4];  // Brightest first. The sun uses the first three levels.
    uint16_t flash;
};

inline Ink inkFor(bool gyro, const Theme& t) {
    if (gyro) return {{t.success, rgb565(222, 52, 123), rgb565(154, 56, 111),
                       rgb565(99, 32, 74)}, rgb565(255, 182, 214)};
    return {{t.accent, rgb565(33, 197, 140), rgb565(16, 130, 99),
             t.accentMuted}, rgb565(173, 255, 222)};
}

// The static widget begins at screen row 76, just below the two tower roofs.
inline void drawBase(Canvas& fb, const Theme& t) {
    fb.fill(t.bgPrimary);
    stars(fb, t, 76);
    UI::skyline(fb, 0, 28, SCREEN_W, t);
    for (int side = 0; side < 2; ++side) {
        const int x = side ? GYRO_X : ACCEL_X;
        const Ink ink = inkFor(side, t);
        fb.fillRect(x - 7, 0, 15, 28, t.bgPrimary);
        fb.drawVLine(x - 7, 0, 28, t.border);
        fb.drawVLine(x + 7, 0, 28, t.bgTertiary);
        for (int i = 0; i < 6; ++i) {
            fb.fillRect(x - 4, 3 + 4 * i, 5, 2, ink.trail[3]);
            fb.fillRect(x + 3, 3 + 4 * i, 2, 2, i % 3 ? t.border : ink.trail[2]);
        }
    }
    fb.drawHLine(0, 28, SCREEN_W, t.divider);
    UI::center(fb, 34, "IMU reports  /  Key bytes on request", t.fgSecondary);
}

// All sky coordinates below are local to the 56-row widget at screen row 20.
inline void drawSource(Canvas& fb, const Theme& t, bool gyro, const Ink& ink,
                       bool enabled, bool live) {
    const int x = gyro ? GYRO_X : ACCEL_X;
    const int left = x - (gyro ? 17 : 20);
    if (gyro) {
        fb.fillRect(left, 2, 3, 3, ink.trail[0]);
        fb.fillRect(left + 5, 2, 3, 3, ink.trail[0]);
    } else UI::band(fb, left, 0, 7, 7, 3, ink.trail[0]);
    fb.drawText(left + 11, 0, gyro ? "GYRO" : "ACCEL", t.fgPrimary);
    fb.drawText(x - (enabled ? 12 : 9), 11, !enabled ? "OFF" : live ? "LIVE" : "IDLE",
                live ? ink.trail[0] : t.fgSecondary);

    fb.fillRect(x - 5, 53, 11, 3, t.bgPrimary);
    fb.drawHLine(x - 5, 53, 11, ink.trail[2]);
    fb.fillRect(x - 4, 51, 9, 2, t.bgTertiary);
    fb.drawVLine(x, 42, 10, t.fgSecondary);
    fb.drawHLine(x - 2, 47, 5, t.border);
    if (live) UI::star(fb, x, 41, ink.trail[2], 3);
    fb.fillRect(x - 1, 40, 3, 3, live ? ink.trail[0] : t.border);
    if (live) fb.setPixel(x, 41, t.fgPrimary);
}

struct Point { int x, y; };

// Parameterize 600 ms in fifths of a millisecond for the 49.2 ms gyro spacing.
// Round (64t, 41 - 12t - 82t(1-t)) to the nearest pixel with 32-bit arithmetic.
inline constexpr Point arc(bool gyro, int ticks) {
    constexpr int duration = 3000;
    const int dx = (64 * ticks + duration / 2) / duration;
    const int rise = ticks * (94 * duration - 82 * ticks);
    const int y = (41 * duration * duration + duration * duration / 2 - rise)
                  / (duration * duration);
    return {gyro ? GYRO_X - dx : ACCEL_X + dx, y};
}

inline void flight(Canvas& fb, const Theme& t, bool gyro, const Ink& ink, int ageMs) {
    for (int i = 9; i >= 0; --i) {
        const int ms = ageMs - 10 * i;
        if (ms < 0 || ms >= 600) continue;
        const int ticks = ms * 5;
        const Point p = arc(gyro, ticks);
        if (i) {
            fb.setPixel(p.x, p.y, ink.trail[i >= 6 ? 3 : i / 2]);
        } else if (gyro) {
            fb.fillRect(p.x - 1, p.y - 1, 3, 3, ink.trail[0]);
            fb.setPixel(p.x, p.y, t.fgPrimary);
            constexpr int dotDelay = 246;
            const Point q = arc(gyro, ticks < dotDelay ? 0 : ticks - dotDelay);
            fb.fillRect(q.x - 1, q.y - 1, 3, 3, ink.trail[0]);
        } else {
            UI::band(fb, p.x - 2, p.y - 2, 5, 5, 2, ink.trail[0]);
            fb.drawVLine(p.x, p.y - 1, 2, t.fgPrimary);
        }
    }
}

inline void sun(Canvas& fb, const Theme& t, const Ink (&ink)[2],
                const uint8_t (&slots)[6], unsigned stripe, bool animate) {
    // RGB565 dusk gradient and half-widths of the visible rows of a 27px radius disk.
    static constexpr uint16_t colors[] = {
        0xe210, 0xd9af, 0xc98e, 0xb98d, 0xa96c, 0x99cd,
        0x814a, 0x7129, 0x6909, 0x5109, 0x3109
    };
    static constexpr uint8_t widths[][3] = {
        {7,10,12}, {16,18,19}, {21,22,23}, {24,25,25}, {26,26,26},
        {26,27,26}, {26,26,26}, {25,25,24}, {23,22,21}, {19,18,16}, {12,10,7}
    };
    for (int j = 0; j < 11; ++j) {
        const unsigned age = (stripe + 11 - j) % 11;
        const uint8_t bits = animate && age < 3 ? slots[3 + age] : 0;
        const int y = 3 + 5 * j;
        for (int row = 0; row < 3; ++row) {
            const int half = widths[j][row];
            for (int side = 0; side < 2; ++side) {
                uint16_t color = colors[j];
                if (bits & (1 << side))
                    color = age == 0 && row == 0 ? ink[side].flash : ink[side].trail[age];
                fb.drawHLine(side ? 120 : 120 - half, y + row, half, color);
            }
        }
        if (bits == 3 && age == 0) fb.fillRect(119, y, 2, 3, t.fgPrimary);
    }
}

inline void drawSky(Canvas& fb, const Theme& t, const uint8_t (&slots)[6],
                    unsigned stripe, unsigned phaseMs, bool enabled, bool still) {
    const Ink ink[] = {inkFor(false, t), inkFor(true, t)};
    fb.fill(t.bgPrimary);
    stars(fb, t, 20);
    UI::star(fb, 61, 4, t.accentMuted, 1);
    UI::star(fb, 79, 45, t.border, 1);
    UI::star(fb, 9, 31, t.border, 1);
    UI::star(fb, 159, 1, ink[1].trail[2], 1);
    UI::star(fb, 226, 29, t.accentMuted, 1);
    UI::star(fb, 168, 52, t.accentMuted, 1);

    // Only these three antennae in UI::skyline extend above screen row 76.
    fb.setPixel(46, 55, t.success);
    fb.setPixel(186, 55, t.success);
    fb.setPixel(116, 53, t.success);
    fb.drawVLine(116, 54, 2, t.border);

    uint8_t active = 0;
    for (uint8_t mask : slots) active |= mask;
    const bool animate = enabled && !still;
    for (int side = 0; side < 2; ++side) {
        const int bit = 1 << side;
        drawSource(fb, t, side, ink[side], enabled, enabled && (active & bit));
        if (!animate) continue;
        // A tail lingers for up to 90 ms after its head reaches the sun.
        for (int i = 0; i <= 3; ++i)
            if (slots[i] & bit) flight(fb, t, side, ink[side], i * 200 + phaseMs);
    }
    sun(fb, t, ink, slots, stripe, animate);
}

// A single static widget covers rows 20–121 on the original and v1.1.
// The main loop checks the controller before every frame and halts on loss.
// This view never samples the RNG or infers a measure of key strength.
inline void drawOriginal(Canvas& fb, const Theme& t, bool details) {
    if (details) {
        auto row = [&](int y, const char* label, const char* value, uint16_t color) {
            fb.drawText(11, y, label, t.fgSecondary);
            fb.drawText(228 - fb.textWidth(value), y, value, color);
        };
        row(0, "Source", "ESP32-S3 hardware RNG", t.fgPrimary);
        row(14, "Radio", "Bluetooth enabled", t.accent);
        row(28, "Motion", "No sensor on this model", t.fgPrimary);
        row(42, "Key size", "8 x 32 bytes", t.fgPrimary);
    } else {
        for (int i = 0; i < 53; ++i) {
            const int x = (13 + i * 53) % SCREEN_W;
            const int y = (i * i * 7 + i * 13) % 68 - 4;
            if ((y >= 8 && y < 37) || (x > 87 && x < 153)) continue;
            fb.setPixel(x, y, i % 3 ? t.divider : t.border);
        }
        const Ink ink[] = {inkFor(false, t), inkFor(true, t)};
        constexpr uint8_t noReports[6]{};
        sun(fb, t, ink, noReports, 0, false);
        UI::star(fb, 45, 4, t.border);
        UI::star(fb, 195, 4, t.border);
        fb.drawText(9, 13, "HARDWARE RNG", t.fgPrimary);
        fb.drawText(21, 26, "ESP32-S3", t.accent);
        fb.drawText(168, 13, "BLUETOOTH", t.fgPrimary);
        fb.drawText(174, 26, "ENABLED", t.accent);
    }
    UI::skyline(fb, 0, 84, SCREEN_W, t);
    fb.drawHLine(0, 84, SCREEN_W, t.divider);
    UI::center(fb, 90, details ? "Key bytes drawn only on request"
                               : "No motion sensor on this model", t.fgSecondary);
}

} // namespace RelayArt
