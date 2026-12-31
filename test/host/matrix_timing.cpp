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
Switch pulseKey;
uint32_t start, duration;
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
    if (millis() == start) {
        bytesAtTap = Serial.sent.size() + Serial1.sent.size();
        press(pulseKey);
    }
    if (millis() == start + duration) release(pulseKey);
}

void result() {
    assert(scenes().active() == &menuScene);
    const auto before = fillCount;
    tap(keyEnter);
    for (int i = 0; i < 7; ++i) loop();
    assert(scenes().active() == &rngScene && fillCount == before + 8);
}

void cancelAt(bool serial, bool back, unsigned latency, unsigned offset, unsigned hold) {
    result();
    tap(serial ? usb : print);
    tap(yes);
    for (int i = 0; i < (serial ? 1 : 15); ++i) loop();
    auto& stream = serial ? Serial.sent : Serial1.sent;
    assert(!stream.empty());
    pulseKey = back ? keyBack : keyStop;
    start = millis() + offset;
    duration = hold;
    bytesAtTap = 0;
    TimerFixture::setPins = pulse;
    scenes().active()->invalidate();
    HAL::displayDelay = latency;
    loop();
    assert(!HAL::displayDelay && bytesAtTap);
    for (int i = 0; i < 12; ++i) loop();
    TimerFixture::setPins = nullptr;
    assert(!Serial1 && stream.size() == bytesAtTap);
    assert(stream.find(serial ? "--- KEY (raw hex) ---" : "END ") == std::string::npos);
    assert(scenes().active() == (back ? static_cast<Scene*>(&menuScene) : &rngScene));
    stream.clear();
    if (!back) tap(keyBack);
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
    std::printf("Matrix passed %u short cancel timings, held stops, hidden chords and timer shutdown.\n", count);
}
