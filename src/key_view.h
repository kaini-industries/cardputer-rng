#pragma once

#include <cstddef>
#include <cstdint>

enum class DisplayMode { OTP, DIGITS, HEX_VIEW, BINARY };

// A non-owning view. Each row contains complete tokens, with at most
// 38 printable characters (13 hex bytes or pairs, 38 digits, 4 binary bytes).
class KeyView {
public:
    static constexpr size_t ROWS = 13;
    using Row = char[39];

    KeyView(const uint8_t* bytes, size_t count, DisplayMode format)
        : data(bytes), length(count), mode(format) {}

    const char* name() const {
        switch (mode) {
            case DisplayMode::OTP:      return "OTP";
            case DisplayMode::DIGITS:   return "DIGITS";
            case DisplayMode::HEX_VIEW: return "HEX";
            case DisplayMode::BINARY:   return "BINARY";
        }
        return "";
    }

    size_t tokenCount() const {
        if (!decimal()) return length;
        size_t count = 0;
        for (size_t i = 0; i < length; ++i) count += data[i] < 250;
        return count;
    }

    size_t pages() const {
        const size_t perPage = ROWS * columns();
        const size_t n = tokenCount();
        return n ? (n + perPage - 1) / perPage : 1;
    }

    // Rows are indexed across the whole view, starting at zero.
    size_t row(size_t index, Row& line) const {
        const size_t perRow = columns();
        if (index > length / perRow) {
            line[0] = '\0';
            return 0;
        }
        size_t skip = index * perRow;
        size_t used = 0;
        size_t count = 0;
        for (size_t i = 0; i < length && count < perRow; ++i) {
            const uint8_t value = data[i];
            if (decimal() && value >= 250) continue;
            if (skip) {
                --skip;
                continue;
            }
            if (count && mode != DisplayMode::DIGITS) line[used++] = ' ';
            used += encode(value, line + used);
            ++count;
        }
        line[used] = '\0';
        return used;
    }

    // Keep only the position between frames. Unlike display rows, the USB
    // stream has compact binary and hex, with a newline every 32 hex bytes.
    struct Cursor {
        size_t next = 0;
        bool first = true;
    };
    using Packet = char[63]; // One short full-speed USB packet.

    size_t usbPacket(Cursor& cursor, Packet& block) const {
        size_t used = 0;
        // Leave room for a complete token (up to eight bits) and final LF.
        while (cursor.next < length && used + 9 <= sizeof(block)) {
            uint8_t value = data[cursor.next++];
            if (decimal() && value >= 250) continue;
            if (mode == DisplayMode::OTP && !cursor.first) block[used++] = ' ';
            used += encode(value, block + used);
            cursor.first = false;
            if (mode == DisplayMode::HEX_VIEW && cursor.next % 32 == 0 && cursor.next < length)
                block[used++] = '\n';
        }
        if (cursor.next == length) block[used++] = '\n';
        return used;
    }

private:
    bool decimal() const { return mode == DisplayMode::DIGITS || mode == DisplayMode::OTP; }

    size_t columns() const {
        if (mode == DisplayMode::DIGITS) return 38;
        if (mode == DisplayMode::BINARY) return 4;
        return 13;
    }

    size_t encode(uint8_t value, char* dest) const {
        static constexpr char HEX_DIGITS[] = "0123456789ABCDEF";
        switch (mode) {
            case DisplayMode::OTP:
                dest[0] = char('0' + value / 50);
                dest[1] = char('0' + (value / 5) % 10);
                return 2;
            case DisplayMode::DIGITS:
                dest[0] = char('0' + value / 25);
                return 1;
            case DisplayMode::HEX_VIEW:
                dest[0] = HEX_DIGITS[value >> 4];
                dest[1] = HEX_DIGITS[value & 15];
                return 2;
            case DisplayMode::BINARY:
                for (int n = 0; n < 8; ++n) dest[n] = char('0' + ((value >> (7-n)) & 1));
                return 8;
        }
        return 0;
    }

    const uint8_t* data;
    size_t length;
    DisplayMode mode;
};
