#pragma once

#include <cardgfx.h>
#include <cstdio>
#include "key_session.h"
#include "key_view.h"
#include "usb_export.h"

class RNGScene : public CardGFX::Scene {
public:
    RNGScene() : Scene("rng") {}

    void pollImu() { session.pollImu(); }

    void setup() {
        topBar.setBounds({0, 0, CardGFX::SCREEN_W, 11});
        addWidget(&topBar);
        hint.setBounds({0, 124, CardGFX::SCREEN_W, 11});
        hint.setAlign(CardGFX::Label::Align::Center);
        addWidget(&hint);
    }

    void onEnter() override { start(); }

    void onExit() override {
        cancelUsb();
        session.clear();
        topBar.setLeft("");
        topBar.setRight("");
    }

    void onTick(uint32_t) override {
        if (session.status() == State::Generating) {
            session.tick();
            if (session.status() == State::Ready) {
                const uint8_t* fp = session.digestPrefix();
                char text[9];
                snprintf(text, sizeof(text), "%02X%02X%02X%02X", fp[0], fp[1], fp[2], fp[3]);
                topBar.setLeft(text);
                clean(text);
                showPage();
            } else if (session.status() == State::Unavailable) {
                showUnavailable();
            } else {
                invalidateOverlay();
            }
            return;
        }
        if (session.status() != State::Ready) return;
        if (usb == Usb::Notice) {
            if (uint32_t(millis() - statusStart) >= 2500) showPage();
        } else if (usb == Usb::Sending) {
            sendUsb();
        } else if (usb != Usb::Idle) {
            updateUsbPrompt();
        }
    }

    bool onInput(const CardGFX::InputEvent& event) override {
        using namespace CardGFX;
        if (!event.isDown() && !event.isRepeat()) return false;
        const auto key = event.key;
        if (event.isDown() && key == Key::ESCAPE) {
            scenes().pop(Transition::None);
            return true;
        }
        if (session.status() == State::Generating) return false;
        if (usb == Usb::Sending && event.isDown() && (key == 'n' || key == 'N')) {
            cancelUsb();
            usbNotice(port.blocked() ? "USB stopped. Restart to retry" : "USB stopped");
            return true;
        }
        // Evaluate the full keyboard state in onTick, after handling Back.
        if (usb != Usb::Idle && usb != Usb::Notice) return true;
        if (event.isDown() && key == Key::ENTER) {
            start();
            return true;
        }
        if (session.status() != State::Ready) return false;
        if (event.isDown() && key == Key::SPACE) {
            mode = static_cast<DisplayMode>((static_cast<unsigned>(mode) + 1) % 4);
            page = 0;
        } else if (key == Key::LEFT || key == Key::UP || key == ',' || key == ';') {
            if (page > 0) --page;
        } else if (key == Key::RIGHT || key == Key::DOWN || key == '/' || key == '.') {
            if (page + 1 < view().pages()) ++page;
        } else if (event.isDown() && (key == 'u' || key == 'U')) {
            if (!input().isOnlyKeyPressed(key)) return true;
            if (port.request()) {
                usb = Usb::ReleaseU;
                usbKey = key;
                statusStart = millis();
                hint.setText("Release U for USB prompt");
            } else {
                usbNotice(port.blocked() ? "USB disabled until restart"
                                         : "Open USB monitor, then retry U");
            }
            return true;
        } else {
            return false;
        }
        showPage();
        return true;
    }

    void onDrawOverlay(CardGFX::Canvas& fb, const CardGFX::Theme& theme) override {
        fb.fillRect(0, 11, CardGFX::SCREEN_W, 113, theme.bgPrimary);
        if (session.status() == State::Ready) {
            auto current = view();
            KeyView::Row line;
            for (size_t i = 0; i < KeyView::ROWS; ++i) {
                if (!current.row(page * KeyView::ROWS + i, line)) {
                    if (i == 0) centered(fb, 60, "No accepted decimal values", theme.fgSecondary);
                    break;
                }
                fb.drawText(4, 15 + 8 * i, line,
                            mode == DisplayMode::HEX_VIEW ? theme.fgPrimary : theme.accent, 1);
            }
            clean(line);
        } else if (session.status() == State::Generating) {
            drawProgress(fb, theme);
        } else if (session.status() == State::Unavailable) {
            centered(fb, 52, "ESP32-S3 hardware RNG unavailable", theme.warning);
            centered(fb, 74, "No key generated", theme.fgPrimary);
        }
    }

private:
    using State = KeySession::State;
    KeySession session;
    CardGFX::StatusBar topBar;
    CardGFX::Label hint;
    DisplayMode mode = DisplayMode::OTP;
    size_t page = 0;
    enum class Usb { Idle, ReleaseU, AwaitY, ReleaseY, Sending, Notice };
    UsbExport port;
    Usb usb = Usb::Idle;
    uint8_t usbKey = 0;
    uint32_t statusStart = 0;

    void start() {
        cancelUsb();
        session.start();
        mode = DisplayMode::OTP;
        page = 0;
        topBar.setLeft("");
        topBar.setRight("");
        if (session.status() == State::Unavailable) return showUnavailable();
        topBar.setCenter("GENERATING KEY");
        hint.setText("[`] Cancel");
        invalidate();
    }

    void showUnavailable() {
        topBar.setCenter("RNG UNAVAILABLE");
        hint.setText("[ENT] Retry  [`] Menu");
        invalidate();
    }

    KeyView view() const { return KeyView(session.data(), KeySession::SIZE, mode); }

    void cancelUsb() {
        // End the request even when a disconnect made the port test false.
        port.cancel();
        usb = Usb::Idle;
    }

    void showPage() {
        cancelUsb();
        const auto current = view();
        const auto total = current.pages();
        char pages[16];
        snprintf(pages, sizeof(pages), "%s%u/%u", total > 1 ? "[,/] " : "",
                 unsigned(page + 1), unsigned(total));
        char label[20];
        snprintf(label, sizeof(label), "%s%s", current.name(), session.usedImu() ? " +IMU" : "");
        topBar.setCenter(label);
        topBar.setRight(pages);
        hint.setText("[SPC] View [U] USB [ENT] New [`] Menu");
        invalidate();
    }

    static void centered(CardGFX::Canvas& fb, int y, const char* msg, uint16_t color) {
        fb.drawText((CardGFX::SCREEN_W - fb.textWidth(msg, 1)) / 2, y, msg, color, 1);
    }

    void drawProgress(CardGFX::Canvas& fb, const CardGFX::Theme& theme) const {
        constexpr int blocks = KeySession::SIZE / KeySession::BLOCK_SIZE;
        constexpr int width = 20, gap = 4;
        constexpr int left = (CardGFX::SCREEN_W - blocks * (width + gap) + gap) / 2;
        const int done = session.completedBlocks();

        centered(fb, 34, session.usedImu() ? "ESP32-S3 hardware RNG + IMU"
                                          : "ESP32-S3 hardware RNG", theme.fgSecondary);
        char progress[24];
        snprintf(progress, sizeof(progress), "%u / %u bytes",
                 unsigned(done * KeySession::BLOCK_SIZE), unsigned(KeySession::SIZE));
        fb.drawText((CardGFX::SCREEN_W - fb.textWidth(progress, 2)) / 2, 54,
                    progress, theme.fgPrimary, 2);
        for (int i = 0; i < blocks; ++i) {
            fb.fillRect(left + i * (width + gap), 84, width, 9,
                        i < done ? theme.accent : theme.border);
        }
    }

    void updateUsbPrompt() {
        const auto& keys = CardGFX::input();
        if (!port || uint32_t(millis() - statusStart) >= 10000) {
            showPage();
            return;
        }
        if (usb == Usb::AwaitY) {
            if (keys.allKeysUp()) return;
            if (!keys.isOnlyKeyPressed('y') && !keys.isOnlyKeyPressed('Y')) {
                showPage();
                return;
            }
            usbKey = keys.isKeyDown('y') ? 'y' : 'Y';
            usb = Usb::ReleaseY;
            hint.setText("Release Y to send FULL key  [N]Cancel");
            return;
        }

        // The ADV reports just one queued event per frame. A second key or
        // modifier may appear after Y-down. Require an uninterrupted hold
        // followed by a clean release of the same key.
        if (keys.isOnlyKeyDown(usbKey)) return;
        if (!keys.allKeysUp() || !keys.isKeyReleased(usbKey)) {
            showPage();
        } else if (usb == Usb::ReleaseU) {
            usb = Usb::AwaitY;
            hint.setText("Send FULL key to USB? [Y]Yes [N]No");
        } else if (usb == Usb::ReleaseY) {
            usb = Usb::Sending;
            hint.setText("Sending USB...  [N] Stop  [`] Menu");
            sendUsb();
        }
    }

    void usbNotice(const char* message) {
        hint.setText(message);
        usb = Usb::Notice;
        statusStart = millis();
    }

    void sendUsb() {
        const auto result = port.send(session.data(), KeySession::SIZE);
        if (result == UsbExport::Result::Complete) usbNotice("USB write complete");
        if (result == UsbExport::Result::Failed)
            usbNotice(port.blocked() ? "USB incomplete. Restart to retry"
                                     : "USB export incomplete");
    }
};
