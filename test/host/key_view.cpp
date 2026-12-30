#include "key_view.h"
#include <array>
#include <bitset>
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

namespace {
struct Format {
    DisplayMode mode;
    const char* name;
    size_t columns;
    bool spaced;
};

constexpr Format formats[] = {
    {DisplayMode::OTP, "OTP", 13, true},
    {DisplayMode::DIGITS, "DIGITS", 38, false},
    {DisplayMode::HEX_VIEW, "HEX", 13, true},
    {DisplayMode::BINARY, "BINARY", 4, true},
    {DisplayMode::ALPHANUM, "ALPHANUM", 30, false},
};

// Reference tokens use the documented ranges and standard formatting.
std::string token(DisplayMode mode, uint8_t input) {
    const unsigned value = input;
    char pair[3];
    switch (mode) {
        case DisplayMode::OTP:
            if (value >= 250) return {};
            std::snprintf(pair, sizeof(pair), "%02u", value * 50 / 250);
            return pair;
        case DisplayMode::DIGITS:
            if (value >= 250) return {};
            return std::to_string(value * 10 / 250);
        case DisplayMode::HEX_VIEW:
            std::snprintf(pair, sizeof(pair), "%02X", value);
            return pair;
        case DisplayMode::BINARY:
            return std::bitset<8>(value).to_string();
        case DisplayMode::ALPHANUM:
            if (value >= 252) return {};
            return std::string(1, "1234567890ABCDEFGHIJKLMNOPQRSTUVWXYZ"[value / 7]);
    }
    return {};
}

void check(const uint8_t* input, size_t length, const Format& format) {
    const KeyView view(input, length, format.mode);
    assert(std::string(view.name()) == format.name);
    std::vector<std::string> tokens;
    std::string serial;
    for (size_t i = 0; i < length; ++i) {
        const auto text = token(format.mode, input[i]);
        if (text.empty()) continue;
        if (format.mode == DisplayMode::OTP && !tokens.empty()) serial += ' ';
        if (format.mode == DisplayMode::HEX_VIEW && i && i % 32 == 0) serial += '\n';
        tokens.push_back(text);
        serial += text;
    }
    serial += '\n';

    static_assert(KeyView::ROWS == 13);
    const size_t perPage = 13 * format.columns;
    assert(view.tokenCount() == tokens.size());
    assert(view.pages() == (tokens.empty() ? 1 : 1 + (tokens.size() - 1) / perPage));

    // Reconstruct from all pages. Each row must contain whole tokens,
    // including the last partial row and the first row of every new page.
    size_t next = 0;
    KeyView::Row line;
    for (size_t page = 0; page < view.pages(); ++page) {
        for (size_t row = 0; row < KeyView::ROWS; ++row) {
            std::string expected;
            for (size_t col = 0; col < format.columns && next < tokens.size(); ++col) {
                if (col && format.spaced) expected += ' ';
                if (col && format.mode == DisplayMode::ALPHANUM && col % 5 == 0) expected += ' ';
                expected += tokens[next++];
            }
            const auto used = view.row(page * KeyView::ROWS + row, line);
            assert(used <= 38 && used == expected.size() && line[used] == '\0');
            assert(line == expected);
        }
    }
    assert(next == tokens.size());
    assert(view.row(view.pages() * KeyView::ROWS, line) == 0 && line[0] == '\0');

    KeyView::Cursor cursor;
    KeyView::Packet packet;
    std::string bytes;
    do {
        const auto start = cursor.next;
        const size_t used = view.usbPacket(cursor, packet);
        assert(used && used <= sizeof(packet));
        assert(cursor.next <= length && (cursor.next > start || !length));
        bytes.append(packet, used);
    } while (cursor.next < length);
    assert(bytes == serial);
}
} // namespace

int main() {
    std::array<uint8_t, 256> bytes{};
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<uint8_t>(i);
    for (const auto& format : formats) {
        check(nullptr, 0, format);
        for (auto value : bytes) check(&value, 1, format);
        // Serial chunk edges, raw hex line endings and exact page boundaries.
        for (size_t length : {8, 20, 31, 32, 33, 52, 53, 57, 169, 170, 256})
            check(bytes.data(), length, format);
    }

    // Exercise filtering inside rows and across pages, then reject every
    // decimal input while retaining all bytes in both raw representations.
    for (size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = static_cast<uint8_t>(i % 4 ? i % 250 : 250 + i % 6);
    for (const auto& format : formats) check(bytes.data(), bytes.size(), format);
    for (size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = static_cast<uint8_t>(250 + i % 6);
    for (const auto& format : formats) check(bytes.data(), bytes.size(), format);
    std::puts("Key view and USB stream checks passed");
}
