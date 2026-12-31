// Link the shipping HAL and keyboard reader. Only the TCA8418 bus, interrupt
// edge, panel and output devices are simulated. Each case gets a fresh boot.
#include "main.cpp"
#include <esp_random.h>
#include <cassert>
#include <initializer_list>
#include <string_view>

namespace {
using namespace CardGFX;
using std::string_view;
auto& bus = m5::In_I2C;
constexpr int enter = 67, e = 16, back = 1, n = 44, usb = 36, print = 52, yes = 32;

void frames(unsigned count) {
    while (count--) loop();
}

void enqueue(std::initializer_list<int> keys) {
    // With INT_CFG clear, the line remains asserted until all key events
    // drain. Do not give a stalled reader a second, artificial wakeup.
    const bool empty = bus.fifo.empty();
    assert(keyboardInterrupt && bus.fifo.size() + keys.size() <= 10);
    for (int code : keys) bus.fifo.push_back(code > 0 ? code | 0x80 : -code);
    if (empty) keyboardInterrupt(keyboardContext);
}

void fault(int reg, string_view mode) {
    assert(mode == "clean" || mode == "retry" || mode == "stuck");
    if (mode == "clean") return;
    bus.failedRead = reg;
    bus.persistentReadFailure = mode == "stuck";
}

void halted(string_view error) {
    assert(!running && scenes().empty() && M5Cardputer.Display.message == error);
    const auto accesses = bus.accesses;
    frames(10);
    assert(!running && bus.accesses == accesses);
}

void testKeys() {
    // Physical TCA8418 event IDs in the Cardputer keyboard's row order.
    constexpr int ids[4][14] = {
        {1, 5, 11, 15, 21, 25, 31, 35, 41, 45, 51, 55, 61, 65},
        {2, 6, 12, 16, 22, 26, 32, 36, 42, 46, 52, 56, 62, 66},
        {3, 7, 13, 17, 23, 27, 33, 37, 43, 47, 53, 57, 63, 67},
        {4, 8, 14, 18, 24, 28, 34, 38, 44, 48, 54, 58, 64, 68},
    };
    auto& keyboard = M5Cardputer.Keyboard;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 14; ++x) {
            const auto key = ids[y][x];
            enqueue({key, -key});
            keyboard.updateKeyList();
            const auto& held = keyboard.keyList();
            assert(held.size() == 1 && held.front().x == x && held.front().y == y);
            keyboard.updateKeyList();
            assert(keyboard.keyList().empty() && bus.fifo.empty());
        }
    }

    // The release arrives after status has sampled an empty FIFO but
    // before that read returns. The new edge must survive the old status.
    bus.afterStatusRead = [] { enqueue({-e}); };
    enqueue({e});
    loop();
    assert(!bus.afterStatusRead && bus.fifo.size() == 1 && keyboard.isKeyPressed('e'));
    loop();
    assert(scenes().active() == &sourcesScene && bus.fifo.empty() && input().allKeysUp());
    const auto accesses = bus.accesses;
    frames(65);
    assert(bus.accesses == accesses);
}

void testStatus(string_view mode) {
    fault(TCA8418_REG_INT_STAT, mode);
    enqueue({e, -e});
    loop();
    if (mode == "stuck") return halted("Keyboard read failed");
    assert(running && scenes().active() == &sourcesScene && bus.fifo.size() == 1);
    loop();
    assert(bus.fifo.empty() && input().allKeysUp());
    enqueue({back, -back});
    frames(2);
    assert(scenes().active() == &menuScene && bus.fifo.empty());
}

void testG0(string_view mode) {
    enqueue({e});
    loop();
    assert(scenes().active() == &sourcesScene);
    enqueue({-e, enter});
    M5Cardputer.BtnA.pressed = true;
    loop();
    assert(scenes().active() == &menuScene && bus.fifo.size() == 1);
    M5Cardputer.BtnA.pressed = false;
    if (mode == "empty") {
        // One empty poll with status still asserted must not consume the
        // guard for the actual Enter on the following frame.
        bus.emptyNextEvent = true;
        loop();
        assert(!bus.emptyNextEvent && bus.fifo.size() == 1 && input().allKeysUp());
    } else {
        fault(TCA8418_REG_KEY_EVENT_A, mode);
    }
    loop();
    if (mode == "stuck") return halted("Keyboard read failed");
    assert(bus.fifo.empty() && input().isKeyDown(Key::ENTER));
    enqueue({-enter});
    frames(10);
    assert(scenes().active() == &menuScene && input().allKeysUp() && !fillCount);
    // The guard must release for the first genuine post-drain selection.
    enqueue({e, -e});
    frames(2);
    assert(scenes().active() == &sourcesScene && bus.fifo.empty());
}

void testOutput(bool serial, string_view mode, string_view stop) {
    enqueue({enter, -enter});
    frames(10);
    assert(fillCount == 8 && scenes().active() == &rngScene);
    const int request = serial ? usb : print;
    enqueue({request, -request, yes, -yes});
    frames(serial ? 5 : 19);
    auto& stream = serial ? Serial.sent : Serial1.sent;
    assert(!stream.empty() && bus.fifo.empty());

    const auto before = stream.size();
    if (stop == "write") bus.failedWrite = TCA8418_REG_INT_STAT;
    else if (stop == "overflow") bus.overflow = true;
    else fault(stop == "event" ? TCA8418_REG_KEY_EVENT_A : TCA8418_REG_INT_STAT, mode);
    enqueue({e, -e});
    loop();
    if (mode == "stuck") {
        // Even the poll that discovered the failure must not advance output.
        halted("Keyboard read failed");
        assert(stream.size() == before && !Serial1.active);
        return;
    }
    loop();
    assert(bus.fifo.empty() && input().allKeysUp());
    const auto atStop = stream.size();
    // The printer may be waiting between lines during these two frames.
    assert(serial ? atStop > before : Serial1.active);
    if (stop == "g0") M5Cardputer.BtnA.pressed = true;
    else {
        const int key = stop == "n" ? n : back;
        enqueue({key, -key});
    }
    loop();
    M5Cardputer.BtnA.pressed = false;
    assert(stream.size() == atStop && !Serial1.active);
    assert(stop == "n" ? scenes().active() == &rngScene : scenes().active() == &menuScene);
    frames(300);
    assert(running && stream.size() == atStop && bus.fifo.empty() && input().allKeysUp());
}
}

int main(int argc, char** argv) {
    assert(argc == 4 || argc == 5);
    const string_view boot = argv[1], check = argv[2], mode = argv[3];
    const bool warm = boot == "warm";
    assert(warm || boot == "cold");
    if (warm) {
        bus.registers[TCA8418_REG_KP_GPIO_1] = 0x7f;
        bus.registers[TCA8418_REG_KP_GPIO_2] = 0xff;
        bus.registers[TCA8418_REG_CFG] = TCA8418_REG_CFG_GPI_IEN | TCA8418_REG_CFG_KE_IEN;
        // If these survive the flush, the old taps can skip the intro
        // and begin generation without any fresh physical input.
        bus.fifo = {enter | 0x80, enter, enter | 0x80, enter};
        if (check == "keys") {
            for (int i = 0; i < 3; ++i) {
                bus.fifo.push_back(enter | 0x80);
                bus.fifo.push_back(enter);
            }
            assert(bus.fifo.size() == 10);
        }
    }
    const bool startup = check == "flush" || check == "count";
    if (startup) fault(check == "flush" ? TCA8418_REG_KEY_EVENT_A : TCA8418_REG_KEY_LCK_EC, mode);
    setup();
    if (startup && mode == "stuck") {
        halted("Keyboard init failed");
    } else {
        assert(running && keyboardInterrupt && bus.fifo.empty());
        assert(!(bus.registers[TCA8418_REG_CFG] & TCA8418_REG_CFG_INT_CFG));
        frames(85);
        assert(scenes().active() == &menuScene && !fillCount);
        const auto accesses = bus.accesses;
        frames(65);
        assert(bus.accesses == accesses);
        if (startup || check == "status") testStatus(startup ? "clean" : mode);
        else if (check == "g0") testG0(mode);
        else if (check == "keys") testKeys();
        else {
            assert(argc == 5 && (check == "usb" || check == "printer"));
            testOutput(check == "usb", mode, argv[4]);
        }
    }
    if (bus.failedWrite >= 0) assert(bus.writeFailures == 2);
    else if (mode == "stuck" && !bus.overflow) assert(bus.readFailures == 2);
    else assert(bus.readFailures == (mode == "retry" ? 1u : 0u));
    if (check != "usb") assert(Serial.sent.empty());
    if (check != "printer") assert(Serial1.sent.empty());
    if (argc == 4) assert(!fillCount);
    if (running) shutdown();
}
