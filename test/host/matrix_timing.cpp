// The physical matrix changes during the frame, including while the LCD
// transfer holds the UI thread. Use the pinned reader with a simulated timer.
#include "main.cpp"
#include <esp_timer.h>
#include <algorithm>
#include <array>
#include <cassert>

namespace CardGFX::HAL {
unsigned displayDelay = 0;
std::array<uint16_t, SCREEN_W * SCREEN_H> panel;
bool init(uint8_t, uint8_t) {
    M5Cardputer.begin(false);
    return true;
}
void clear(uint16_t color) { panel.fill(color); }
void pushRegion(int16_t x, int16_t y, uint16_t w, uint16_t h, const uint16_t* data) {
    assert(x >= 0 && x + w <= SCREEN_W && y >= 0 && y + h <= SCREEN_H);
    for (unsigned row = 0; row < h; ++row)
        std::copy_n(data + row * w, w, panel.data() + (y + row) * SCREEN_W + x);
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
constexpr Switch sources{2, 15}, g0{8, 0}; // G0 is sampled separately from the matrix.
struct Pulse { Switch key; unsigned offset, duration; };
Pulse first, second, third;
uint32_t start;
size_t bytesAtTap;

void press(Switch key) {
    if (key.line == g0.line) M5Cardputer.BtnA.pressed = true;
    else matrixKeys[key.line] |= 1u << key.pin;
}
void release(Switch key) {
    if (key.line == g0.line) M5Cardputer.BtnA.pressed = false;
    else matrixKeys[key.line] &= ~(1u << key.pin);
}
void phase(unsigned offset) { delay((4 + offset - TimerFixture::ticks) % 4); }
void tap(Switch key) {
    press(key);
    loop();
    release(key);
    loop();
}

void pulse() {
    const auto elapsed = millis() - start;
    if (elapsed == first.offset) bytesAtTap = Serial.sent.size() + Serial1.sent.size();
    for (auto p : {first, second, third}) {
        if (!p.duration) continue;
        if (elapsed == p.offset) press(p.key);
        if (elapsed == p.offset + p.duration) release(p.key);
    }
}

void replay(Pulse a, Pulse b, unsigned latency = 0, Pulse c = {}) {
    first = a;
    second = b;
    third = c;
    start = millis();
    bytesAtTap = 0;
    TimerFixture::setPins = pulse;
    scenes().active()->invalidate();
    HAL::displayDelay = latency;
    loop();
    assert(!HAL::displayDelay);
    for (int i = 0; i < 12; ++i) loop();
    TimerFixture::setPins = nullptr;
    assert(millis() - start >= std::max({a.offset + a.duration, b.offset + b.duration,
                                         c.offset + c.duration}));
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

void replaceAfterSpace(unsigned enterAt, bool replace, bool busy = false) {
    result();
    const auto before = fillCount;
    // The UI sees Space at +33 ms. For Enter arriving by +66 ms only
    // the timer can distinguish a clean release from an overlapping press.
    // With a slow display the entire Space tap can also fall between polls.
    if (busy) replay({space, 1, 50}, {keyEnter, enterAt, 60}, 66);
    else replay({space, 5, 35}, {keyEnter, enterAt, 60});
    assert(scenes().active() == &rngScene && fillCount == before + (replace ? 8 : 0));
    assert(Serial.sent.empty() && Serial1.sent.empty());
    tap(keyBack);
}

void sourceControls() {
    const auto fills = fillCount;
    const auto reads = hardwareReads;
    auto settle = [] {
        for (int i = 0; i < 32; ++i) loop();
        assert(scenes().active() == &sourcesScene);
    };
    tap(sources);
    const auto entering = HAL::panel;
    settle();
    const auto skyline = HAL::panel;
    assert(entering != skyline);
    tap(keyBack);
    press(shift);
    press(sources);
    loop();
    release(sources);
    release(shift);
    loop();
    assert(HAL::panel == skyline);  // Shift+E skips the sunrise.
    tap(space);
    settle();
    const auto details = HAL::panel;
    assert(skyline != details);
    tap(space);
    settle();
    assert(HAL::panel == skyline);
    for (unsigned latency : {0U, 66U}) {
        for (unsigned offset = 1; offset <= (latency ? latency : FRAME_TIME_MS); ++offset) {
            replay({space, offset, 20}, {}, latency);
            assert(HAL::panel == details);
            replay({space, offset, 20}, {}, latency);
            settle();
            assert(HAL::panel == skyline);
        }
    }
    // An overlapping modifier must not turn into a delayed toggle.
    replay({space, 5, 20}, {ctrl, 8, 13});
    assert(HAL::panel == skyline);
    for (unsigned offset = 0; offset < 4; ++offset) {
        for (unsigned gap : {1U, 3U, 8U, 12U, 16U, 20U, 30U}) {
            phase(offset);
            replay({space, 5, 60}, {space, 65 + gap, 6});
            assert(HAL::panel == details);
            tap(space);
            assert(HAL::panel == skyline);
        }
        for (unsigned latency : {0U, 66U}) {
            phase(offset);
            replay({space, 5, 20}, {space, latency ? 98U : 37U, 60}, latency);
            assert(HAL::panel == skyline);
        }
    }
    tap(keyBack);
    for (unsigned gap : {8U, 12U, 16U, 20U, 24U, 28U, 32U, 40U}) {
        replay({sources, 5, 35}, {space, 40 + gap, 60});
        settle();
        assert(HAL::panel == details);
        tap(keyBack);
    }
    // Here the entire Space tap fits between the E frame and the next
    // poll. Only the clean gap before Space can authorize the toggle.
    for (unsigned gap : {0U, 8U}) {
        replay({sources, 5, 29}, {space, 34 + gap, 20});
        settle();
        assert(HAL::panel == (gap ? details : skyline));
        tap(keyBack);
    }
    replay({sources, 5, 35}, {space, 30, 50});
    settle();
    assert(HAL::panel == skyline);
    tap(keyBack);
    for (unsigned offset = 0; offset < 4; ++offset) {
        for (unsigned end : {40U, 73U}) {
            phase(offset);
            replay({shift, 1, end - 1}, {sources, 5, end - 5}, 0, {space, end + 8, 60});
            assert(HAL::panel == details);
            tap(keyBack);
        }
        phase(offset);
        replay({shift, 1, 39}, {sources, 5, 35}, 0, {space, 36, 60});
        settle();
        assert(HAL::panel == skyline);
        tap(keyBack);
    }
    assert(fillCount == fills && hardwareReads == reads && Serial.sent.empty() && Serial1.sent.empty());

    for (unsigned offset = 0; offset < 4; ++offset) {
        for (unsigned latency : {0U, 66U}) {
            tap(sources);
            settle();
            const auto before = fillCount;
            phase(offset);
            replay({space, 5, 20}, {keyEnter, latency ? 70U : 37U, 60}, latency);
            assert(scenes().active() == &rngScene && fillCount == before + 8);
            tap(keyBack);
        }
        const auto before = fillCount;
        phase(offset);
        replay({shift, 1, 39}, {sources, 5, 35}, 0, {keyEnter, 48, 60});
        assert(scenes().active() == &rngScene && fillCount == before + 8);
        tap(keyBack);
    }

    // Capture must end with the scene. The same short tap on a result
    // cannot change the displayed key format.
    result();
    const auto keyView = HAL::panel;
    replay({space, 5, 20}, {});
    assert(HAL::panel == keyView);
    tap(keyBack);
}

void backThenSelection(unsigned offset, Switch key, unsigned hold, Pulse extra = {}) {
    result();
    const auto before = fillCount;
    phase(offset);
    // Back ends at +57. The key pressed at +65 is present at the +66
    // poll but only two or three Back release samples have arrived.
    replay({keyBack, 5, 52}, {key, 65, hold}, 0, extra);
    if (extra.duration || hold < 33) {
        assert(scenes().active() == &menuScene && fillCount == before);
    } else {
        if (key.line == keyEnter.line)
            assert(scenes().active() == &rngScene && fillCount == before + 8);
        else assert(scenes().active() == &sourcesScene && fillCount == before);
        tap(keyBack);
    }
    assert(Serial.sent.empty() && Serial1.sent.empty());
}

void backDropout(unsigned phase, unsigned gap) {
    // A momentary open contact during one held Back must neither rearm
    // Back nor allow Enter through to the newly exposed menu or picker.
    auto pressBack = [phase, gap] {
        delay((4 + phase - TimerFixture::ticks) % 4);
        replay({keyBack, 5, 11}, {keyBack, 16 + gap, 124 - gap}, 0, {keyEnter, 55, 55});
    };
    result();
    const auto fills = fillCount;
    pressBack();
    assert(scenes().active() == &menuScene && fillCount == fills);
    assert(Serial.sent.empty() && Serial1.sent.empty());
    menuScene.menuList.setSelected(2);
    tap(keyEnter);
    tap(keyEnter);
    for (int i = 0; i < DiceScene::ANIM_TOTAL; ++i) loop();
    assert(scenes().active() == &diceScene && !diceScene.selectingDie);
    const auto reads = hardwareReads;
    pressBack();
    assert(scenes().active() == &diceScene && diceScene.selectingDie && hardwareReads == reads);
    tap(keyBack);
    assert(scenes().active() == &menuScene);
    menuScene.menuList.setSelected(0);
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

void hiddenSpaceBeforeYes(Switch output) {
    result();
    tap(output);
    // The exception for a clean Enter after a hidden Space must not make
    // Y a valid confirmation in that same slow frame.
    replay({space, 1, 50}, {yes, 59, 60}, 66);
    assert(Serial.sent.empty() && Serial1.sent.empty() && !Serial1);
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
    for (unsigned gap : {8U, 12U, 20U}) replaceAfterSpace(51 + gap, true, true);
    replaceAfterSpace(45, false, true);
    sourceControls();
    for (unsigned offset = 0; offset < 4; ++offset) {
        for (unsigned gap = 0; gap <= 12; ++gap) backDropout(offset, gap);
        for (auto key : {keyEnter, sources}) {
            backThenSelection(offset, key, 65);
            backThenSelection(offset, key, 6);
            backThenSelection(offset, key, 65, {keyBack, 68, 6});
            backThenSelection(offset, key, 65, {ctrl, 70, 12});
        }
        backFromDice({g0, 5 + offset, 90}, {keyBack, 68 + offset, 75}, false);
        backFromDice({keyBack, 5 + offset, 90}, {g0, 68 + offset, 75}, false);
    }
    backFromDice({keyBack, 5, 60}, {keyBack, 68, 4}, false);
    for (unsigned gap : {3U, 8U, 12U, 16U, 20U, 30U})
        for (unsigned phase = 0; phase < 4; ++phase)
            backFromDice({keyBack, 5 + phase, 60}, {keyBack, 65 + phase + gap, 6}, false);
    backFromDice({keyBack, 5, 60}, {keyBack, 87, 35}, true);
    // Both taps are captured in adjacent frames with no all-up UI poll.
    backFromDice({keyBack, 3, 20}, {keyBack, 55, 20}, true);
    hiddenOverlap(keyEnter, print, false);
    hiddenOverlap(keyEnter, keyStop, false);
    hiddenOverlap(yes, print, true);
    hiddenOverlap(yes, keyStop, true);
    hiddenSpaceBeforeYes(usb);
    hiddenSpaceBeforeYes(print);

    const auto late = TimerFixture::handle;
    radioRunning = false;
    loop();
    assert(!running && !clockTick && !TimerFixture::handle.callback);
    const auto previous = scanLine;
    late.callback(late.arg);
    assert(scanLine == previous);
    assert(!M5Cardputer.In_I2C.accesses && !M5Cardputer.Ex_I2C.accesses);
    std::printf("Matrix passed %u short cancel timings, held stops, modifiers, press and release "
                "bounce, Sources toggles, rapid Enter, hidden chords and timer shutdown.\n", count);
}
