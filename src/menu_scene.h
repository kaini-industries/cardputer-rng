#pragma once

#include "ui.h"

using namespace CardGFX;

class MenuScene : public Scene {
    class MenuList : public List {
        static void drawBanner(Canvas& fb, const Theme& t) {
            // A striped setting sun behind the roofline.
            fb.fillCircle(177, 19, 16, t.success);
            for (int y = 13; y < 35; y += 4)
                fb.fillRect(155, y, 45, y < 23 ? 1 : 2, t.bgPrimary);
            UI::skyline(fb, 90, 36, 150, t);
            fb.drawHLine(0, 36, SCREEN_W, t.divider);
            fb.drawText(10, 4, "CARDPUTER", t.fgPrimary);
            UI::logo(fb, 9, 16, 2, t.success);
            UI::logo(fb, 8, 15, 2, t.accent);
            UI::slashes(fb, 70, 22, t.success);
        }

        static void icon(Canvas& fb, int y, int item, uint16_t color, uint16_t bg) {
            if (item == 0) {
                fb.fillCircle(22, y - 1, 6, color);
                fb.fillCircle(22, y - 1, 3, bg);
                fb.fillRect(27, y - 2, 10, 3, color);
                fb.fillRect(30, y, 2, 3, color);
                fb.fillRect(34, y, 3, 5, color);
            } else if (item == 1) {
                fb.drawCircle(26, y, 9, color);
                fb.drawCircle(26, y, 7, color);
                fb.drawText(24, y - 3, "$", color);
            } else {
                fb.drawRect(18, y - 8, 17, 17, color);
                for (int i : {-5, 5}) for (int j : {-5, 5})
                    fb.fillRect(25 + i, y + j - 1, 3, 3, color);
                fb.fillRect(25, y - 1, 3, 3, color);
            }
        }

        void onDraw(Canvas& fb, const Theme& t) override {
            fb.fill(t.bgPrimary);
            drawBanner(fb, t);
            for (int i = 0; i < itemCount(); ++i) {
                const int y = 40 + 27 * i;
                const bool active = i == selected();
                const auto color = active ? t.bgPrimary : t.fgPrimary;
                if (active) {
                    UI::band(fb, 4, y, 224, 25, 9, t.accent);
                    UI::band(fb, 221, y, 14, 25, 9, t.success);
                    UI::slashes(fb, 198, y + 9, t.bgPrimary);
                }
                icon(fb, y + 12, i, active ? color : t.accent, active ? t.accent : t.bgPrimary);
                fb.drawText(49, y + 6, getItem(i), color, 2);
            }
        }
    };

public:
    MenuList menuList;
    UI::Hint hintLabel;

    MenuScene() : Scene("menu") {}

    void setup() {
        menuList.setBounds({0, 0, SCREEN_W, UI::FOOT});
        menuList.addItem("GENERATE KEY");
        menuList.addItem("FLIP A COIN");
        menuList.addItem("ROLL DICE");
        menuList.setOnSelect([](uint8_t index, const char*) {
            // The focused list receives Enter before the scene sees E.
            const auto& keys = CardGFX::input();
            if (keys.isBackActive() || keys.isKeyDown('e') || keys.isKeyDown('E') ||
                UI::movingSelection(keys)) return;
            switch (index) {
                case 0: CardGFX::scenes().pushByName("rng"); break;
                case 1: CardGFX::scenes().pushByName("coin", Transition::SlideLeft); break;
                case 2: CardGFX::scenes().pushByName("dice", Transition::SlideLeft); break;
            }
        });
        addWidget(&menuList, true);

        hintLabel.setText("[; .] Move  [ENT] Select  [E] Sources");
        addWidget(&hintLabel);
    }

    bool onInput(const InputEvent& event) override {
        if (!event.isDown() || (event.key != 'e' && event.key != 'E')) return false;
        const auto& keys = CardGFX::input();
        if (!keys.isBackActive() && !keys.isKeyDown(Key::ENTER))
            CardGFX::scenes().pushByName("sources");
        return true;
    }
};
