#ifndef MENU_SCENE_H
#define MENU_SCENE_H

#include <cardgfx.h>

using namespace CardGFX;

// =====================================================================
// Main Menu Scene
// =====================================================================

class MenuScene : public Scene {
public:
    StatusBar topBar;
    List menuList;
    Label hintLabel;

    MenuScene() : Scene("menu") {}

    void setup() {
        topBar.setBounds({0, 0, SCREEN_W, 11});
        topBar.setCenter("CARDPUTER RNG");
        topBar.setDrawSeparator(true);
        addWidget(&topBar);

        menuList.setBounds({0, 12, SCREEN_W, SCREEN_H - 23});
        menuList.setScale(2);
        menuList.setItemHeight(36);
        menuList.addItem("Generate Key");
        menuList.addItem("Flip a Coin");
        menuList.addItem("Roll Dice");
        menuList.setOnSelect([](uint8_t index, const char* text) {
            if (CardGFX::input().isBackActive()) return;
            switch (index) {
                case 0:
                    CardGFX::scenes().pushByName("rng", Transition::None);
                    break;
                case 1:
                    CardGFX::scenes().pushByName("coin", Transition::SlideLeft);
                    break;
                case 2:
                    CardGFX::scenes().pushByName("dice", Transition::SlideLeft);
                    break;
            }
        });
        addWidget(&menuList, true);  // focusable

        hintLabel.setBounds({0, SCREEN_H - 11, SCREEN_W, 11});
        hintLabel.setText("[;] Up  [.] Down  [ENT] Select");
        hintLabel.setAlign(Label::Align::Center);
        hintLabel.setScale(1);
        addWidget(&hintLabel);
    }

    void onEnter() override {
        topBar.markDirty();
        menuList.markDirty();
        hintLabel.markDirty();
    }
};

#endif // MENU_SCENE_H
