#pragma once

#include <Arduino.h>
#include "ui.h"

class BootScene : public CardGFX::Scene {
public:
    static constexpr uint32_t DURATION_MS = 1800;

    explicit BootScene(Scene& next) : Scene("boot"), menu(next) {}

    void onEnter() override { started = millis(); }

    void onTick(uint32_t) override {
        elapsed = millis() - started;
        if (elapsed >= DURATION_MS) CardGFX::scenes().replace(&menu);
        else invalidateOverlay();
    }

    bool onInput(const CardGFX::InputEvent& event) override {
        // Changing scenes also consumes the rest of this frame and cancels repeat.
        if (event.isDown()) CardGFX::scenes().replace(&menu);
        return true;
    }

    void onDrawOverlay(CardGFX::Canvas& fb, const CardGFX::Theme& t) override {
        fb.fill(t.bgPrimary);
        rain(fb);
        if (elapsed < 420) return;

        // Open a cut in the rain, then resolve the offset layers of the wordmark.
        const int half = elapsed < 600 ? (elapsed - 420) * 30 / 180 : 30;
        if (half < 1) return;
        UI::band(fb, 28, 67 - half, 184, half * 2, 22, t.bgPrimary);
        if (half < 30) return;
        const int offset = elapsed < 750 ? (750 - elapsed) / 18 : 0;
        UI::slashes(fb, 49, 44, t.success);
        UI::center(fb, 44, "C A R D P U T E R", t.fgPrimary);
        UI::slashes(fb, 175, 44, t.success);
        UI::logo(fb, 60 + offset, 59, 4, t.success);
        UI::logo(fb, 58 - offset, 57, 4, t.accent);
        fb.drawHLine(58, 92, 124, t.divider);
        fb.drawHLine(58, 92, 124 * elapsed / DURATION_MS, t.accent);
    }

private:
    Scene& menu;
    uint32_t started = 0, elapsed = 0;

    // Procedural scenery only. Derive the trails from column and time, never
    // from the hardware RNG or key material. Glyphs linger as a head passes.
    void rain(CardGFX::Canvas& fb) const {
        static constexpr char hex[] = "0123456789ABCDEF";
        for (int column = 0; column < CardGFX::SCREEN_W / 6; ++column) {
            const uint32_t pattern = (column + 1) * 0x9e3779b9u;
            const int period = 36 + (pattern >> 13) % 46;
            const int length = 7 + (pattern >> 21) % 8;
            const int head = (elapsed / period + (pattern >> 8)) % (17 + length);
            const uint32_t phase = (elapsed + pattern % 150) / 150;
            for (int age = 0; age < length; ++age) {
                const int row = head - age;
                if (row < 0 || row >= 17) continue;
                const int brightness = 20 + 225 * (length - age) * (length - age) / (length * length);
                const uint16_t color = age == 0 ? UI::rgb565(200, 255, 225)
                    : UI::rgb565(brightness / 6, brightness, brightness / 2);
                const uint32_t index = pattern + row * 0x45d9f3bu + phase * 0x27d4eb2du;
                const char glyph[] = {hex[(index ^ (index >> 16)) & 15], 0};
                fb.drawText(column * 6, row * 8, glyph, color);
            }
        }
    }
};
