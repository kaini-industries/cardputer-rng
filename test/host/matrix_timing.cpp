// The physical matrix changes during the frame, including while the LCD
// transfer holds the UI thread. Use the pinned reader with a simulated timer.
#include "main.cpp"
#include <esp_timer.h>
#include <algorithm>
#include <cassert>

namespace CardGFX::HAL {
unsigned displayDelay = 0;
bool init(uint8_t, uint8_t) {
    M5Cardputer.begin(false);
    return true;
}
void clear(uint16_t) {}
void pushRegion(int16_t, int16_t, uint16_t, uint16_t, const uint16_t*) {
    delay(displayDelay);
    displayDelay = 0;
}
}

namespace {
using namespace CardGFX;
struct Switch { unsigned line, pin; };
constexpr Switch keyEnter{1, 7}, keyBack{7, 13}, keyStop{4, 5};
constexpr Switch usb{2, 4}, print{6, 6}, yes{6, 4};
constexpr Switch space{0, 7}, shift{1, 13}, ctrl{4, 13}, fn{5, 13};
struct Pulse { Switch key; unsigned offset, duration; };
Pulse first, second;
uint32_t start;
size_t bytesAtTap;

void press(Switch key) { matrixKeys[key.line] |= 1u << key.pin; }
void release(Switch key) { matrixKeys[key.line] &= ~(1u << key.pin); }
void tap(Switch key) {
    press(key);
    loop();
    release(key);
    loop();
}

void pulse() {
    const auto elapsed = millis() - start;
    if (elapsed == first.offset) bytesAtTap = Serial.sent.size() + Serial1.sent.size();
    for (auto p : {first, second}) {
        if (!p.duration) continue;
        if (elapsed == p.offset) press(p.key);
        if (elapsed == p.offset + p.duration) release(p.key);
    }
}

void replay(Pulse a, Pulse b, unsigned latency = 0) {
    first = a;
    second = b;
    start = millis();
    bytesAtTap = 0;
    TimerFixture::setPins = pulse;
    scenes().active()->invalidate();
    HAL::displayDelay = latency;
    loop();
    assert(!HAL::displayDelay);
    for (int i = 0; i < 12; ++i) loop();
    TimerFixture::setPins = nullptr;
    assert(millis() - start >= std::max(a.offset + a.duration, b.offset + b.duration));
}

void result() {
    assert(scenes().active() == &menuScene);
    const auto before = fillCount;
    tap(keyEnter);
    for (int i = 0; i < 7; ++i) loop();
    assert(scenes().active() == &rngScene && fillCount == before + 8);
}

void cancelAt(bool serial, bool back, unsigned latency, unsigned offset, unsigned hold,
              Pulse modifier = {}) {
    result();
    tap(serial ? usb : print);
    tap(yes);
    for (int i = 0; i < (serial ? 1 : 15); ++i) loop();
    auto& stream = serial ? Serial.sent : Serial1.sent;
    assert(!stream.empty());
    replay({back ? keyBack : keyStop, offset, hold}, modifier, latency);
    assert(bytesAtTap && !Serial1 && stream.size() == bytesAtTap);
    assert(stream.find(serial ? "--- KEY (raw hex) ---" : "END ") == std::string::npos);
    assert(scenes().active() == (back ? static_cast<Scene*>(&menuScene) : &rngScene));
    stream.clear();
    if (!back) tap(keyBack);
}

void replaceAfterSpace(unsigned enterAt, bool replace) {
    result();
    const auto before = fillCount;
    // The UI sees Space at +33 ms. For Enter arriving by +66 ms only
    // the timer can distinguish a clean release from an overlapping press.
    replay({space, 5, 35}, {keyEnter, enterAt, 60});
    assert(scenes().active() == &rngScene && fillCount == before + (replace ? 8 : 0));
    assert(Serial.sent.empty() && Serial1.sent.empty());
    tap(keyBack);
}

void backFromDice(Pulse firstBack, Pulse secondBack, bool deliberate) {
    assert(scenes().active() == &menuScene);
    menuScene.menuList.setSelected(2);
    tap(keyEnter);
    tap(keyEnter);
    for (int i = 0; i < DiceScene::ANIM_TOTAL; ++i) loop();
    assert(scenes().active() == &diceScene && !diceScene.selectingDie);
    replay(firstBack, secondBack);
    if (!deliberate) {
        assert(scenes().active() == &diceScene && diceScene.selectingDie);
        tap(keyBack);
    }
    assert(scenes().active() == &menuScene);
    menuScene.menuList.setSelected(0);
}

void hiddenOverlap(Switch first, Switch other, bool output) {
    result();
    if (output) tap(usb);
    const auto before = fillCount;
    press(first);
    loop();
    // Press the second switch and release both between two UI polls.
    press(other);
    delay(10);
    release(first);
    delay(10);
    release(other);
    delay(10);
    for (int i = 0; i < 12; ++i) loop();
    assert(fillCount == before && Serial.sent.empty() && Serial1.sent.empty());
    assert(scenes().active() == &rngScene);
    tap(keyBack);
}
}

int main() {
    M5.type = m5::board_t::board_M5Cardputer;
    M5.Imu.enabled = false;
    M5Cardputer.In_I2C.respond = false;
    TimerFixture::failCreate = true;
    setup();
    assert(!running && !clockTick && !TimerFixture::handle.callback);
    TimerFixture::failCreate = false;
    TimerFixture::failStart = true;
    setup();
    assert(!running && !clockTick && !TimerFixture::handle.callback);
    TimerFixture::failStart = false;
    setup();
    assert(running && clockTick && !keyboardInterrupt);
    tap(keyEnter);

    unsigned count = 0;
    for (bool serial : {false, true}) for (bool back : {false, true}) {
        for (unsigned latency : {0U, 66U}) {
            for (unsigned offset = 1; offset <= (latency ? latency : FRAME_TIME_MS); ++offset) {
                cancelAt(serial, back, latency, offset, 20);
                ++count;
            }
        }
        cancelAt(serial, back, 0, 5, 42);
        cancelAt(serial, back, 66, 5, 180);
    }
    for (bool serial : {false, true}) for (auto modifier : {shift, ctrl, fn}) {
        // A modifier at the next UI poll must not reinterpret a captured Back.
        cancelAt(serial, true, 0, 5, 20, {modifier, 28, 45});
        cancelAt(serial, true, 66, 5, 20, {modifier, 55, 50});
        cancelAt(serial, true, 66, 5, 35, {modifier, 55, 50});
        cancelAt(serial, true, 66, 5, 180, {modifier, 55, 50});
    }
    for (unsigned gap : {8U, 12U, 16U, 20U, 24U, 28U, 32U, 40U})
        replaceAfterSpace(40 + gap, true);
    replaceAfterSpace(34, false);
    backFromDice({keyBack, 5, 60}, {keyBack, 68, 4}, false);
    backFromDice({keyBack, 5, 60}, {keyBack, 68, 6}, false);
    backFromDice({keyBack, 5, 60}, {keyBack, 87, 35}, true);
    // Both taps are captured in adjacent frames with no all-up UI poll.
    backFromDice({keyBack, 3, 20}, {keyBack, 55, 20}, true);
    hiddenOverlap(keyEnter, print, false);
    hiddenOverlap(keyEnter, keyStop, false);
    hiddenOverlap(yes, print, true);
    hiddenOverlap(yes, keyStop, true);

    const auto late = TimerFixture::handle;
    radioRunning = false;
    loop();
    assert(!running && !clockTick && !TimerFixture::handle.callback);
    const auto previous = scanLine;
    late.callback(late.arg);
    assert(scanLine == previous);
    assert(!M5Cardputer.In_I2C.accesses && !M5Cardputer.Ex_I2C.accesses);
    std::printf("Matrix passed %u short cancel timings, held stops, modifiers, release bounce, "
                "rapid Enter, hidden chords and timer shutdown.\n", count);
}
