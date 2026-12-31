// Exercise the production ADV reader, input manager and senders together.
#include "main.cpp"
#include <esp_random.h>
#include <cassert>
#include <cstdio>
#include <initializer_list>

namespace {
using namespace CardGFX;
auto& bus = m5::In_I2C;
constexpr int enter = 67, e = 16, back = 1, dot = 58, a = 13;
constexpr int usb = 36, print = 52, yes = 32, n = 44;

void enqueue(std::initializer_list<int> keys) {
    const bool empty = bus.fifo.empty();
    assert(bus.fifo.size() + keys.size() <= 10);
    for (int code : keys) bus.fifo.push_back(code > 0 ? code | 0x80 : -code);
    if (empty) keyboardInterrupt(keyboardContext);
}

void frame() {
    const auto count = bus.fifo.size();
    loop();
    assert(running && bus.fifo.size() == (count ? count - 1 : 0));
}

void frames(unsigned count) {
    while (count--) frame();
}

void tap(int key) {
    assert(bus.fifo.empty());
    enqueue({key, -key});
    frames(2);
}

void menu() {
    assert(scenes().active() == &menuScene && bus.fifo.empty() && input().allKeysUp());
    menuScene.menuList.setSelected(0);
}

void testReturn(int key, int taps, int held, bool delayedRelease) {
    menu();
    const bool dice = key == back;
    if (dice) {
        menuScene.menuList.setSelected(2);
        tap(enter);
        tap(enter);
        frames(DiceScene::ANIM_TOTAL);
        assert(scenes().active() == &diceScene && !diceScene.selectingDie);
    } else {
        tap(e);
        assert(scenes().active() == &sourcesScene);
    }
    const auto fills = fillCount;
    for (int i = 0; i < taps; ++i) enqueue({a, -a});
    enqueue({key});
    if (!delayedRelease) enqueue({-key});
    // Watch each poll so navigation repeats cannot wrap back to the same
    // item unnoticed. Also hold the final switch past the repeat delay.
    for (int i = 0; i < 32; ++i) {
        M5Cardputer.BtnA.pressed = i < held;
        frame();
        if (dice) assert(scenes().active() == &diceScene && diceScene.selectingDie);
        else assert(scenes().active() == &menuScene && menuScene.menuList.selected() == 0);
    }
    if (delayedRelease) {
        enqueue({-key});
        frame();
    }
    assert(input().allKeysUp() && fillCount == fills);
    // The first fresh press of the same switch must still work.
    tap(key);
    if (key == enter) {
        frames(10);
        assert(scenes().active() == &rngScene && fillCount == fills + 8);
        tap(back);
    }
    assert(scenes().active() == &menuScene);
    if (key == dot) assert(menuScene.menuList.selected() == 1);
}

void testCountRetry() {
    menu();
    tap(e);
    const auto fills = fillCount;
    bus.failNextCount = true;
    M5Cardputer.BtnA.pressed = true;
    frame();
    M5Cardputer.BtnA.pressed = false;
    assert(!bus.failNextCount && scenes().active() == &menuScene);
    // Nothing was queued at G0. A transient count error must not swallow
    // the first event on the very next frame.
    tap(enter);
    frames(10);
    assert(scenes().active() == &rngScene && fillCount == fills + 8);
    tap(back);
}

enum class Stop { N, Back, G0, Interrupt, Resume };

void testTransfer(int output, Stop stop, int taps, bool atConfirmation = false) {
    menu();
    tap(enter);
    frames(10);
    assert(scenes().active() == &rngScene);
    auto& sent = output == usb ? Serial.sent : Serial1.sent;
    const auto initial = sent.size();
    enqueue({output, -output, yes, -yes});
    if (atConfirmation) {
        frames(3);  // Y is down. Its release and the stop are still queued.
        assert(sent.size() == initial);
    } else {
        frames(output == usb ? 5 : 19);
        assert(sent.size() > initial);
    }
    const auto before = sent.size();
    for (int i = 0; i < taps; ++i) enqueue({e, -e});
    if (stop == Stop::Interrupt) {
        // The release drains the FIFO. N arrives after status has sampled
        // it as empty but before the keyboard read returns to the sender.
        enqueue({e, -e});
        frame();
        bus.afterStatusRead = [] { enqueue({n, -n}); };
        loop();
        assert(!bus.afterStatusRead && bus.fifo.size() == 2 && sent.size() == before);
    }
    if (stop == Stop::N) enqueue({n, -n});
    if (stop == Stop::Back) enqueue({back, -back});
    M5Cardputer.BtnA.pressed = stop == Stop::G0;
    do {
        frame();
        M5Cardputer.BtnA.pressed = false;
        if (stop != Stop::Resume || !bus.fifo.empty()) assert(sent.size() == before);
    } while (!bus.fifo.empty());
    frames(300);
    assert(!Serial1.active && input().allKeysUp());
    if (stop == Stop::Resume) {
        assert(sent.size() > before);
        const char* marker = output == usb ? "--- KEY (raw hex) ---" : "END ";
        assert(sent.find(marker, before) != std::string::npos);
    } else {
        assert(sent.size() == before);
    }
    if (stop == Stop::N || stop == Stop::Interrupt || stop == Stop::Resume) {
        assert(scenes().active() == &rngScene);
        tap(back);
    }
    assert(scenes().active() == &menuScene);
}
}

int main() {
    setup();
    assert(running && keyboardInterrupt);
    frames(85);
    for (int taps = 0; taps <= 4; ++taps) {
        for (int key : {enter, dot, back})
            for (int held = 1; held <= 4; ++held)
                for (bool delayed : {false, true}) testReturn(key, taps, held, delayed);
    }
    testCountRetry();
    assert(Serial.sent.empty() && Serial1.sent.empty());
    for (int output : {usb, print}) {
        for (int taps = 0; taps <= 4; ++taps)
            for (auto stop : {Stop::N, Stop::Back, Stop::G0}) testTransfer(output, stop, taps);
        testTransfer(output, Stop::N, 0, true);
        testTransfer(output, Stop::Interrupt, 0);
        testTransfer(output, Stop::Resume, 4);
    }
    shutdown();
    std::puts("ADV passed 120 G0 navigation cases, count retry and 36 queued output cases.");
}
