#ifndef COIN_SCENE_H
#define COIN_SCENE_H

#include <cardgfx.h>
#include <esp_random.h>
#include <cmath>

using namespace CardGFX;

// =====================================================================
// Coin Flip Scene
// =====================================================================

class CoinScene : public Scene {
public:
    StatusBar topBar;
    Label hintLabel;

    bool hasResult = false;
    bool isHeads = false;
    uint8_t animFrames = 0;

    static constexpr uint8_t ANIM_TOTAL = 12; // ~400ms at 30 FPS

    CoinScene() : Scene("coin") {}

    void setup() {
        topBar.setBounds({0, 0, SCREEN_W, 11});
        topBar.setCenter("COIN FLIP");
        topBar.setDrawSeparator(true);
        addWidget(&topBar);

        hintLabel.setBounds({0, SCREEN_H - 11, SCREEN_W, 11});
        hintLabel.setAlign(Label::Align::Center);
        hintLabel.setScale(1);
        addWidget(&hintLabel);
    }

    void onEnter() override {
        animFrames = 0;
        hasResult = false;
        hintLabel.setText("[`] Menu  (top-left key)");
        topBar.markDirty();
    }

    void onTick(uint32_t dt_ms) override {
        if (animFrames > 0) {
            animFrames--;
            invalidateOverlay();
        }
    }

    bool onInput(const InputEvent& event) override {
        if (!event.isDown()) return false;

        if (event.key == Key::ESCAPE) {
            CardGFX::scenes().pop(Transition::SlideRight);
            return true;
        }
        if (animFrames > 0) return true;

        if (event.key == Key::ENTER) {
            isHeads = (esp_random() & 1U) == 0;
            hasResult = true;
            animFrames = ANIM_TOTAL;
            hintLabel.setText("[ENT] Flip  [`] Menu");
            return true;
        }

        return false;
    }

    void onDrawOverlay(Canvas& fb, const Theme& theme) override {
        bool animating = (animFrames > 0);

        fb.fillRect(0, 12, SCREEN_W, SCREEN_H - 23, theme.bgPrimary);

        int16_t cx = SCREEN_W / 2;
        int16_t cy = 55;
        int16_t r = 28;

        if (animating) {
            // One turn in 12 frames. Change faces only as the rim passes
            // edge-on, then open smoothly onto the preselected result.
            static constexpr uint8_t radii[] = {28, 24, 14, 3, 14, 24};
            const int halfW = radii[animFrames % 6];
            const bool showHeads = (animFrames > 3 && animFrames < 9) ? !isHeads : isHeads;
            const uint16_t color = halfW == 3 ? theme.warning
                                              : (showHeads ? theme.accent : theme.success);
            for (int y = -r; y <= r; ++y) {
                const int dx = int(halfW * std::sqrt(float(r * r - y * y)) / r + 0.5f);
                fb.drawHLine(cx - dx, cy + y, 2 * dx + 1, color);
            }
            if (halfW > 12) {
                const char* letter = showHeads ? "H" : "T";
                fb.drawText(cx - 7, cy - 10, letter, theme.bgPrimary, 3);
            }
        } else {
            // A gold question mark invites the first flip without picking a side.
            uint16_t coinColor = !hasResult ? theme.warning : (isHeads ? theme.accent : theme.success);
            fb.fillCircle(cx, cy, r, coinColor);
            fb.drawCircle(cx, cy, r, theme.fgPrimary);
            fb.drawCircle(cx, cy, r - 4, theme.bgPrimary);

            const char* letter = !hasResult ? "?" : (isHeads ? "H" : "T");
            fb.drawText(cx - 7, cy - 10, letter, theme.bgPrimary, 3);

            const char* resultText = !hasResult ? "ENTER to flip" : (isHeads ? "HEADS" : "TAILS");
            int16_t tw = fb.textWidth(resultText, 2);
            int16_t tx = (SCREEN_W - tw) / 2;
            fb.drawText(tx, cy + r + 6, resultText, coinColor, 2);
        }
    }
};

#endif // COIN_SCENE_H
