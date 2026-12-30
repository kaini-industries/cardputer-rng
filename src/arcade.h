#pragma once

#include "ui.h"

namespace UI {
inline void star(Canvas& fb, int x, int y, uint16_t color, int size = 2) {
    fb.drawHLine(x - size, y, 2 * size + 1, color);
    fb.drawVLine(x, y - size, 2 * size + 1, color);
}

// Keep the center clear for the result and the thirteen-character flip prompt.
inline void stage(Canvas& fb, const Theme& t) {
    fb.fillRect(0, BAR, SCREEN_W, BODY, t.bgPrimary);
    for (int i = 0; i < 28; ++i) {
        const int x = (i * 53 + 13) % SCREEN_W;
        const int y = (i * 29 + 3) % 48 + 16;
        if (x < 70 || x > 170) fb.setPixel(x, y, t.border);
    }
    star(fb, 48, 29, t.accentMuted);
    star(fb, 204, 45, t.border);
    skyline(fb, 0, 98, 40, t);
    skyline(fb, SCREEN_W - 40, 98, 40, t);
    for (int side : {0, 1}) {
        const int x = side ? SCREEN_W - 1 : 0;
        const int dir = side ? -1 : 1;
        for (int i = 0; i < 3; ++i)
            fb.drawLine(x + dir * (15 + i * 12), 98, x + dir * (i * 17 - 4), FOOT - 1, t.divider);
        for (int y : {98, 102, 109, 119}) {
            const int w = 40;
            fb.drawHLine(side ? SCREEN_W - w : 0, y, w, y == 98 ? t.accentMuted : t.divider);
        }
    }
}
} // namespace UI
