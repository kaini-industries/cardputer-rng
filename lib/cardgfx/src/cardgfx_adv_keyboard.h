#pragma once

#include "cardgfx_hal.h"
#include <M5Cardputer.h>
#include <utility/Adafruit_TCA8418/Adafruit_TCA8418.h>
#include <utility/Keyboard/KeyboardReader/KeyboardReader.h>
#include <algorithm>
#include <atomic>
#include <memory>

namespace CardGFX::HAL {

// The pinned byte-only helpers return zero on bus failure. Keep the vendor's
// controller setup but check transport success before accepting an empty queue.
class AdvKeyboardReader final : public KeyboardReader {
    static constexpr uint8_t IRQ = 11;
    static constexpr int FIFO_DEPTH = 10;
    // Static storage keeps the ISR independent of reader replacement.
    static inline std::atomic<uint32_t> pending{0};

    static void IRAM_ATTR wake(void* context) {
        // Pass the DRAM flag through the ISR argument, avoiding a flash literal.
        static_cast<std::atomic<uint32_t>*>(context)->store(1, std::memory_order_relaxed);
    }

    static bool read(uint8_t reg, uint8_t& value) {
        auto& bus = M5Cardputer.In_I2C;
        return bus.readRegister(0x34, reg, &value, 1, 400000) ||
               bus.readRegister(0x34, reg, &value, 1, 400000);
    }

    static bool write(uint8_t reg, uint8_t value) {
        auto& bus = M5Cardputer.In_I2C;
        return bus.writeRegister8(0x34, reg, value, 400000) ||
               bus.writeRegister8(0x34, reg, value, 400000);
    }

    static bool drain() {
        // Bound startup and verify the count independently of the data read.
        uint8_t event, count;
        for (int i = 0; i <= FIFO_DEPTH; ++i) {
            if (!read(TCA8418_REG_KEY_EVENT_A, event)) return false;
            if (!event) break;
        }
        if (event || !read(TCA8418_REG_KEY_LCK_EC, count) || (count & 0x0f)) return false;
        uint8_t ignored;
        return read(TCA8418_REG_GPIO_INT_STAT_1, ignored) &&
               read(TCA8418_REG_GPIO_INT_STAT_2, ignored) &&
               read(TCA8418_REG_GPIO_INT_STAT_3, ignored) &&
               write(TCA8418_REG_INT_STAT, TCA8418_REG_STAT_K_INT | TCA8418_REG_STAT_GPI_INT |
                                           TCA8418_REG_STAT_OVR_FLOW_INT);
    }

public:
    static bool install() {
        detail::adv = {};
        M5Cardputer.Keyboard.begin(std::make_unique<AdvKeyboardReader>());
        return detail::adv.installed;
    }

    void begin() override {
        Adafruit_TCA8418 controller;
        if (!controller.begin() || !controller.matrix(7, 8) || !drain()) return;
        pinMode(IRQ, INPUT);
        attachInterruptArg(digitalPinToInterrupt(IRQ), wake, &pending, CHANGE);
        controller.enableInterrupts();
        // Check for a key that arrived between the drain and IRQ enable.
        pending.store(1, std::memory_order_relaxed);
        detail::adv.installed = true;
    }

    void update() override {
        auto& state = detail::adv;
        state.consumed = false;
        if (state.failed || !pending.load(std::memory_order_relaxed)) return;

        // One event per frame. Clear the wake flag before sampling status.
        // A new edge during that read must remain pending for the next poll.
        uint8_t event, status;
        if (!read(TCA8418_REG_KEY_EVENT_A, event) ||
            !write(TCA8418_REG_INT_STAT, TCA8418_REG_STAT_K_INT)) {
            state.failed = true;
            return;
        }
        pending.store(0, std::memory_order_relaxed);
        if (!read(TCA8418_REG_INT_STAT, status) || (status & TCA8418_REG_STAT_OVR_FLOW_INT)) {
            state.failed = true;
            return;
        }
        if (status & TCA8418_REG_STAT_K_INT) pending.store(1, std::memory_order_relaxed);
        if (!event) return;
        state.consumed = true;

        // Codes have a ten-column stride. Each physical row covers two
        // adjacent columns of the Cardputer's 14 x 4 keyboard.
        const int index = (event & 0x7f) - 1;
        if (index < 0 || index >= 70 || index % 10 >= 8) return;
        const Point2D_t point{2 * (index / 10) + (index % 10) / 4, (index % 10) % 4};
        const auto it = std::find(_key_list.begin(), _key_list.end(), point);
        if (event & 0x80) {
            if (it == _key_list.end()) _key_list.push_back(point);
        } else if (it != _key_list.end()) _key_list.erase(it);
    }
};

} // namespace CardGFX::HAL
