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
    uint8_t animFrames = 0;

    static constexpr uint16_t DICE_SIDES[] = {4, 6, 8, 10, 12, 20, 100};
    static constexpr uint8_t NUM_DICE = 7;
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
        diceList.addItem("d4");
        diceList.addItem("d6");
        diceList.addItem("d8");
        diceList.addItem("d10");
        diceList.addItem("d12");
        diceList.addItem("d20");
        diceList.addItem("d100");
        diceList.setOnSelect([this](uint8_t index, const char* text) {
            const auto& keys = CardGFX::input();
            if (keys.isKeyDown(Key::SPACE) || keys.isBackActive()) return;
            selectedDie = index;
            rollCurrentDie();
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

        if (!selectingDie && hasResult && event.key == Key::ENTER) {
            rollCurrentDie();
            return true;
        }

        return false;
    }

    void onDrawOverlay(Canvas& fb, const Theme& theme) override {
        if (!hasResult || selectingDie) return;

        uint16_t sides = DICE_SIDES[selectedDie];
        bool animating = (animFrames > 0);

        fb.fillRect(0, 12, SCREEN_W, SCREEN_H - 23, theme.bgPrimary);

        // Pick display number: random scramble during animation, real result after
        uint16_t displayNum;
        if (animating) {
            displayNum = (esp_random() % sides) + 1;
        } else {
            displayNum = lastResult;
        }

        char resultStr[8];
        snprintf(resultStr, sizeof(resultStr), "%u", displayNum);

        uint8_t scale = (animating || lastResult >= 100) ? 3 : 4;

        int16_t tw = fb.textWidth(resultStr, scale);
        int16_t th = 7 * scale; // FONT_CHAR_H * scale
        int16_t tx = (SCREEN_W - tw) / 2;
        int16_t ty = 40;

        fb.drawText(tx, ty, resultStr, theme.accent, scale);

        // Die type label below the number
        char dieLabel[8];
        snprintf(dieLabel, sizeof(dieLabel), "d%u", sides);
        int16_t dlw = fb.textWidth(dieLabel, 2);
        int16_t dlx = (SCREEN_W - dlw) / 2;
        fb.drawText(dlx, ty + th + 10, dieLabel, theme.fgSecondary, 2);
    }

private:
    void rollCurrentDie() {
        uint16_t sides = DICE_SIDES[selectedDie];
        lastResult = rollUnbiased(sides);
        hasResult = true;
        selectingDie = false;
        animFrames = ANIM_TOTAL;
        diceList.setVisible(false);

        char dieLabel[8];
        snprintf(dieLabel, sizeof(dieLabel), "d%u", sides);
        topBar.setRight(dieLabel);
        hintLabel.setText("[ENT] Reroll  [SPC] or [`] Back");
        topBar.markDirty();
        hintLabel.markDirty();
    }

    void showDieSelection() {
        animFrames = 0;
        selectingDie = true;
        hasResult = false;
        diceList.setVisible(true);
        topBar.setRight("");
        hintLabel.setText("[;] Up  [.] Down  [ENT] Roll  [`] Menu");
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
