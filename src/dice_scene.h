#ifndef DICE_SCENE_H
#define DICE_SCENE_H

#include "arcade.h"
#include "die_picker.h"
#include <esp_random.h>
#include <cstdio>

using namespace CardGFX;

// =====================================================================
// Dice Roller Scene
// =====================================================================

class DiceScene : public Scene {
public:
    UI::Header topBar;
    UI::Hint hintLabel;
    DiePicker diceList;

    bool hasResult = false;
    bool selectingDie = true;
    uint8_t selectedDie = 0;
    uint16_t lastResult = 0;
    uint16_t secondResult = 0;  // Zero denotes a single die.
    uint8_t animFrames = 0;

    static constexpr uint16_t DICE_SIDES[] = {4, 6, 8, 10, 12, 20, 100};
    static constexpr uint8_t ANIM_TOTAL = 15; // ~500ms at 30 FPS

    DiceScene() : Scene("dice") {}

    void setup() {
        topBar.setCenter("DICE ROLLER");
        addWidget(&topBar);

        diceList.setBounds({0, UI::BAR, SCREEN_W, UI::BODY});
        for (auto sides : DICE_SIDES) {
            char label[8];
            snprintf(label, sizeof(label), "d%u", sides);
            diceList.addItem(label);
        }
        diceList.setOnSelect([this](uint8_t index, const char*) {
            const auto& keys = CardGFX::input();
            if (keys.isKeyDown(Key::SPACE) || keys.isBackActive() || keys.isKeyDown('2') ||
                UI::movingSelection(keys)) return;
            roll(index, false);
        });
        addWidget(&diceList, true);

        addWidget(&hintLabel);
    }

    void onEnter() override {
        showDieSelection();
    }

    void onTick(uint32_t dt_ms) override {
        if (animFrames > 0) {
            animFrames--;
            invalidateOverlay();
        }
    }

    bool onInput(const InputEvent& event) override {
        if (!event.isDown()) return false;

        if (!selectingDie && (event.key == Key::ESCAPE || event.key == Key::SPACE)) {
            // The list regains focus in this same scene. Drop any simultaneous
            // Enter or pending navigation so it cannot select another roll.
            CardGFX::input().clearEvents();
            CardGFX::input().cancelRepeat();
            showDieSelection();
            return true;
        }
        if (event.key == Key::ESCAPE) {
            CardGFX::scenes().pop(Transition::SlideRight);
            return true;
        }
        if (animFrames > 0) return true;

        if (selectingDie && event.key == '2') {
            const auto& keys = CardGFX::input();
            if (!keys.isBackActive() && !keys.isKeyDown(Key::SPACE) && !keys.isKeyDown(Key::ENTER) &&
                !UI::movingSelection(keys))
                roll(diceList.selected(), true);
            return true;
        }
        if (!selectingDie && hasResult && event.key == Key::ENTER) {
            if (CardGFX::input().isKeyDown(Key::SPACE)) return true;
            roll(selectedDie, secondResult != 0);
            return true;
        }

        return false;
    }

    void onDrawOverlay(Canvas& fb, const Theme& theme) override {
        if (!hasResult || selectingDie) return;

        uint16_t sides = DICE_SIDES[selectedDie];
        bool animating = (animFrames > 0);

        UI::stage(fb, theme);

        // The scramble is cosmetic. Both results are fixed before the first frame.
        uint16_t displayNum = lastResult + secondResult;
        if (animating) {
            displayNum = (esp_random() % sides) + 1;
            if (secondResult) displayNum += (esp_random() % sides) + 1;
        }

        char resultStr[8];
        snprintf(resultStr, sizeof(resultStr), "%u", displayNum);

        const int scale = animating ? 3 : 4;
        // The reticle contracts as the scramble settles.
        const int extent = 44 + animFrames;
        for (int side : {-1, 1}) {
            const int x = SCREEN_W / 2 + side * extent;
            const int left = side > 0 ? x - 9 : x;
            for (int y : {32, 73}) {
                fb.drawHLine(left, y, 10, theme.success);
                fb.drawVLine(x, y == 32 ? y : y - 8, 9, theme.success);
            }
        }
        UI::center(fb, animating ? 42 : 39, resultStr, theme.accent, scale);

        char dieLabel[16];
        if (secondResult && !animating)
            snprintf(dieLabel, sizeof(dieLabel), "%u + %u", lastResult, secondResult);
        else
            snprintf(dieLabel, sizeof(dieLabel), secondResult ? "2d%u" : "d%u", sides);
        UI::center(fb, 78, dieLabel, theme.fgPrimary, 2);

        if (animating) return;
        const char* badge = nullptr;
        if (secondResult == lastResult) badge = "DOUBLES!";
        else if (!secondResult && sides == 20 && lastResult == 20) badge = "NAT 20!";
        if (badge) {
            UI::star(fb, 61, 108, theme.warning, 3);
            UI::star(fb, 179, 108, theme.warning, 3);
            UI::center(fb, 101, badge, theme.warning, 2);
        }
    }

private:
    void roll(uint8_t index, bool pair) {
        selectedDie = index;
        uint16_t sides = DICE_SIDES[selectedDie];
        lastResult = rollUnbiased(sides);
        secondResult = pair ? rollUnbiased(sides) : 0;
        hasResult = true;
        selectingDie = false;
        animFrames = ANIM_TOTAL;
        diceList.setVisible(false);

        char dieLabel[8];
        snprintf(dieLabel, sizeof(dieLabel), pair ? "2d%u" : "d%u", sides);
        topBar.setRight(dieLabel);
        hintLabel.setText("[ENT] Reroll  [SPC] or [`] Back");
        topBar.markDirty();
        hintLabel.markDirty();
    }

    void showDieSelection() {
        animFrames = 0;
        selectingDie = true;
        hasResult = false;
        secondResult = 0;
        diceList.setVisible(true);
        topBar.setRight("");
        hintLabel.setText("[; .] Move [ENT] One [2] Pair [`] Menu");
        topBar.markDirty();
        diceList.markDirty();
        hintLabel.markDirty();
    }

    // Unbiased random number in [1, sides] using rejection sampling
    static uint16_t rollUnbiased(uint16_t sides) {
        uint32_t limit = (UINT32_MAX / sides) * sides;
        uint32_t rnd;
        do {
            rnd = esp_random();
        } while (rnd >= limit);
        return (rnd % sides) + 1;
    }
};

constexpr uint16_t DiceScene::DICE_SIDES[];

#endif // DICE_SCENE_H
