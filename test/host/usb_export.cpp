// Exercise the production transport against disposable CDC FIFO contents.
#include "usb_export.h"
#include <cardgfx_hal.h>
#include <tusb.h>
#include <device/dcd.h>
#include <cassert>
#include <cstdio>

namespace {
using Result = UsbExport::Result;
constexpr uint8_t data[256]{};
constexpr size_t length = sizeof(data);
constexpr auto heading = "--- KEY (OTP) ---\n";

void reset() {
    Serial = {};
    cdc = {};
    clockMs = 0;
}

void finish(UsbExport& port) {
    for (int i = 0; i < 100; ++i) {
        auto result = port.send(data, length);
        if (result == Result::Complete) return;
        assert(result == Result::Sending);
        delay(33);
    }
    assert(false && "USB export did not finish");
}

void testSuccess() {
    reset();
    UsbExport port;
    assert(!port && port.send(data, 1) == Result::Failed);
    assert(port.request());
    // Four headings and four one-byte representations fit in one batch.
    assert(port.send(data, 1) == Result::Sending && Serial.flushes == 8);
    assert(Serial.sent == "--- KEY (OTP) ---\n00\n--- KEY (normalized digits) ---\n0\n"
                          "--- KEY (binary) ---\n00000000\n--- KEY (raw hex) ---\n00\n");
    cdc.busy = true;
    assert(port.send(data, 1) == Result::Sending && !millis());
    cdc.busy = false;
    tud_event_hook_cb(0, DCD_EVENT_XFER_COMPLETE, true);
    assert(port.send(data, 1) == Result::Complete && !port && !port.blocked());
    assert(Serial.flushes == 8 && !cdc.count);
}

void testCompletionDuringWrite() {
    reset();
    UsbExport port;
    assert(port.request());
    finish(port);
    const auto expected = Serial.sent;
    const auto packets = Serial.flushes;

    for (bool pending : {false, true}) {
        reset();
        assert(port.request());
        // The preceding IN callback can still be running after the endpoint
        // first looks ready. It must never find an export in the CDC FIFO.
        cdc.onClaim = [] { assert(!cdc.count && !tud_cdc_write_flush()); };
        if (pending) cdc.onSubmit = [] { if (Serial.flushes == 2) cdc.busy = true; };
        assert(port.send(data, length) == Result::Sending);
        if (pending) {
            assert(Serial.flushes == 2 && cdc.busy);
            const size_t len = cdc.submittedLength;
            const auto row = Serial.sent.substr(Serial.sent.size() - len);
            delay(99);
            assert(port.send(data, length) == Result::Sending && Serial.flushes == 2);
            assert(!memcmp(cdc.submitted, row.data(), len)); // Buffer remains valid.
            cdc.busy = false;
        }
        finish(port);
        assert(std::all_of(cdc.submitted, cdc.submitted + 64, [](auto b) { return b == 0; }));
        assert(Serial.sent == expected && Serial.flushes == packets && !cdc.detached);
    }
}

void testClaimContention() {
    reset();
    UsbExport port;
    assert(port.request());
    finish(port);
    const auto expected = Serial.sent;

    reset();
    assert(port.request());
    cdc.onSubmit = [] { if (Serial.flushes == 2) cdc.claimed = true; };
    assert(port.send(data, length) == Result::Sending && Serial.flushes == 2);
    delay(33);
    assert(port.send(data, length) == Result::Sending && Serial.flushes == 2);
    cdc.claimed = false;
    finish(port);
    assert(Serial.sent == expected);

    reset();
    assert(port.request());
    cdc.claimed = true;
    assert(port.send(data, length) == Result::Sending);
    delay(250);
    assert(port.send(data, length) == Result::Failed && Serial.sent.empty());
    assert(cdc.claimed); // We never acquired this claim.
}

void testWrappedAbort() {
    for (int failure = 0; failure < 2; ++failure) {
        reset();
        UsbExport port;
        // Stale CDC data straddling the FIFO boundary must never be sent.
        cdc.head = 52;
        assert(tud_cdc_write(data, 24) == 24);
        assert(port.request() && !cdc.count);
        if (failure == 0) cdc.rejectTransfer = true;
        if (failure == 1) cdc.onClaim = [] {
            Serial.connected = false;
            tud_event_hook_cb(0, DCD_EVENT_UNPLUGGED, true);
        };
        assert(port.send(data, length) == Result::Failed);
        assert(!cdc.claimed && !cdc.count && !port && !port.blocked());
        Serial.connected = true;
        cdc.rejectTransfer = false;
        cdc.onClaim = nullptr;
        assert(!tud_cdc_write_flush() && Serial.sent.empty());
        assert(port.send(data, length) == Result::Failed);
        assert(port.request());
        finish(port);
        assert(Serial.sent.starts_with(heading));
    }
}

void testInterrupted() {
    for (auto event : {DCD_EVENT_BUS_RESET, DCD_EVENT_UNPLUGGED, DCD_EVENT_SUSPEND,
                       DCD_EVENT_SETUP_RECEIVED}) {
        reset();
        UsbExport port;
        assert(port.request());
        tud_event_hook_cb(0, event, true); // Reconnected before the next poll.
        assert(!port && port.send(data, length) == Result::Failed);
        assert(Serial.sent.empty() && !cdc.count);
    }
    reset();
    UsbExport port;
    assert(port.request());
    cdc.onPoll = [] {
        if (Serial.flushes == 2) tud_event_hook_cb(0, DCD_EVENT_SETUP_RECEIVED, true);
    };
    assert(port.send(data, length) == Result::Failed && !port.blocked());
    assert(Serial.flushes == 2 && !cdc.count && Serial.sent.back() != '\n');
    cdc.onPoll = nullptr;
    auto partial = Serial.sent;
    assert(port.request());
    port.cancel(); // Cancelling a prompt must not send even the separator.
    assert(Serial.sent == partial && !tud_cdc_write_flush());
    assert(port.request());
    finish(port);
    assert(Serial.sent.starts_with(partial + "\n" + heading));
    auto complete = Serial.sent.substr(partial.size() + 1);
    Serial.sent.clear();
    assert(port.request());
    finish(port);
    assert(Serial.sent == complete);
}

void testLostLineEnding() {
    reset();
    UsbExport port;
    assert(port.request());
    cdc.onSubmit = [] {
        // Reset before the reader receives the packet closing the OTP row.
        if (Serial.flushes > 2 && Serial.sent.back() == '\n') {
            Serial.sent.resize(Serial.sent.size() - cdc.submittedLength);
            tud_event_hook_cb(0, DCD_EVENT_BUS_RESET, true);
        }
    };
    assert(port.send(data, length) == Result::Sending);
    assert(port.send(data, length) == Result::Failed && !port.blocked());
    const auto partial = Serial.sent;
    assert(!partial.empty() && partial.back() != '\n');
    cdc.onSubmit = nullptr;
    assert(port.request());
    finish(port);
    assert(Serial.sent.starts_with(partial + "\n" + heading));
}

void testSlowReader() {
    reset();
    UsbExport port;
    assert(port.request());
    finish(port);
    const auto expected = Serial.sent;
    const auto packets = Serial.flushes;

    reset();
    assert(port.request());
    // A slow reader releases one packet every 100 ms. No call may wait for it.
    cdc.onPoll = [] { cdc.busy = millis() < Serial.flushes * 100; };
    for (unsigned i = 0; i < packets; ++i) {
        assert(port.send(data, length) == Result::Sending && Serial.flushes == i + 1);
        delay(99);
        assert(port.send(data, length) == Result::Sending && Serial.flushes == i + 1);
        assert(millis() == i * 100 + 99);
        delay(1);
    }
    assert(port.send(data, length) == Result::Complete && Serial.sent == expected);

    // A rejected submission in the middle or at the end stops subsequent packets.
    for (unsigned failAfter : {1u, packets / 2, packets - 1}) {
        reset();
        UsbExport interrupted;
        assert(interrupted.request());
        cdc.onPoll = [] { cdc.busy = Serial.flushes > millis(); };
        for (unsigned i = 0; i < failAfter; ++i) {
            assert(interrupted.send(data, length) == Result::Sending);
            delay(1);
        }
        cdc.rejectTransfer = true;
        assert(interrupted.send(data, length) == Result::Failed && !cdc.count && !interrupted);
        assert(Serial.flushes == failAfter && expected.starts_with(Serial.sent));
    }
}

void testBlocked() {
    for (int failure = 0; failure < 3; ++failure) {
        reset();
        UsbExport port;
        assert(port.request());
        if (failure == 0) {
            clockMs = UINT32_MAX - 100;
            cdc.onPoll = [] { if (Serial.flushes) cdc.busy = true; };
            assert(port.send(data, length) == Result::Sending && Serial.sent == heading);
            delay(249);
            assert(port.send(data, length) == Result::Sending);
            delay(1);
            assert(port.send(data, length) == Result::Failed && Serial.sent == heading);
            cdc.onPoll = nullptr;
        } else {
            cdc.onClaim = [] {
                cdc.count = 2;
                tud_event_hook_cb(0, DCD_EVENT_BUS_RESET, true);
            };
            cdc.clearFails = failure == 1;
            cdc.partialClear = failure == 2;
            assert(port.send(data, length) == Result::Failed);
        }
        assert(cdc.detached && port.blocked());
        cdc.busy = cdc.clearFails = cdc.partialClear = false;
        assert(!tud_cdc_write_flush());
        cdc.detached = false; // Even a fresh connection cannot lift the lockout.
        assert(!port.request() && port.send(data, 1) == Result::Failed);
    }
}

void testKeyboardPause() {
    using CardGFX::HAL::detail::keyboardWake;
    reset();
    UsbExport port;
    assert(port.request());
    finish(port);
    const auto expected = Serial.sent;

    // A pending event at claim or after a packet must pause without
    // advancing the cursor or leaving the endpoint claimed.
    for (bool duringClaim : {true, false}) {
        reset();
        assert(port.request());
        if (duringClaim) cdc.onClaim = [] { keyboardWake.store(1); };
        else cdc.onSubmit = [] { keyboardWake.store(1); };
        assert(port.send(data, length) == Result::Sending && !cdc.claimed);
        assert(Serial.flushes == (duringClaim ? 0u : 1u));
        cdc.onClaim = cdc.onSubmit = nullptr;
        delay(330);
        assert(port.send(data, length) == Result::Sending && !cdc.claimed);
        assert(Serial.flushes == (duringClaim ? 0u : 1u));
        keyboardWake.store(0);
        finish(port);
        assert(Serial.sent == expected);
    }

    // Pending input cannot prolong the export deadline or mask a reset.
    for (bool disconnect : {true, false}) {
        reset();
        assert(port.request());
        keyboardWake.store(1);
        assert(port.send(data, length) == Result::Sending);
        if (disconnect) tud_event_hook_cb(0, DCD_EVENT_BUS_RESET, true);
        else delay(10000);
        assert(port.send(data, length) == Result::Failed && !port);
        keyboardWake.store(0);
        assert(Serial.sent.empty() && !cdc.claimed);
    }
}

void testOverallDeadline() {
    reset();
    UsbExport port;
    assert(port.request());
    clockMs = UINT32_MAX - 4500;
    // One packet drains every 200 ms, always under the per-packet timeout.
    cdc.onPoll = [] { cdc.busy = Serial.flushes > uint32_t(millis() - (UINT32_MAX - 4500)) / 200; };
    for (unsigned i = 0; i < 50; ++i) {
        assert(port.send(data, length) == Result::Sending && Serial.flushes == i + 1);
        delay(200);
    }
    assert(port.send(data, length) == Result::Failed && Serial.flushes == 50);
    assert(!port && !port.blocked() && !cdc.count);
}
}

int main() {
    testSuccess();
    testCompletionDuringWrite();
    testClaimContention();
    testWrappedAbort();
    testInterrupted();
    testLostLineEnding();
    testSlowReader();
    testBlocked();
    testKeyboardPause();
    testOverallDeadline();
    std::puts("USB export checks passed");
}
