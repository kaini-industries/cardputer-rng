// Compile the shipping HAL, input manager and ADV reader together.
#include "cardgfx.h"
#include "cardgfx_hal.h"
#include <M5Cardputer.h>
#include <string_view>

namespace {
using namespace CardGFX;
using BoardType = m5::board_t;

void rejected(std::string_view error) {
    const unsigned starts = M5.starts;
    assert(!HAL::init());
    // M5.begin ran, but M5Cardputer.begin must not have run.
    assert(HAL::initError() == error && M5.starts == starts + 1);
    assert(!keyboardInterrupt && !irqDisables);
}
}

int main(int argc, char** argv) {
    const std::string_view model = argc > 1 ? argv[1] : "cold";
    const bool warm = model == "warm";
    assert(warm || model == "cold");
    const bool fail = argc == 3 && std::string_view(argv[2]) == "fail";
    auto& bus = M5Cardputer.In_I2C;
    M5.type = BoardType::board_unknown;
    M5.display = false;
    rejected("Display init failed");
    M5.display = true;
    rejected("Cardputer ADV required");
    M5.type = BoardType::board_M5Cardputer;
    rejected("Cardputer ADV required");
    assert(!bus.accesses);
    M5.type = BoardType::board_M5CardputerADV;
    bus.respond = false;
    rejected("ADV keyboard unavailable");
    assert(bus.accesses == 1 && bus.cfgReads == 1);
    bus.respond = true;
    constexpr uint8_t enabled = TCA8418_REG_CFG_GPI_IEN | TCA8418_REG_CFG_KE_IEN;
    if (warm) {
        // A previous successful boot has already configured the entire keypad.
        bus.registers[TCA8418_REG_KP_GPIO_1] = 0x7f;
        bus.registers[TCA8418_REG_KP_GPIO_2] = 0xff;
        bus.registers[TCA8418_REG_CFG] = enabled;
        bus.fifo.push_back(0x80 | 67);
        bus.failedWrite = TCA8418_REG_CFG;
        rejected("ADV keyboard unavailable");
        bus.failedWrite = -1;
        bus.ignoreConfigWrite = true;
        rejected("ADV keyboard unavailable");
        bus.ignoreConfigWrite = false;
        assert(bus.fifo.size() == 1 && bus.registers[TCA8418_REG_CFG] == enabled);
    }
    if (fail) {
        // This write failure makes the pinned reader return before attaching
        // the interrupt. Old row/column/interrupt bits must never mask it.
        bus.failedWrite = TCA8418_REG_GPIO_INT_EN_3;
        assert(!CardGFX::init() && CardGFX::initError() == std::string_view("Keyboard init failed"));
        assert(!keyboardInterrupt && bus.registers[TCA8418_REG_CFG] == (warm ? TCA8418_REG_CFG_GPI_IEN : 0));
        bus.failedWrite = -1;
        // Both paths return silently from Arduino's attachInterruptArg.
        // The pinned reader still enables the chip's key-event interrupt.
        auto& irq = GPIO.pin[GPIO_NUM_11];
        for (auto failure : {InterruptFailure::Service, InterruptFailure::Handler}) {
            irqFailure = failure;
            bus.registers[TCA8418_REG_CFG] = warm ? enabled : 0;
            irq.int_type = warm ? GPIO_INTR_ANYEDGE : GPIO_INTR_DISABLE;
            irq.int_ena = warm ? GPIO_LL_INTR_ENA : 0;
            assert(!CardGFX::init() && CardGFX::initError() == std::string_view("Keyboard init failed"));
            assert(!keyboardInterrupt && bus.registers[TCA8418_REG_CFG] == enabled);
            assert(!irq.int_ena && irq.int_type == (failure == InterruptFailure::Service
                                                   ? GPIO_INTR_DISABLE : GPIO_INTR_ANYEDGE));
        }
        std::puts(warm ? "ADV warm reader and interrupt failures caught"
                       : "ADV cold reader and interrupt failures caught");
        return 0;
    }
    const auto starts = M5.starts, reads = bus.cfgReads, writes = bus.cfgWrites;
    assert(HAL::init() && !HAL::initError());
    const auto accesses = bus.accesses;
    assert(HAL::init()); // Idempotent. No second keyboard or re-probing.
    assert(M5.starts == starts + 2 && bus.accesses == accesses);
    assert(irqDisables == 1);
    assert(CardGFX::init());
    assert(keyboardInterrupt && bus.fifo.empty());
    assert(bus.registers[TCA8418_REG_CFG] == enabled);
    // Cold boots still need just the probe, driver enable and readback.
    assert(bus.cfgReads - reads == (warm ? 4 : 3));
    assert(bus.cfgWrites - writes == (warm ? 2 : 1));
    bus.fifo = {0x80 | 67, 67}; // First Enter down and up after boot.
    keyboardInterrupt(keyboardContext);
    input().poll();
    assert(input().isKeyPressed(Key::ENTER));
    input().poll();
    assert(input().isKeyReleased(Key::ENTER) && bus.fifo.empty());
    std::puts(warm ? "ADV warm startup guard passed" : "ADV cold startup guard passed");
    CardGFX::shutdown();
}
