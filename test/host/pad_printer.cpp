// The host RNG supplies 00..FF once, covering every accepted and rejected byte.
#include "pad_printer.h"
#include <cassert>
#include <cstdio>
#include <string>

namespace {
using Result = PadPrinter::Result;
constexpr auto pairs = DisplayMode::OTP;
constexpr auto alpha = DisplayMode::ALPHANUM;

std::string expected(DisplayMode mode) {
    const bool numeric = mode == pairs;
    std::string slip = "\x1b@40AFF2E9  ";
    slip += numeric ? "00-49  N=250\n" : "1-9 0 A-Z  N=252\n";
    const unsigned width = numeric ? 8 : 20;
    const unsigned count = numeric ? 250 : 252;
    for (unsigned i = 0; i < count; ++i) {
        if (i % width == 0) {
            char label[8];
            std::snprintf(label, sizeof(label), "%03u| ", i + 1);
            slip += label;
        } else if (numeric) {
            slip += i % 4 ? " " : "  ";
        } else if (i % 5 == 0) {
            slip += ' ';
        }
        if (numeric) {
            if (i < 50) slip += '0';
            slip += std::to_string(i / 5);
        } else {
            slip += "1234567890ABCDEFGHIJKLMNOPQRSTUVWXYZ"[i / 7];
        }
        if ((i + 1) % width == 0 || i + 1 == count) slip += '\n';
    }
    return slip + "END 40AFF2E9\n\n\n\n\n";
}

void finish(PadPrinter& printer, const KeySession& key) {
    for (int i = 0; i < 300; ++i) {
        delay(33);
        const auto state = printer.tick(key);
        assert(Serial.sent.empty() && state != Result::Failed);
        if (state == Result::Sent) {
            assert(!Serial1 && printer.tick(key) == Result::Failed);
            return;
        }
    }
    assert(false);
}

void testOutput(const KeySession& key, DisplayMode mode) {
    for (unsigned copies : {1, 2}) {
        PadPrinter printer;
        Serial1 = {};
        clockMs = UINT32_MAX - 100;
        assert(!printer.start(key, mode, 0, 9600));
        assert(!printer.start(key, mode, 3, 9600));
        assert(!printer.start(key, DisplayMode::HEX_VIEW, 1, 9600));
        assert(printer.start(key, mode, copies, 9600));
        assert(!printer.startTest(9600) && !printer.start(key, mode, 1, 9600));
        assert(Serial1 && Serial1.tx == 1 && Serial1.rx == -1);
        assert(Serial1.config == SERIAL_8N1 && Serial1.baud == 9600 && Serial1.sent.empty());
        assert(printer.tick(key) == Result::Sending && Serial1.sent.empty());
        delay(100);
        assert(printer.tick(key) == Result::Sending && printer.remaining() == 1);
        delay(80);
        assert(printer.tick(key) == Result::Sending && Serial1.sent == "\x1b@");
        finish(printer, key);
        const auto slip = expected(mode);
        assert(Serial1.sent == (copies == 1 ? slip : slip + slip));
        assert(!printer.start(key, mode, 2, 9600));
        assert(!printer.start(key, mode == pairs ? alpha : pairs, 1, 9600));
        if (copies == 1) {
            assert(printer.start(key, mode, 1, 9600));
            finish(printer, key);
        }
        assert(!printer.remaining() && !printer.start(key, mode, 1, 9600));
        assert(Serial1.sent == slip + slip);
    }
}

void testErrors(const KeySession& key) {
    PadPrinter printer;
    Serial1 = {};
    Serial1.failInit = true;
    assert(!printer.start(key, alpha, 2, 9600));
    assert(Serial1.sent.empty() && printer.remaining() == 2);
    Serial1.failInit = false;
    assert(printer.start(key, pairs, 2, 9600));
    delay(100);
    for (int i = 0; i < 3; ++i) {
        assert(printer.tick(key) == Result::Sending);
        delay(100);
    }
    Serial1.shortWrite = true;
    assert(printer.tick(key) == Result::Failed && !Serial1 && printer.remaining() == 1);
    assert(!Serial1.sent.ends_with("\n"));
    Serial1.shortWrite = false;
    assert(!printer.start(key, alpha, 1, 9600));
    assert(printer.start(key, pairs, 1, 9600));
    delay(100);
    assert(printer.tick(key) == Result::Sending);
    delay(100);
    Serial1.failDrain = true;
    assert(printer.tick(key) == Result::Failed && !Serial1 && !printer.remaining());
    assert(!printer.start(key, pairs, 1, 9600));
}
}

int main() {
    KeySession key;
    PadPrinter printer;
    assert(!printer.start(key, pairs, 1, 9600));
    assert(printer.startTest(115200));
    finish(printer, key);
    assert(Serial1.sent == "\x1b@GROVE TEST  115200  8N1\n"
                           "001| 00 01 02 03  46 47 48 49\n"
                           "001| 12345 67890 ABCDE FGHIJ\n"
                           "021| KLMNO PQRST UVWXY Z\nEND TEST\n\n\n\n\n");
    assert(printer.remaining() == 2 && !fillCount);
    radioRunning = true;
    key.start();
    assert(!printer.start(key, pairs, 1, 9600));
    while (key.status() == KeySession::State::Generating) key.tick();
    testOutput(key, pairs);
    testOutput(key, alpha);
    testErrors(key);
    assert(fillCount == 8 && Serial.sent.empty());
    std::puts("Grove pad printing checks passed");
}
