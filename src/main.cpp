#include <cardgfx.h>
#include <M5Cardputer.h>
#include <esp32-hal-bt.h>

#if defined(ARDUINO_ARCH_ESP32) && (!defined(CONFIG_BT_CTRL_SLEEP_MODE_EFF) || CONFIG_BT_CTRL_SLEEP_MODE_EFF != 0)
#error "The ADV hardware RNG requires an awake RF subsystem. Disable Bluetooth modem sleep."
#endif

#include "rng_scene.h"
#include "coin_scene.h"
#include "dice_scene.h"
#include "menu_scene.h"
#include "boot_scene.h"
#include "sources_scene.h"

#if defined(ARDUINO_ARCH_ESP32)
// The linker keeps this symbol so the verifier can identify the build inputs.
extern "C" const char cardputerFirmwareSource[] =
    "cardputer-source-sha256:" CARDPUTER_SOURCE_SHA256;
#endif

namespace {
RNGScene rngScene;
CoinScene coinScene;
DiceScene diceScene;
MenuScene menuScene;
SourcesScene sourcesScene(rngScene);
BootScene bootScene(menuScene);
bool running = false;

void stopWithError(const char* message) {
    running = false;
    rngScene.onExit();
    CardGFX::shutdown();
    if (M5.getDisplayCount()) {
        auto& display = M5Cardputer.Display;
        display.fillScreen(0);
        display.setTextColor(UI::nightTheme().error);
        display.setCursor(4, 52);
        display.println(message);
    }
    // A keyboard fault may interrupt a partial USB row. Keep this
    // diagnostic on the display, off the export stream.
    if (!CardGFX::HAL::keyboardFailed()) Serial.println(message);
}
} // namespace

void setup() {
    if (!CardGFX::init(1, 128)) return stopWithError(CardGFX::initError());
    if (M5.getBoard() != m5::board_t::board_M5CardputerADV)
        return stopWithError("Cardputer ADV required");

    // The S3 hardware RNG uses the active RF subsystem. No Bluetooth
    // scanning, advertising, pairing or connection is needed.
    if (!btStart() || !btStarted()) return stopWithError("RNG radio unavailable");

    CardGFX::setTheme(UI::nightTheme());
    CardGFX::input().setBackKey('`');  // The top-left key, with or without Fn.
    rngScene.setup();
    coinScene.setup();
    diceScene.setup();
    menuScene.setup();
    sourcesScene.setup();
    auto& scenes = CardGFX::scenes();
    if (!scenes.registerScene(&rngScene) || !scenes.registerScene(&coinScene) ||
        !scenes.registerScene(&diceScene) || !scenes.registerScene(&menuScene) ||
        !scenes.registerScene(&sourcesScene) || !scenes.push(&bootScene))
        return stopWithError("Menu init failed");
    running = true;
}

void loop() {
    if (!running) {
        delay(1000);
        return;
    }
    if (!btStarted()) return stopWithError("RNG radio stopped");
    const auto report = rngScene.pollImu();
    if (CardGFX::scenes().active() == &sourcesScene) sourcesScene.observe(report);
    CardGFX::tick();
    if (CardGFX::HAL::keyboardFailed()) stopWithError("Keyboard read failed");
}
