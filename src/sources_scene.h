#pragma once

#include <Arduino.h>
#include <M5Cardputer.h>
#include "imu_report.h"
#include "relay_art.h"

// Six completed 200 ms intervals, newest first. A mark spends three intervals
// crossing the sky and three on the sun. No report values or counts are kept.
struct RelayHistory {
    static constexpr uint32_t INTERVAL = 200;
    uint32_t start = 0;
    uint8_t slots[6]{};
    uint8_t pending = 0;
    uint8_t stripe = 0;
    uint8_t phase = 0;
    bool enabled = false;

    uint8_t active() const {
        uint8_t mask = 0;
        for (auto slot : slots) mask |= slot;
        return mask;
    }

    // Return true only if a visible state changed. Advance before recording
    // this poll so a late frame cannot light intervals that were skipped.
    bool observe(uint32_t now, ImuReport report, bool still) {
        if (enabled != report.enabled) {
            *this = {};
            start = now;
            enabled = report.enabled;
            if (enabled) pending = bits(report);
            return true;
        }
        if (!enabled) return false;

        const uint32_t elapsed = now - start;
        const uint32_t steps = elapsed / INTERVAL;
        const auto before = active();
        if (steps) {
            for (unsigned i = 6; i > 0; --i) {
                if (i > steps) slots[i - 1] = slots[i - 1 - steps];
                else slots[i - 1] = i == steps ? pending : 0;
            }
            pending = 0;
            start += steps * INTERVAL;
            stripe = (stripe + steps) % 11;
        }
        pending |= bits(report);
        // Three animation frames per interval, independent of the polling rate.
        const unsigned previous = phase * 3 / INTERVAL;
        phase = elapsed % INTERVAL;
        const auto after = active();
        if (before != after) return true;
        if (still || !after) return false;
        // Only the flying marks (including the last tail) move between steps.
        const bool flying = slots[0] || slots[1] || slots[2] || slots[3];
        return steps || (flying && phase * 3 / INTERVAL != previous);
    }

private:
    static uint8_t bits(ImuReport report) {
        return (report.accel ? 1 : 0) | (report.gyro ? 2 : 0);
    }
};

class SourcesScene : public CardGFX::Scene {
    struct Sky : CardGFX::Widget {
        RelayHistory history;
        bool still = false;

        void onDraw(CardGFX::Canvas& fb, const CardGFX::Theme& t) override {
            RelayArt::drawSky(fb, t, history.slots, history.stripe, history.phase, history.enabled, still);
        }
    } sky;

    struct Base : CardGFX::Widget {
        bool original = false;
        bool details = false;

        void onDraw(CardGFX::Canvas& fb, const CardGFX::Theme& t) override {
            if (original) RelayArt::drawOriginal(fb, t, details);
            else RelayArt::drawBase(fb, t);
        }
    } base;

    // Paint the strip of stars above the labels once with the fixed header.
    struct Header : UI::Header {
        void onDraw(CardGFX::Canvas& fb, const CardGFX::Theme& t) override {
            UI::Header::onDraw(fb, t);
            fb.fillRect(0, UI::BAR, fb.width(), fb.height() - UI::BAR, t.bgPrimary);
            RelayArt::stars(fb, t, 0);
        }
    } header;
    UI::Hint hint;
    Scene& generation;

    void setStill(bool still) {
        sky.still = still;
        sky.markDirty();
        hint.setText(still ? "[ENT] Generate [SPC] Animate [`] Menu"
                           : "[ENT] Generate  [SPC] Still  [`] Menu");
    }

    void setDetails(bool details) {
        base.details = details;
        base.markDirty();
        hint.setText(details ? "[ENT] Generate [SPC] Skyline [`] Menu"
                             : "[ENT] Generate [SPC] Details [`] Menu");
    }

public:
    explicit SourcesScene(Scene& rng) : Scene("sources"), generation(rng) {}

    void setup() {
        header.setBounds({0, 0, CardGFX::SCREEN_W, 20});
        header.setCenter("ENTROPY SOURCES");
        addWidget(&header);
        // The ADV keeps Night Relay, even without reports. A disabled IMU
        // shows OFF. An enabled one with no recent reports shows IDLE.
        base.original = M5.getBoard() == m5::board_t::board_M5Cardputer;
        if (base.original) {
            base.setBounds({0, 20, CardGFX::SCREEN_W, UI::FOOT - 20});
        } else {
            sky.setBounds({0, 20, CardGFX::SCREEN_W, 56});
            base.setBounds({0, 76, CardGFX::SCREEN_W, UI::FOOT - 76});
            addWidget(&sky);
        }
        addWidget(&base);
        addWidget(&hint);
    }

    void onEnter() override {
        if (base.original) return setDetails(false);
        sky.history.start = millis();
        sky.history.enabled = M5.Imu.isEnabled();
        setStill(false);
    }

    void onExit() override { sky.history = {}; }

    void observe(ImuReport report) {
        if (!base.original && sky.history.observe(millis(), report, sky.still)) sky.markDirty();
    }

    bool onInput(const CardGFX::InputEvent& event) override {
        using namespace CardGFX;
        if (!event.isDown()) return false;
        if (event.key == Key::ESCAPE) {
            scenes().pop(Transition::None);
            return true;
        }
        if (input().isBackActive() || !input().isOnlyKeyPressed(event.key)) return false;
        if (event.key == Key::SPACE) {
            if (base.original) setDetails(!base.details);
            else setStill(!sky.still);
        } else if (event.key == Key::ENTER) scenes().replace(&generation, Transition::None);
        else return false;
        return true;
    }
};
