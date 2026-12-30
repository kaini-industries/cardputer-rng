#pragma once

#include <M5Cardputer.h>
#include <Crypto.h>
#include <SHA256.h>
#include <esp32-hal-bt.h>
#include <esp_random.h>
#include <cstdio>
#include <cstring>
#include "imu_report.h"

// Generate one block per frame so Back can cancel before the last block.
// Never expose a partial result or continue if the RF source is unavailable.
class KeySession {
public:
    static constexpr size_t SIZE = 256;
    static constexpr size_t BLOCK_SIZE = 32;
    static_assert(SIZE % BLOCK_SIZE == 0);
    static_assert(BLOCK_SIZE == SHA256::HASH_SIZE);
    enum class State { Idle, Generating, Ready, Unavailable };

    KeySession() = default;
    KeySession(const KeySession&) = delete;
    KeySession& operator=(const KeySession&) = delete;
    ~KeySession() { clear(); }

    // Run in every scene, as in the original ADV app. The driver reports
    // accelerometer and gyro updates independently. Never reuse a stale axis.
    ImuReport pollImu() {
        if (!M5.Imu.isEnabled()) return {};
        using IMU = m5::IMU_Class;
        const uint8_t mask = M5.Imu.update() & (IMU::sensor_mask_accel | IMU::sensor_mask_gyro);
        const ImuReport report{true, bool(mask & IMU::sensor_mask_accel), bool(mask & IMU::sensor_mask_gyro)};
        if (!mask) return report;
        const auto& sample = M5.Imu.getImuData();
        motion.update(&mask, sizeof(mask));
        auto add = [this](const auto& axes) {
            motion.update(&axes.x, sizeof(axes.x));
            motion.update(&axes.y, sizeof(axes.y));
            motion.update(&axes.z, sizeof(axes.z));
        };
        if (report.accel) add(sample.accel);
        if (report.gyro) add(sample.gyro);
        pendingMotion = true;
        return report;
    }

    void start() {
        if (!btStarted()) return unavailable();
        // Include any fresh motion accumulated since the last block, even
        // while on the menu. Never carry over bytes from the previous result.
        wipeResult();
        state = State::Generating;
    }

    void clear() {
        wipeResult();
        motion.clear();
        pendingMotion = false;
        state = State::Idle;
    }

    State status() const { return state; }
    const uint8_t* data() const { return state == State::Ready ? bytes : nullptr; }
    const uint8_t* digestPrefix() const { return fingerprint; }
    using Id = char[9];
    void formatId(Id& text) const {
        snprintf(text, sizeof(text), "%02X%02X%02X%02X",
                 fingerprint[0], fingerprint[1], fingerprint[2], fingerprint[3]);
    }
    size_t completedBlocks() const { return filled / BLOCK_SIZE; }
    bool usedImu() const { return mixedMotion; }

    void tick() {
        if (state != State::Generating) return;
        if (!btStarted()) return unavailable();

        auto* block = bytes + filled;
        esp_fill_random(block, BLOCK_SIZE);
        if (pendingMotion) {
            // Motion is supplemental. Every block still requires its own
            // full hardware draw, which keys the library's HMAC-SHA256.
            uint8_t digest[SHA256::HASH_SIZE];
            uint8_t result[BLOCK_SIZE];
            motion.finalize(digest, sizeof(digest));
            motion.clear();
            hmac<SHA256>(result, sizeof(result), block, BLOCK_SIZE, digest, sizeof(digest));
            memcpy(block, result, sizeof(result));
            clean(result);
            clean(digest);
            pendingMotion = false;
            mixedMotion = true;
        }
        if (!btStarted()) return unavailable();
        filled += BLOCK_SIZE;
        if (filled != SIZE) return;

        SHA256 hash;
        hash.update(bytes, SIZE);
        hash.finalize(fingerprint, sizeof(fingerprint));
        if (!btStarted()) return unavailable();
        state = State::Ready;
    }

private:
    void wipeResult() {
        clean(bytes);
        clean(fingerprint);
        filled = 0;
        mixedMotion = false;
    }

    void unavailable() {
        clear();
        state = State::Unavailable;
    }

    uint8_t bytes[SIZE]{};
    uint8_t fingerprint[4]{};
    SHA256 motion;
    bool pendingMotion = false;
    bool mixedMotion = false;
    size_t filled = 0;
    State state = State::Idle;
};
