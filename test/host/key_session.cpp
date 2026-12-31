// Shared key pipeline with deterministic hardware draws and optional IMU reports.
#include "key_session.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>

namespace {
using State = KeySession::State;
using Block = std::array<uint8_t, KeySession::BLOCK_SIZE>;
constexpr int accel = m5::IMU_Class::sensor_mask_accel;
constexpr int gyro = m5::IMU_Class::sensor_mask_gyro;
constexpr m5::imu_data_t axes{{1, 2, 3}, {4, 5, 6}};

void finish(KeySession& session) {
    for (size_t i = 0; i < 8; ++i) {
        assert(session.status() == State::Generating && !session.data());
        assert(session.completedBlocks() == i);
        const auto previous = fillBytes;
        session.tick();
        assert(fillBytes == previous + 32);
    }
    assert(session.status() == State::Ready && session.completedBlocks() == 8);
    assert(session.data());
    const auto fills = fillCount;
    session.tick();
    assert(fillCount == fills);
}

void checkWiped(KeySession& session, const uint8_t* storage) {
    assert(!session.data() && !session.completedBlocks() && !session.usedImu());
    assert(std::all_of(storage, storage + 256, [](uint8_t b) { return b == 0; }));
    for (int i = 0; i < 4; ++i) assert(session.digestPrefix()[i] == 0);
}

void testStandalone() {
    KeySession session;
    session.tick();
    assert(session.status() == State::Idle && !fillCount);
    session.start();
    assert(session.status() == State::Unavailable && !fillCount);
    radioRunning = true;
    M5.Imu.enabled = false;
    M5.Imu.mask = accel | gyro;
    const auto report = session.pollImu();
    assert(!report.enabled && !report.accel && !report.gyro);
    assert(!M5.Imu.updates && !M5.Imu.reads);
    session.start();
    finish(session);
    const auto* raw = session.data();
    for (size_t i = 0; i < 256; ++i) assert(raw[i] == i);
    // Independent SHA-256 prefix for the 00..ff fixture.
    const uint8_t prefix[] = {0x40, 0xaf, 0xf2, 0xe9};
    assert(std::equal(prefix, prefix + 4, session.digestPrefix()));
    assert(!session.usedImu() && fillCount == 8);
    session.start();
    checkWiped(session, raw);
    finish(session);
    for (size_t i = 0; i < 256; ++i) assert(session.data()[i] == fillByteAt(i + 256));
    session.clear();
    checkWiped(session, raw);
}

Block withMotion(int mask, m5::imu_data_t sample) {
    // Hold the hardware fixture constant to isolate the reported axes.
    fillCount = fillBytes = 0;
    M5.Imu = {};
    M5.Imu.data = sample;
    M5.Imu.mask = mask;
    KeySession session;
    const auto report = session.pollImu(); // A menu report goes into the first block.
    assert(report.enabled && report.accel == bool(mask & accel) && report.gyro == bool(mask & gyro));
    const bool fresh = mask & (accel | gyro);
    assert(M5.Imu.updates == 1 && M5.Imu.reads == unsigned(fresh));
    M5.Imu.mask = 0;
    session.start();
    session.pollImu();
    finish(session);
    assert(session.usedImu() == fresh && fillCount == 8 && fillBytes == 256);
    Block first;
    std::copy_n(session.data(), first.size(), first.begin());
    // The report cannot be counted twice or combined with a later block.
    for (size_t i = first.size(); i < 256; ++i) assert(session.data()[i] == i);
    if (!fresh) for (size_t i = 0; i < first.size(); ++i) assert(first[i] == i);
    session.start();
    finish(session);
    assert(!session.usedImu());
    return first;
}

void testMotion() {
    assert(withMotion(0, axes) == withMotion(4, axes)); // Ignore unrelated sensor flags.
    const auto onlyAccel = withMotion(accel, axes);
    const auto onlyGyro = withMotion(gyro, axes);
    // Python hmac.digest(bytes(range(32)), sha256(pack("<B6f", 3, 1,2,3,4,5,6)).digest(), "sha256")
    constexpr Block expected = {
        0xa9, 0x0d, 0x6d, 0x1b, 0x1f, 0x68, 0xc5, 0xc0, 0x88, 0x65, 0x82, 0x17, 0x30, 0xaa, 0x24, 0xb7,
        0x03, 0x82, 0x1a, 0x7c, 0x11, 0x1f, 0xdf, 0xb0, 0xf7, 0xb9, 0x62, 0x5c, 0xd7, 0x38, 0xc6, 0x85
    };
    assert(withMotion(accel | gyro, axes) == expected);
    for (int i = 0; i < 6; ++i) {
        auto changed = axes;
        float* values[] = {&changed.accel.x, &changed.accel.y, &changed.accel.z,
                           &changed.gyro.x, &changed.gyro.y, &changed.gyro.z};
        *values[i] += 1;
        assert((withMotion(accel, changed) != onlyAccel) == (i < 3));
        assert((withMotion(gyro, changed) != onlyGyro) == (i >= 3));
    }
    assert(withMotion(accel | gyro, {}) != withMotion(0, {})); // Stationary is fine.
}

void testInterruptions() {
    KeySession session;
    session.start();
    finish(session);
    const auto* storage = session.data();
    M5.Imu.mask = gyro;
    for (bool motion : {false, true}) {
        M5.Imu.enabled = motion;
        for (int stop = 0; stop < 8; ++stop) {
            for (bool beforeDraw : {true, false}) {
                session.start();
                for (int i = 0; i < stop; ++i) session.tick();
                session.pollImu();
                const auto before = fillCount;
                if (beforeDraw) radioRunning = false;
                else afterFill = [] { radioRunning = false; };
                session.tick();
                afterFill = nullptr;
                assert(fillCount == before + !beforeDraw);
                assert(session.status() == State::Unavailable);
                checkWiped(session, storage);
                radioRunning = true;
                session.tick();
                assert(session.status() == State::Unavailable);
            }
        }
    }
    session.start();
    session.pollImu();
    session.tick();
    assert(session.usedImu());
    session.pollImu();
    session.clear(); // Cancel with both partial bytes and a pending sensor report.
    checkWiped(session, storage);
    session.start();
    finish(session);
    assert(!session.usedImu());
}
} // namespace

int main() {
    testStandalone();
    testMotion();
    testInterruptions();
    std::puts("On-board RNG and IMU checks passed");
}
