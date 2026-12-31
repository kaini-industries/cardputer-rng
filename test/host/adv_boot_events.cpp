// Run each startup race in a fresh process with the real ADV boot path.
#include "main.cpp"
#include <esp_random.h>
#include <cassert>
#include <string_view>

namespace {
constexpr uint8_t up = 67, down = 0x80 | up; // Enter
auto& bus = m5::In_I2C;
std::string_view scenario;
unsigned reads = 0, arrivals = 0;

void fillQueue() {
    for (int i = 0; i < 5; ++i) {
        bus.fifo.push_back(down);
        bus.fifo.push_back(up);
    }
}

void afterRead(uint8_t event) {
    ++reads;
    assert(reads <= 22); // Catch an unbounded retry loop even on a stuck FIFO.
    if (scenario == "busy") {
        // Every dequeued event is immediately replaced.
        bus.fifo.push_back(event == down ? up : down);
    } else if (scenario == "stuck") {
        // Empty reads alternate with a count that never reaches zero.
        if (event) return;
        bus.fifo.push_back(arrivals % 2 ? up : down);
    } else if (scenario == "full") {
        // Arrival during a full drain, without overflowing the ten slots.
        if (reads != 1) return;
        assert(event == down && bus.fifo.size() == 9);
        bus.fifo.push_back(down);
    } else {
        // The event register just returned zero but count hasn't been read.
        if (event || arrivals) return;
        if (scenario == "burst") fillQueue();
        else {
            assert(scenario == "press" || scenario == "release");
            bus.fifo.push_back(scenario == "press" ? down : up);
        }
    }
    ++arrivals;
    assert(bus.fifo.size() <= 10);
}
}

int main(int argc, char** argv) {
    using namespace CardGFX;
    assert(argc == 3);
    const std::string_view boot = argv[1];
    scenario = argv[2];
    if (boot == "warm") {
        bus.registers[TCA8418_REG_CFG] = TCA8418_REG_CFG_GPI_IEN | TCA8418_REG_CFG_KE_IEN;
        bus.registers[TCA8418_REG_KP_GPIO_1] = 0x7f;
        bus.registers[TCA8418_REG_KP_GPIO_2] = 0xff;
    } else assert(boot == "cold");
    if (scenario == "release" || scenario == "busy") bus.fifo.push_back(down);
    if (scenario == "full" || scenario == "burst") fillQueue();
    bus.afterEventRead = afterRead;
    setup();
    bus.afterEventRead = nullptr;
    assert(arrivals && !bus.readFailures && !bus.writeFailures);
    if (scenario == "busy" || scenario == "stuck") {
        assert(!running && !keyboardInterrupt && arrivals > 1);
        assert(M5Cardputer.Display.message == "Keyboard init failed");
        assert(!fillCount && Serial.sent.empty() && Serial1.sent.empty());
        return 0;
    }
    assert(running && keyboardInterrupt && bus.fifo.empty());
    for (int i = 0; i < 85; ++i) loop();
    assert(scenes().active() == &menuScene && !fillCount && input().allKeysUp());
    // A clean selection after the drain must work on the first press.
    bus.fifo = {down, up};
    keyboardInterrupt(keyboardContext);
    for (int i = 0; i < 12; ++i) loop();
    assert(scenes().active() == &rngScene && fillCount == 8 && input().allKeysUp());
    assert(Serial.sent.empty() && Serial1.sent.empty());
    shutdown();
}
