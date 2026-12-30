#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>

// Deterministic host fixtures. Single-word draws and block fills are separate.
inline unsigned hardwareReads = 0;
inline std::deque<uint32_t> hardwareWords;
inline uint32_t esp_random() {
    ++hardwareReads;
    if (hardwareWords.empty()) return 0;
    const auto word = hardwareWords.front();
    hardwareWords.pop_front();
    return word;
}

inline size_t fillCount = 0, fillBytes = 0;
inline void (*afterFill)() = nullptr;
inline uint8_t fillByteAt(size_t offset) {
    // Shift by one each 256 bytes so subsequent requests are distinguishable.
    return static_cast<uint8_t>(offset + offset / 256);
}
inline void esp_fill_random(void* data, size_t length) {
    auto* bytes = static_cast<uint8_t*>(data);
    for (size_t i = 0; i < length; ++i) bytes[i] = fillByteAt(fillBytes + i);
    ++fillCount;
    fillBytes += length;
    if (afterFill) afterFill();
}
