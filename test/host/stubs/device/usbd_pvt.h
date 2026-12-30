#pragma once
#include <tusb.h>
inline bool usbd_edpt_ready(uint8_t port, uint8_t address) {
    assert(port == BOARD_TUD_RHPORT && address == 0x84);
    if (cdc.onPoll) cdc.onPoll();
    return !cdc.busy;
}

inline bool usbd_edpt_claim(uint8_t port, uint8_t address) {
    assert(port == BOARD_TUD_RHPORT && address == 0x84);
    if (cdc.busy || cdc.claimed) return false;
    cdc.claimed = true;
    if (cdc.onClaim) cdc.onClaim();
    return true;
}

inline bool usbd_edpt_release(uint8_t port, uint8_t address) {
    assert(port == BOARD_TUD_RHPORT && address == 0x84 && cdc.claimed && !cdc.busy);
    cdc.claimed = false;
    return true;
}

inline bool usbd_edpt_xfer(uint8_t port, uint8_t address, uint8_t* data,
                           uint16_t length, bool inIsr) {
    assert(tud_cdc_connected() && !cdc.count && !inIsr);
    assert(length && length < CFG_TUD_CDC_EP_BUFSIZE && uintptr_t(data) % 4 == 0);
    // Default to immediate completion. onSubmit can keep the endpoint busy.
    usbd_edpt_release(port, address);
    if (cdc.rejectTransfer || Serial.write(data, length) != length) return false;
    cdc.submitted = data;
    cdc.submittedLength = length;
    Serial.flush();
    if (cdc.onSubmit) cdc.onSubmit();
    return true;
}
