#pragma once

#include "key_view.h"

// Sole writer to native USB CDC port 0. A request binds the confirmation to
// this connection. Only call send() after a separate confirmation.
class UsbExport {
public:
    enum class Result { Sending, Complete, Failed };

    bool request();
    explicit operator bool() const;
    Result send(const uint8_t* data, size_t length);
    void cancel();
    bool blocked() const { return disabled; }

private:
    void discard();
    bool submitClaimed(const char* data, size_t length);

    // The controller borrows this buffer until the IN endpoint goes idle.
    // The app's single UsbExport lives for the entire boot.
    alignas(4) uint8_t txPacket[64]{};

    bool active = false;
    bool disabled = false;
    // A reset can drop the packet that was going to terminate a partial row.
    enum class Line { Complete, Partial, Ending };
    Line line = Line::Complete;
    bool sending = false;
    uint32_t startedAt = 0;
    uint32_t lastWrite = 0;
    size_t section = 0;
    bool heading = true;
    KeyView::Cursor cursor;
};
