#pragma once

#include "ui.h"
#include <initializer_list>

class DiePicker : public CardGFX::List {
    struct Point { int8_t x, y; };

    static void path(CardGFX::Canvas& fb, uint16_t color, std::initializer_list<Point> points) {
        auto prev = points.begin();
        for (auto p = prev + 1; p != points.end(); ++p) {
            fb.drawLine(167 + prev->x, 54 + prev->y, 167 + p->x, 54 + p->y, color);
            prev = p;
        }
    }

    // Silhouettes and facet edges, in local coordinates around the die center.
    void wireframe(CardGFX::Canvas& fb, const CardGFX::Theme& t) const {
        const auto rim = t.accent, facet = t.success;
        switch (selected()) {
            case 0: // tetrahedron
                path(fb, rim, {{0,-45},{44,27},{0,43},{-44,27},{0,-45}});
                path(fb, facet, {{0,-44},{0,42}});
                break;
            case 1: // cube
                path(fb, rim, {{0,-45},{39,-23},{39,23},{0,45},{-39,23},{-39,-23},{0,-45}});
                path(fb, facet, {{-38,-23},{0,0},{38,-23}});
                path(fb, facet, {{0,0},{0,44}});
                break;
            case 2: // octahedron
                path(fb, rim, {{0,-46},{43,0},{0,46},{-43,0},{0,-46}});
                path(fb, facet, {{0,-45},{-16,12},{0,45}});
                path(fb, facet, {{-42,0},{-16,12},{42,0}});
                break;
            case 3: // d10 and percentile die
            case 6:
                path(fb, rim, {{0,-44},{45,-6},{38,13},{0,44},{-45,6},{-38,-13},{0,-44}});
                path(fb, facet, {{-38,-13},{-14,10},{0,-43},{17,-10},{38,13}});
                path(fb, facet, {{-44,6},{-14,10},{0,43},{17,-10},{44,-6}});
                break;
            case 4: // dodecahedron
                path(fb, rim, {{0,-45},{27,-36},{43,-14},{43,14},{27,36},{0,45},
                               {-27,36},{-43,14},{-43,-14},{-27,-36},{0,-45}});
                path(fb, facet, {{0,-45},{0,-25},{24,-8},{15,21},{-15,21},{-24,-8},{0,-25}});
                for (int8_t s : {-1, 1}) {
                    path(fb, facet, {{int8_t(s * 24),-8},{int8_t(s * 43),-14}});
                    path(fb, facet, {{int8_t(s * 15),21},{int8_t(s * 27),36}});
                }
                break;
            case 5: // icosahedron
                path(fb, rim, {{0,-45},{40,-23},{40,23},{0,45},{-40,23},{-40,-23},{0,-45}});
                path(fb, facet, {{0,-45},{-26,-15},{26,-15},{0,-45}});
                path(fb, facet, {{-40,-23},{-26,-15},{-40,23},{0,30},{40,23},{26,-15},{40,-23}});
                path(fb, facet, {{-26,-15},{0,30},{26,-15}});
                path(fb, facet, {{0,30},{0,45}});
                break;
        }
    }

    void onDraw(CardGFX::Canvas& fb, const CardGFX::Theme& t) override {
        fb.fill(t.bgPrimary);
        for (int i = 0; i < itemCount(); ++i) {
            const int y = 2 + 15 * i;
            if (selected() == i) {
                UI::band(fb, 4, y, 84, 15, 6, t.accent);
                UI::band(fb, 84, y, 10, 15, 6, t.success);
            }
            fb.drawText(20, y + 1, getItem(i), selected() == i ? t.bgPrimary : t.fgPrimary, 2);
        }
        for (int x = 103; x < 240; x += 8)
            for (int y = 6; y < 108; y += 8) fb.setPixel(x, y, t.divider);
        wireframe(fb, t);
        const char* name = getItem(selected());
        const int width = fb.textWidth(name, 2);
        fb.fillRect(167 - width / 2 - 5, 44, width + 10, 20, t.bgPrimary);
        fb.drawText(167 - width / 2, 47, name, t.fgPrimary, 2);
    }
};
