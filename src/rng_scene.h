#pragma once

#include "ui.h"
#include <cstdio>
#include "key_session.h"
#include "key_view.h"
#include "pad_printer.h"
#include "usb_export.h"

class RNGScene : public CardGFX::Scene {
public:
    RNGScene() : Scene("rng") {}

    ImuReport pollImu() { return session.pollImu(); }

    void setup() {
        addWidget(&topBar);
        addWidget(&hint);
    }

    void onEnter() override { start(); }

    void onExit() override {
        cancelOutput();
        session.clear();
        topBar.setLeft("");
        topBar.setRight("");
    }

    void onTick(uint32_t) override {
        // The ADV delivers one switch event per frame. A second key may still
        // be queued when Enter first arrives. Keep the current key and its
        // print allowance intact until an isolated press ends cleanly.
        if (replacement != Replacement::None) {
            const auto& keys = CardGFX::input();
            if (!keys.allKeysUp()) {
                if (!keys.isOnlyKeyDown(CardGFX::Key::ENTER)) replacement = Replacement::Cancelled;
                return;
            }
            const bool replace = replacement == Replacement::Held && keys.isKeyReleased(CardGFX::Key::ENTER);
            replacement = Replacement::None;
            if (replace) start();
        }
        if (session.status() == State::Generating) {
            session.tick();
            if (session.status() == State::Ready) {
                KeySession::Id text;
                session.formatId(text);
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
        switch (flow) {
            case Flow::Idle: break;
            case Flow::Notice:
                if (uint32_t(millis() - statusStart) >= 2500) showPage();
                break;
            case Flow::UsbSending: sendUsb(); break;
            case Flow::Printing:
            case Flow::Testing: sendPrint(); break;
            case Flow::UsbPrompt:
            case Flow::ReleaseP:
            case Flow::PrintPrompt: updatePrompt(); break;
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
        if (replacement != Replacement::None) return true;
        if (flow != Flow::Idle && flow != Flow::Notice) {
            if (event.isDown() && (key == 'n' || key == 'N')) {
                if (flow == Flow::UsbSending) {
                    cancelOutput();
                    notice(port.blocked() ? "USB stopped. Restart to retry" : "USB stopped");
                } else if (flow == Flow::Printing || flow == Flow::Testing) {
                    notice("Stopped. Discard incomplete slips");
                } else {
                    showPage();
                }
            } else if ((flow == Flow::PrintPrompt ||
                        (flow == Flow::UsbPrompt && (key == 'y' || key == 'Y'))) &&
                       !promptKey && input().isOnlyKeyPressed(key)) {
                promptKey = key;
            }
            return true;
        }
        if (event.isDown() && key == Key::ENTER) {
            replacement = input().isOnlyKeyPressed(key) && !input().isBackActive()
                        ? Replacement::Held : Replacement::Cancelled;
            return true;
        }
        if (session.status() != State::Ready) return false;
        if (event.isDown() && key == Key::SPACE) {
            mode = mode == DisplayMode::ALPHANUM ? DisplayMode::OTP
                  : static_cast<DisplayMode>(static_cast<unsigned>(mode) + 1);
            page = 0;
        } else if (key == Key::LEFT || key == Key::UP || key == ',' || key == ';') {
            if (page > 0) --page;
        } else if (key == Key::RIGHT || key == Key::DOWN || key == '/' || key == '.') {
            if (page + 1 < view().pages()) ++page;
        } else if (event.isDown() && (key == 'p' || key == 'P')) {
            if (!input().isOnlyKeyPressed(key)) return true;
            if (!printer.remaining()) {
                notice("Two-copy limit reached. [ENT] New key");
                return true;
            }
            flow = Flow::ReleaseP;
            promptKey = key;
            statusStart = millis();
            hint.setText("Release P for print setup");
            return true;
        } else if (event.isDown() && (key == 'u' || key == 'U')) {
            if (!input().isOnlyKeyPressed(key)) return true;
            if (port.request()) {
                flow = Flow::UsbPrompt;
                promptKey = key;
                statusStart = millis();
                topBar.setCenter("USB EXPORT");
                topBar.setRight("256 B");
                hint.setText("Release U for USB prompt");
            } else {
                notice(port.blocked() ? "USB disabled until restart"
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
        fb.fillRect(0, UI::BAR, CardGFX::SCREEN_W, UI::BODY, theme.bgPrimary);
        if (session.status() == State::Ready) {
            if (flow == Flow::PrintPrompt || flow == Flow::Printing || flow == Flow::Testing)
                return drawPrint(fb, theme);
            if (flow == Flow::UsbPrompt || flow == Flow::UsbSending)
                return drawUsb(fb, theme);
            auto current = view();
            KeyView::Row line;
            for (size_t i = 0; i < KeyView::ROWS; ++i) {
                if (!current.row(page * KeyView::ROWS + i, line)) {
                    if (i == 0) UI::center(fb, 60, "No accepted values", theme.fgSecondary);
                    break;
                }
                // Alternating ink helps the eye follow a full 38-character row.
                fb.drawText(6, UI::BAR + 3 + 8 * i, line, i % 2 ? theme.fgPrimary : theme.accent);
            }
            clean(line);
        } else if (session.status() == State::Generating) {
            drawProgress(fb, theme);
        } else if (session.status() == State::Unavailable) {
            UI::center(fb, 45, "NO KEY GENERATED", theme.error, 2);
            UI::center(fb, 77, "ESP32-S3 hardware RNG unavailable", theme.fgPrimary);
        }
    }

private:
    using State = KeySession::State;
    KeySession session;
    UI::Header topBar;
    UI::Hint hint;
    DisplayMode mode = DisplayMode::OTP;
    size_t page = 0;
    enum class Flow { Idle, UsbPrompt, ReleaseP, PrintPrompt, UsbSending, Printing, Testing, Notice };
    enum class Replacement { None, Held, Cancelled };
    Replacement replacement = Replacement::None;
    UsbExport port;
    PadPrinter printer;
    DisplayMode padMode = DisplayMode::OTP;
    static constexpr unsigned BAUD[] = {9600, 19200, 38400, 57600, 115200};
    unsigned baudIndex = 0;
    unsigned copies = 1;
    Flow flow = Flow::Idle;
    uint8_t promptKey = 0;
    uint32_t statusStart = 0;

    void start() {
        cancelOutput();
        printer.reset();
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

    void cancelOutput() {
        // End the request even when a disconnect made the port test false.
        port.cancel();
        printer.cancel();
        flow = Flow::Idle;
        replacement = Replacement::None;
        promptKey = 0;
    }

    void showPage() {
        cancelOutput();
        const auto current = view();
        const auto total = current.pages();
        char pages[16];
        snprintf(pages, sizeof(pages), "%s%u/%u", total > 1 ? "[,/] " : "",
                 unsigned(page + 1), unsigned(total));
        char label[20];
        snprintf(label, sizeof(label), "%s%s", current.name(), session.usedImu() ? " +IMU" : "");
        topBar.setCenter(label);
        topBar.setRight(pages);
        hint.setText("[SPC]View [P]Print [U]USB [ENT]New [`]Up");
        invalidate();
    }

    void drawProgress(CardGFX::Canvas& fb, const CardGFX::Theme& theme) const {
        constexpr int blocks = KeySession::SIZE / KeySession::BLOCK_SIZE;
        constexpr int width = 20, gap = 4;
        constexpr int left = (CardGFX::SCREEN_W - blocks * (width + gap) + gap) / 2;
        const int done = session.completedBlocks();

        UI::center(fb, 32, session.usedImu() ? "ESP32-S3 hardware RNG + IMU"
                                            : "ESP32-S3 hardware RNG", theme.fgSecondary);
        char progress[24];
        snprintf(progress, sizeof(progress), "%u / %u bytes",
                 unsigned(done * KeySession::BLOCK_SIZE), unsigned(KeySession::SIZE));
        UI::center(fb, 53, progress, theme.fgPrimary, 2);
        for (int i = 0; i < blocks; ++i) {
            UI::band(fb, left + i * (width + gap) - 3, 83, width + 6, 13, 6,
                     i < done ? theme.accent : theme.divider);
        }
    }

    void drawUsb(CardGFX::Canvas& fb, const CardGFX::Theme& theme) const {
        const bool sending = flow == Flow::UsbSending;
        const auto color = sending ? theme.accent : theme.warning;
        for (int i = 0; i < 2; ++i) {
            const int y = i ? 104 : 26;
            for (int x = 17; x < 220; x += 9)
                UI::band(fb, x, y, 8, 5, 3, color);
        }
        UI::center(fb, 44, sending ? "SENDING FULL KEY" : "SEND FULL KEY?", color, 2);
        UI::center(fb, 72, "OTP / Digits / Binary / Hex", theme.fgPrimary);
        UI::center(fb, 86, "Copies may remain on the computer", theme.fgSecondary);
    }

    void drawPrint(CardGFX::Canvas& fb, const CardGFX::Theme& theme) const {
        const bool numeric = padMode == DisplayMode::OTP;
        const KeyView pad(session.data(), KeySession::SIZE, padMode);
        char label[40];
        snprintf(label, sizeof(label), "%s  x %u", numeric ? "00-49" : "1-9 0 A-Z", copies);
        UI::center(fb, 20, label, theme.warning, 2);
        snprintf(label, sizeof(label), "%u %s  /  %u baud", unsigned(pad.tokenCount()),
                 numeric ? "pairs" : "symbols", BAUD[baudIndex]);
        UI::center(fb, 41, label, theme.fgSecondary);
        if (flow != Flow::PrintPrompt) {
            UI::center(fb, 67, flow == Flow::Testing ? "SENDING TEST SLIP" : "SENDING PAD",
                       theme.accent, 2);
            UI::center(fb, 97, "Check paper for matching END line", theme.fgSecondary);
            return;
        }
        // A perforated slip shows the actual first two lines, including indices.
        fb.fillRect(20, 54, 200, 28, theme.bgSecondary);
        for (int x = 20; x < 220; x += 5) {
            fb.drawHLine(x, 54, 3, theme.border);
            fb.drawHLine(x, 81, 3, theme.border);
        }
        KeyView::Row line;
        for (size_t i = 0; i < 2 && pad.row(i, line, true); ++i)
            UI::center(fb, 59 + 11 * i, line, theme.accent);
        clean(line);
        if (printer.remaining() == 1)
            UI::center(fb, 91, "Last copy / format locked", theme.warning);
        else
            UI::shortcuts(fb, 91, "[SPC] Format   [1/2] Copies", theme);
        UI::shortcuts(fb, 106, "[B] Baud       [T] Test slip", theme);
    }

    void printPrompt(const char* message) {
        flow = Flow::PrintPrompt;
        statusStart = millis();
        topBar.setCenter("GROVE PRINT");
        topBar.setRight("TTL 8N1");
        hint.setText(message);
        invalidate();
    }

    // Act only after an uninterrupted press and release of a single key.
    // The ADV reports one queued switch event per frame. A modifier or
    // second key can arrive in a later frame, even after Y went down.
    void updatePrompt() {
        const auto& keys = CardGFX::input();
        const bool usb = flow == Flow::UsbPrompt;
        if ((usb && !port) || uint32_t(millis() - statusStart) >= (usb ? 10000u : 30000u))
            return showPage();
        if (!promptKey) {
            if (!keys.allKeysUp()) showPage();
            return;
        }
        const auto key = promptKey >= 'A' && promptKey <= 'Z' ? promptKey + 'a' - 'A' : promptKey;
        if (keys.isOnlyKeyDown(promptKey)) {
            if (key == 'y' && keys.isKeyPressed(promptKey))
                hint.setText(usb ? "Release Y to send FULL key  [N]Cancel"
                                 : "Release Y to print pad  [N]Cancel");
            return;
        }
        if (!keys.allKeysUp() || !keys.isKeyReleased(promptKey)) return showPage();
        promptKey = 0;

        if (usb) {
            if (key == 'u') {
                hint.setText("[Y] Send to USB   [N] Cancel");
            } else if (key == 'y') {
                flow = Flow::UsbSending;
                hint.setText("Sending USB...  [N] Stop  [`] Menu");
                sendUsb();
            } else {
                showPage();
            }
            return;
        }
        if (flow == Flow::ReleaseP) {
            copies = 1;
            padMode = mode == DisplayMode::ALPHANUM ? mode : DisplayMode::OTP;
            if (printer.remaining() == 1) padMode = printer.format();
        } else if (key == 'b') {
            baudIndex = (baudIndex + 1) % (sizeof(BAUD) / sizeof(BAUD[0]));
        } else if (key == '1' || key == '2') {
            if (unsigned(key - '0') <= printer.remaining()) copies = key - '0';
        } else if (key == ' ') {
            if (printer.remaining() == PadPrinter::MAX_COPIES)
                padMode = padMode == DisplayMode::OTP ? DisplayMode::ALPHANUM : DisplayMode::OTP;
        } else if (key == 'y' || key == 't') {
            const bool test = key == 't';
            if (!test && !KeyView(session.data(), KeySession::SIZE, padMode).tokenCount())
                return notice("Empty pad. [ENT] New key");
            const bool started = test ? printer.startTest(BAUD[baudIndex])
                                      : printer.start(session, padMode, copies, BAUD[baudIndex]);
            if (!started) return notice("Cannot start Grove print");
            // Return to the matching display for comparison with the paper.
            if (!test && mode != padMode) {
                mode = padMode;
                page = 0;
            }
            flow = test ? Flow::Testing : Flow::Printing;
            hint.setText("[N] Stop  [`] Menu");
            sendPrint();
            return;
        } else {
            return showPage();
        }
        printPrompt("[Y] Print  [N] Cancel  [`] Menu");
    }

    void sendPrint() {
        const auto result = printer.tick(session);
        if (result == PadPrinter::Result::Sending) return;
        if (result == PadPrinter::Result::Failed)
            return notice("UART error. Discard incomplete slips");
        if (flow == Flow::Testing) return printPrompt("Check test slip  [Y] Print  [N] Cancel");
        notice("Pad sent. Check paper for END + ID");
    }

    void notice(const char* message) {
        showPage();
        hint.setText(message);
        flow = Flow::Notice;
        statusStart = millis();
    }

    void sendUsb() {
        const auto result = port.send(session.data(), KeySession::SIZE);
        if (result == UsbExport::Result::Complete) notice("USB write complete");
        if (result == UsbExport::Result::Failed)
            notice(port.blocked() ? "USB incomplete. Restart to retry"
                                  : "USB export incomplete");
    }
};
