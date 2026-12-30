#ifndef COIN_SCENE_H
#define COIN_SCENE_H

#include "arcade.h"
#include <esp_random.h>
#include <cmath>
#include <cstdio>

using namespace CardGFX;

// =====================================================================
// Coin Flip Scene
// =====================================================================

class CoinScene : public Scene {
public:
    UI::Header topBar;
    UI::Hint hintLabel;

    bool hasResult = false;
    bool isHeads = false;
    bool bestOfThree = false;
    uint8_t heads = 0;
    uint8_t tails = 0;
    uint8_t animFrames = 0;

    static constexpr uint8_t ANIM_TOTAL = 12; // ~400ms at 30 FPS

    CoinScene() : Scene("coin") {}

    void setup() {
        addWidget(&topBar);
        addWidget(&hintLabel);
    }

    void onEnter() override {
        resetGame(false);
    }

    void onTick(uint32_t dt_ms) override {
        if (animFrames > 0) {
            animFrames--;
            // Reveal the point only when the coin lands.
            if (bestOfThree && animFrames == 0) {
                if (isHeads) ++heads;
                else ++tails;
                updateScore();
                if (matchWon()) hintLabel.setText("[ENT] Rematch  [SPC] Single  [`] Menu");
            }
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

        if (event.key == Key::SPACE) {
            resetGame(!bestOfThree);
            return true;
        }
        if (event.key == Key::ENTER) {
            if (matchWon()) resetGame(true);
            isHeads = (esp_random() & 1U) == 0;
            hasResult = true;
            animFrames = ANIM_TOTAL;
            hintLabel.setText(bestOfThree ? "[ENT] Flip  [SPC] Single  [`] Menu"
                                          : "[ENT] Flip  [SPC] Best of 3  [`] Menu");
            return true;
        }

        return false;
    }

    void onDrawOverlay(Canvas& fb, const Theme& theme) override {
        UI::stage(fb, theme);
        // Project the two faces onto a changing ellipse. Swap faces only as
        // the ridged edge passes through view, then land on the chosen side.
        static constexpr uint8_t radii[] = {28, 24, 14, 3, 14, 24};
        constexpr int cx = SCREEN_W / 2, cy = 55, r = 28;
        const int halfW = radii[animFrames % 6];
        const bool headsUp = (animFrames > 3 && animFrames < 9) ? !isHeads : isHeads;
        const uint16_t face = (!hasResult || halfW == 3) ? theme.warning
                             : (headsUp ? theme.accent : theme.success);
        for (int y = -r; y <= r; ++y) {
            const int dx = int(halfW * std::sqrt(float(r * r - y * y)) / r + 0.5f);
            fb.drawHLine(cx - dx, cy + y + 3, 2 * dx + 1, theme.border);
            fb.drawHLine(cx - dx, cy + y, 2 * dx + 1, face);
            if (dx > 6) {
                fb.drawHLine(cx - dx + 2, cy + y, 2, theme.bgPrimary);
                fb.drawHLine(cx + dx - 3, cy + y, 2, theme.bgPrimary);
            }
        }
        if (halfW == r) {
            fb.drawCircle(cx, cy, r, theme.fgPrimary);
            fb.drawCircle(cx, cy, r - 4, theme.bgPrimary);
            for (int x = -16; x <= 16; x += 4)
                fb.drawVLine(cx + x, cy + 26 - x * x / 52, 3, theme.bgPrimary);
        }
        if (halfW > 12)
            UI::center(fb, cy - 10, !hasResult ? "?" : (headsUp ? "H" : "T"), theme.bgPrimary, 3);

        if (animFrames) return;
        if (matchWon()) {
            for (int x : {70, 170}) {
                UI::star(fb, x, 47, theme.warning, 5);
                UI::star(fb, x + 9, 35, theme.fgPrimary);
            }
        }
        const char* result = !hasResult ? "ENTER to flip" : (isHeads ? "HEADS" : "TAILS");
        if (matchWon()) result = isHeads ? "HEADS WIN!" : "TAILS WIN!";
        UI::center(fb, 89, result, face, 2);
    }

private:
    bool matchWon() const { return heads == 2 || tails == 2; }

    void updateScore() {
        char text[12];
        snprintf(text, sizeof(text), "HEADS %u", heads);
        topBar.setLeft(bestOfThree ? text : "");
        snprintf(text, sizeof(text), "TAILS %u", tails);
        topBar.setRight(bestOfThree ? text : "");
    }

    void resetGame(bool match) {
        bestOfThree = match;
        heads = tails = 0;
        animFrames = 0;
        hasResult = false;
        topBar.setCenter(match ? "BEST OF 3" : "COIN FLIP");
        updateScore();
        hintLabel.setText(match ? "[SPC] Single flip  [`] Menu" : "[SPC] Best of 3  [`] Menu");
        invalidateOverlay();
    }
};

#endif // COIN_SCENE_H
