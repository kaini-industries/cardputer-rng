#ifndef DICE_SCENE_H
#define DICE_SCENE_H

#include <cardgfx.h>
#include <esp_random.h>
#include <cstdio>

using namespace CardGFX;

// =====================================================================
// Dice Roller Scene
// =====================================================================

class DiceScene : public Scene {
public:
    StatusBar topBar;
    Label hintLabel;
    List diceList;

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
        topBar.setBounds({0, 0, SCREEN_W, 11});
        topBar.setCenter("DICE ROLLER");
        topBar.setDrawSeparator(true);
        addWidget(&topBar);

        diceList.setBounds({0, 12, SCREEN_W, SCREEN_H - 23});
        diceList.setScale(2);
        diceList.setItemHeight(15);  // Seven rows of 14-pixel text, all visible.
        for (auto sides : DICE_SIDES) {
            char label[8];
            snprintf(label, sizeof(label), "d%u", sides);
            diceList.addItem(label);
        }
        diceList.setOnSelect([this](uint8_t index, const char*) {
            const auto& keys = CardGFX::input();
            if (keys.isKeyDown(Key::SPACE) || keys.isBackActive() || keys.isKeyDown('2')) return;
            roll(index, false);
        });
        addWidget(&diceList, true);

        hintLabel.setBounds({0, SCREEN_H - 11, SCREEN_W, 11});
        hintLabel.setAlign(Label::Align::Center);
        hintLabel.setScale(1);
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
            if (!keys.isBackActive() && !keys.isKeyDown(Key::SPACE) && !keys.isKeyDown(Key::ENTER))
                roll(diceList.selected(), true);
            return true;
        }
        if (!selectingDie && hasResult && event.key == Key::ENTER) {
            roll(selectedDie, secondResult != 0);
            return true;
        }

        return false;
    }

    void onDrawOverlay(Canvas& fb, const Theme& theme) override {
        if (!hasResult || selectingDie) return;

        uint16_t sides = DICE_SIDES[selectedDie];
        bool animating = (animFrames > 0);

        fb.fillRect(0, 12, SCREEN_W, SCREEN_H - 23, theme.bgPrimary);

        // The scramble is cosmetic. Both results are fixed before the first frame.
        uint16_t displayNum = lastResult + secondResult;
        if (animating) {
            displayNum = (esp_random() % sides) + 1;
            if (secondResult) displayNum += (esp_random() % sides) + 1;
        }

        char resultStr[8];
        snprintf(resultStr, sizeof(resultStr), "%u", displayNum);

        uint8_t scale = (animating || displayNum >= 100) ? 3 : 4;

        int16_t tw = fb.textWidth(resultStr, scale);
        int16_t th = 7 * scale; // FONT_CHAR_H * scale
        int16_t tx = (SCREEN_W - tw) / 2;
        int16_t ty = 40;

        fb.drawText(tx, ty, resultStr, theme.accent, scale);

        char dieLabel[16];
        if (secondResult && !animating)
            snprintf(dieLabel, sizeof(dieLabel), "%u + %u", lastResult, secondResult);
        else
            snprintf(dieLabel, sizeof(dieLabel), secondResult ? "2d%u" : "d%u", sides);
        int16_t dlw = fb.textWidth(dieLabel, 2);
        int16_t dlx = (SCREEN_W - dlw) / 2;
        fb.drawText(dlx, ty + th + 10, dieLabel, theme.fgSecondary, 2);

        if (animating) return;
        const char* badge = nullptr;
        if (secondResult == lastResult) badge = "DOUBLES!";
        else if (!secondResult && sides == 20 && lastResult == 20) badge = "NAT 20!";
        if (badge) {
            fb.drawText((SCREEN_W - fb.textWidth(badge, 2)) / 2, 101, badge, theme.warning, 2);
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
