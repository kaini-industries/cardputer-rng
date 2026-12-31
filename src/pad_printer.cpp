#include "pad_printer.h"
#include <cardgfx_hal.h>
#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/uart.h>

namespace {
// ADV HY2.0-4P, white wire. Leave the printer's TX and Grove 5V disconnected.
constexpr gpio_num_t GROVE_TX = GPIO_NUM_1;
constexpr uint32_t LINE_MS = 90;
constexpr uint32_t FEED_MS = 500;
}

void PadPrinter::cancel() {
    if (part != Part::Idle) {
        // Arduino-ESP32 reconnects the GPIO output latch when detaching
        // UART TX. Leave the wire at the UART idle level between jobs.
        gpio_set_level(GROVE_TX, 1);
        Serial1.end();
    }
    part = Part::Idle;
    pending = 0;
}

void PadPrinter::reset() {
    cancel();
    used = 0;
    lockedFormat = DisplayMode::OTP;
}

bool PadPrinter::open(unsigned baud) {
    if (part != Part::Idle || baud < 9600) return false;
    Serial1.begin(baud, SERIAL_8N1, -1, GROVE_TX);
    if (!Serial1) return false;
    speed = baud;
    lastWrite = millis(); // Allow idle time before the first ESC.
    part = Part::Init;
    return true;
}

bool PadPrinter::start(const KeySession& session, DisplayMode mode, unsigned copies, unsigned baud) {
    if (!copies || copies > remaining() || (used && mode != lockedFormat)) return false;
    if (mode != DisplayMode::OTP && mode != DisplayMode::ALPHANUM) return false;
    if (!session.data() || !KeyView(session.data(), KeySession::SIZE, mode).tokenCount()) return false;
    if (!open(baud)) return false;
    lockedFormat = mode;
    pending = copies;
    test = false;
    return true;
}

bool PadPrinter::startTest(unsigned baud) {
    if (!open(baud)) return false;
    pending = 1;
    test = true;
    return true;
}

size_t PadPrinter::nextLine(const KeySession& session, KeyView::Row& line) {
    if (part == Part::Init) {
        // Count an attempt before its first write. A partial transmission
        // or an unplugged printer must never permit a third copy.
        if (!test) ++used;
        row = 0;
        part = Part::Header;
        return snprintf(line, sizeof(line), "\x1b@"); // ESC @, reset print modes
    }
    if (test) {
        if (part == Part::Header) {
            part = Part::Rows;
            return snprintf(line, sizeof(line), "GROVE TEST  %u  8N1\n", speed);
        }
        static constexpr const char* samples[] = {
            "001| 00 01 02 03  46 47 48 49\n",
            "001| 12345 67890 ABCDE FGHIJ\n",
            "021| KLMNO PQRST UVWXY Z\n",
        };
        if (row < sizeof(samples) / sizeof(samples[0]))
            return snprintf(line, sizeof(line), "%s", samples[row++]);
        part = Part::Feed;
        return snprintf(line, sizeof(line), "END TEST\n\n\n\n\n");
    }

    const KeyView pad(session.data(), KeySession::SIZE, lockedFormat);
    if (part == Part::Rows) {
        const size_t count = pad.row(row++, line, true);
        if (count) {
            line[count] = '\n';
            return count + 1;
        }
    }

    KeySession::Id id;
    session.formatId(id);
    size_t count;
    if (part == Part::Header) {
        part = Part::Rows;
        count = snprintf(line, sizeof(line), "%s  %s  N=%u\n", id,
                         lockedFormat == DisplayMode::OTP ? "00-49" : "1-9 0 A-Z",
                         unsigned(pad.tokenCount()));
    } else {
        part = Part::Feed;
        count = snprintf(line, sizeof(line), "END %s\n\n\n\n\n", id);
    }
    clean(id);
    return count;
}

PadPrinter::Result PadPrinter::tick(const KeySession& session) {
    if (part == Part::Idle) return Result::Failed;
    const uint32_t wait = part == Part::Feed ? FEED_MS : LINE_MS;
    if (uint32_t(millis() - lastWrite) < wait) return Result::Sending;
    // At 9600 8N1 even a full line drains in under 40 ms. Check locally
    // before advancing. The one-way wire cannot report paper or power loss.
    if ((!test && !session.data()) || uart_wait_tx_done(UART_NUM_1, pdMS_TO_TICKS(10)) != ESP_OK) {
        cancel();
        return Result::Failed;
    }
    // Do not commit a row or start the next copy ahead of a queued stop.
    if (CardGFX::HAL::keyboardPending()) return Result::Sending;
    if (part == Part::Feed) {
        if (!--pending) {
            cancel();
            return Result::Sent;
        }
        part = Part::Init;
    }

    KeyView::Row line;
    const size_t count = nextLine(session, line);
    // Serial1 has no software TX buffer. Unlike HardwareSerial::write,
    // uart_tx_chars reports short writes and does not wait for space.
    const bool ok = count && count < sizeof(line) &&
                    uart_tx_chars(UART_NUM_1, line, count) == int(count);
    clean(line);
    if (!ok) {
        cancel();
        return Result::Failed;
    }
    lastWrite = millis();
    return Result::Sending;
}
