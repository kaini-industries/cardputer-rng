#include "cardgfx_hal.h"
#include "cardgfx_adv_keyboard.h"
#include <M5Cardputer.h>
#include <driver/gpio.h>
#include <hal/gpio_ll.h>
#include <utility/Adafruit_TCA8418/Adafruit_TCA8418_registers.h>

namespace CardGFX {
namespace HAL {

static bool s_initialized = false;

// M5GFX can report the matrix model if either ADV I2C line was low during
// detection. On both matrix revisions G8/G9 feed high-impedance 74HC138
// address inputs. Check that each follows its own weak pulls before letting
// the reader drive any pins. A stuck line or an external pull-up fails closed.
static bool matrixPinsFloat() {
    m5gfx::gpio::pin_backup_t g8(GPIO_NUM_8), g9(GPIO_NUM_9);
    const auto follows = [](bool a, bool b) {
        using Mode = m5gfx::pin_mode_t;
        m5gfx::pinMode(GPIO_NUM_8, a ? Mode::input_pullup : Mode::input_pulldown);
        m5gfx::pinMode(GPIO_NUM_9, b ? Mode::input_pullup : Mode::input_pulldown);
        m5gfx::delayMicroseconds(30);
        return m5gfx::gpio_in(GPIO_NUM_8) == a && m5gfx::gpio_in(GPIO_NUM_9) == b;
    };
    const bool ok = follows(false, false) && follows(true, false)
                 && follows(false, true) && follows(false, false);
    g8.restore();
    g9.restore();
    return ok;
}

// M5Cardputer 1.1.1 uses GPIO11 for the ADV keyboard interrupt. It is a
// matrix output on the other boards, so touch it only after the ADV probe.
static constexpr auto ADV_KEYBOARD_IRQ = GPIO_NUM_11;

static bool prepareAdvKeyboard() {
    // A warm restart can retain the previous reader's configuration. Start
    // with KE_IEN clear so InputManager's readback proves this boot reached
    // enableInterrupts(), which follows the reader's interrupt setup attempt.
    auto& bus = M5Cardputer.In_I2C;
    uint8_t cfg;
    if (!bus.readRegister(0x34, TCA8418_REG_CFG, &cfg, 1, 400000)) return false;
    if (cfg & TCA8418_REG_CFG_KE_IEN) {
        const uint8_t disabled = cfg & ~TCA8418_REG_CFG_KE_IEN;
        if (!bus.writeRegister8(0x34, TCA8418_REG_CFG, disabled, 400000) ||
            !bus.readRegister(0x34, TCA8418_REG_CFG, &cfg, 1, 400000) || cfg != disabled)
            return false;
    }
    // Arduino pinMode preserves the previous edge setting. Clear both it
    // and the CPU route so a failed attach cannot pass on stale state.
    return gpio_intr_disable(ADV_KEYBOARD_IRQ) == ESP_OK &&
           gpio_set_intr_type(ADV_KEYBOARD_IRQ, GPIO_INTR_DISABLE) == ESP_OK;
}

bool init(uint8_t rotation, uint8_t brightness) {
    if (s_initialized) return true;

    // M5Cardputer auto-initializes in M5.begin(), but we
    // configure display settings here for CardGFX's needs.
    auto cfg = M5.config();
    cfg.serial_baudrate = 115200;
    cfg.internal_imu = true;
    // Reserve the Grove pins for the printer on every model.
    cfg.external_imu = false;
    cfg.external_rtc = false;
    cfg.external_display_value = 0;
    // M5Unified 0.2.29 initializes once. Identify the board and start its
    // internal bus before M5Cardputer can select a keyboard reader.
    M5.begin(cfg);
    if (!M5.getDisplayCount()) {
        detail::startupError = "Display init failed";
        return false;
    }
    const auto board = M5.getBoard();
    const bool adv = board == m5::board_t::board_M5CardputerADV;
    if (adv) {
        if (!prepareAdvKeyboard()) {
            detail::startupError = "ADV keyboard unavailable";
            return false;
        }
    } else if (board == m5::board_t::board_M5Cardputer) {
        if (!matrixPinsFloat()) {
            detail::startupError = "Board unclear. Power cycle";
            return false;
        }
    } else {
        detail::startupError = "M5 Cardputer required";
        return false;
    }
    // InputManager installs the matrix reader separately on K132/K132-V11.
    M5Cardputer.begin(cfg, false);
    // attachInterruptArg returns void, and the TCA can be enabled even if
    // the ESP32 ISR service failed. On the S3 a successful handler install
    // enables the CPU route in addition to selecting CHANGE (both edges).
    if (adv && (!AdvKeyboardReader::install() ||
                GPIO.pin[ADV_KEYBOARD_IRQ].int_type != GPIO_INTR_ANYEDGE ||
                GPIO.pin[ADV_KEYBOARD_IRQ].int_ena != GPIO_LL_INTR_ENA)) {
        detail::startupError = "Keyboard init failed";
        return false;
    }

    M5Cardputer.Display.setRotation(rotation);
    M5Cardputer.Display.setBrightness(brightness);
    M5Cardputer.Display.setColorDepth(COLOR_DEPTH);
    M5Cardputer.Display.setSwapBytes(true);

    // Start with a black screen
    M5Cardputer.Display.fillScreen(0x0000);

    // Allow display controller to fully stabilize before pushImage calls
    delay(50);

    s_initialized = true;
    detail::startupError = nullptr;
    return true;
}

void pushRegion(int16_t x, int16_t y, uint16_t w, uint16_t h,
                const uint16_t* buffer) {
    if (!s_initialized || !buffer) return;

    // pushImage handles the SPI transaction internally.
    // The buffer is RGB565, row-major.
    M5Cardputer.Display.pushImage(x, y, w, h, buffer);
}

void fillRect(int16_t x, int16_t y, uint16_t w, uint16_t h,
              uint16_t color) {
    if (!s_initialized) return;
    M5Cardputer.Display.fillRect(x, y, w, h, color);
}

void clear(uint16_t color) {
    if (!s_initialized) return;
    M5Cardputer.Display.fillScreen(color);
}

void setBrightness(uint8_t brightness) {
    if (!s_initialized) return;
    M5Cardputer.Display.setBrightness(brightness);
}

void* driverHandle() {
    return &M5Cardputer.Display;
}

} // namespace HAL
} // namespace CardGFX
