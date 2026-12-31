#include "usb_export.h"
#include <cardgfx_hal.h>
#include <Arduino.h>
#include <atomic>
#include <cstring>
#include <Crypto.h>
#include <tusb.h>
#include <device/dcd.h>
#include <device/usbd_pvt.h>

#if defined(ARDUINO_ARCH_ESP32) && (ARDUINO_USB_MODE || !ARDUINO_USB_CDC_ON_BOOT)
#error "USB export requires the TinyUSB CDC interface at boot"
#endif

namespace {
// Arduino-ESP32 3.3.5 USBCDC.cpp, load_cdc_descriptor(), CDC0 data IN.
constexpr uint8_t DATA_IN = 0x84;
constexpr uint32_t PACKET_TIMEOUT_MS = 250;
constexpr uint32_t EXPORT_TIMEOUT_MS = 10000;
constexpr unsigned PACKETS_PER_FRAME = 8;
static_assert(sizeof(KeyView::Packet) < CFG_TUD_CDC_EP_BUFSIZE);

constexpr struct {
    DisplayMode format;
    const char* heading;
} sections[] = {
    {DisplayMode::OTP, "--- KEY (OTP) ---\n"},
    {DisplayMode::DIGITS, "--- KEY (normalized digits) ---\n"},
    {DisplayMode::BINARY, "--- KEY (binary) ---\n"},
    {DisplayMode::HEX_VIEW, "--- KEY (raw hex) ---\n"},
};
constexpr size_t SECTION_COUNT = sizeof(sections) / sizeof(sections[0]);
std::atomic<bool> interrupted{false};

bool idle() {
    return tud_cdc_write_available() == CFG_TUD_CDC_TX_BUFSIZE &&
           usbd_edpt_ready(BOARD_TUD_RHPORT, DATA_IN);
}
}

// TinyUSB may invoke this hook in interrupt context. Latch even a reset
// followed by a reconnect between polls. A setup request could change DTR.
extern "C" void IRAM_ATTR tud_event_hook_cb(uint8_t, uint32_t event, bool) {
    if (event == DCD_EVENT_BUS_RESET || event == DCD_EVENT_UNPLUGGED ||
        event == DCD_EVENT_SUSPEND || event == DCD_EVENT_SETUP_RECEIVED)
        interrupted.store(true, std::memory_order_relaxed);
}

bool UsbExport::request() {
    cancel();
    sending = false;
    if (disabled || !tud_inited()) return false;
    interrupted.store(false, std::memory_order_relaxed);
    if (!tud_cdc_connected()) return false;
    discard();
    active = !disabled && tud_cdc_connected() && !interrupted.load(std::memory_order_relaxed);
    return active;
}

UsbExport::operator bool() const {
    return active && tud_cdc_connected() && !interrupted.load(std::memory_order_relaxed);
}

void UsbExport::discard() {
    // TinyUSB clears both FIFO indices, even when queued bytes wrap. A packet
    // already handed to the controller cannot be recalled. If still pending,
    // detach to prevent another monitor picking it up on this boot.
    const bool cleared = tud_cdc_write_clear();
    const bool drained = idle();
    if (line == Line::Ending) line = drained && *this ? Line::Complete : Line::Partial;
    active = false;
    if (drained) clean(txPacket);
    if (!cleared || !drained) {
        disabled = true;
        tud_disconnect();
    }
}

void UsbExport::cancel() {
    if (active) discard();
}

// The previous CDC completion callback can drain the software FIFO between
// write and flush. Submit one short packet directly on the claimed CDC IN
// endpoint instead. TinyUSB releases the claim on completion or xfer failure.
bool UsbExport::submitClaimed(const char* data, size_t length) {
    static_assert(sizeof(txPacket) == CFG_TUD_CDC_EP_BUFSIZE);
    if (!length || length >= sizeof(txPacket)) {
        usbd_edpt_release(BOARD_TUD_RHPORT, DATA_IN);
        return false;
    }
    clean(txPacket);
    memcpy(txPacket, data, length);
    if (!*this) {
        usbd_edpt_release(BOARD_TUD_RHPORT, DATA_IN);
        return false;
    }
    if (!usbd_edpt_xfer(BOARD_TUD_RHPORT, DATA_IN, txPacket, length, false)) return false;
    if (data[length - 1] != '\n') line = Line::Partial;
    else if (line == Line::Partial) line = Line::Ending;
    return bool(*this);
}

UsbExport::Result UsbExport::send(const uint8_t* data, size_t length) {
    if (!active) return Result::Failed;
    if (!sending) {
        sending = true;
        startedAt = lastWrite = millis();
        section = 0;
        heading = true;
        cursor = {};
    }

    // Yield to the keyboard and display as soon as the endpoint is busy.
    // Even an immediately ready host gets only a small batch each frame.
    for (unsigned packet = 0; data && *this; ++packet) {
        if (packet == PACKETS_PER_FRAME) return Result::Sending;
        const bool ready = idle();
        const uint32_t now = millis();
        if (!*this || uint32_t(now - startedAt) >= EXPORT_TIMEOUT_MS) break;
        if (ready && line == Line::Ending) line = Line::Complete;
        // Wait for the final packet to drain before reporting completion.
        if (ready && section == SECTION_COUNT) {
            clean(txPacket);
            active = false;
            return Result::Complete;
        }
        // A stop request may be behind an earlier switch event. Recheck
        // between packets, keeping disconnect and timeout handling active.
        if (ready && CardGFX::HAL::keyboardPending()) return Result::Sending;
        // A completion may still own the claim even when busy has cleared.
        // Never advance the formatter until we own the endpoint.
        if (!ready || !usbd_edpt_claim(BOARD_TUD_RHPORT, DATA_IN)) {
            if (uint32_t(now - lastWrite) >= PACKET_TIMEOUT_MS) break;
            return Result::Sending;
        }

        // An interrupt can also arrive while claiming the endpoint.
        if (CardGFX::HAL::keyboardPending()) {
            usbd_edpt_release(BOARD_TUD_RHPORT, DATA_IN);
            return Result::Sending;
        }

        const auto& part = sections[section];
        if (heading) {
            // Only a fresh confirmation may terminate a previous partial row.
            if (line == Line::Partial) {
                if (!submitClaimed("\n", 1)) break;
            } else {
                if (!submitClaimed(part.heading, strlen(part.heading))) break;
                heading = false;
            }
        } else {
            KeyView::Packet block;
            const size_t used = KeyView(data, length, part.format).usbPacket(cursor, block);
            const bool ok = submitClaimed(block, used);
            clean(block);
            if (!ok) break;
            if (cursor.next == length) {
                ++section;
                heading = true;
                cursor = {};
            }
        }
        lastWrite = millis();
    }
    discard();
    return Result::Failed;
}
