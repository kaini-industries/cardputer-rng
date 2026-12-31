// Appended to main.cpp in each disposable copy, after applicationSetup and applicationLoop.
#include <algorithm>
#include <esp_heap_caps.h>

namespace Bench {
enum class Step {
    Boot, Sources, Warm, Active, Space, Settle, Still,
    FirstEnter, FirstDraws, Cancel, Release, Enter, Generate, Exit, Done
};
Step step = Step::Boot;
constexpr unsigned ACTIVE = 240, STILL = 65;
uint32_t frames[ACTIVE], sky[ACTIVE];
unsigned draws, cancelled, exports, activeCount, stillCount, stillTransfers, skyCount, warmup;
uint32_t started, pressed, visible, startupUs, sourcesUs, cancelUs, generateUs, activeUs, skyTotal;
bool touched, unexpectedTransfer;
const char* failure;

bool blockOutput() {
    ++exports;
    return true;
}

// Keep the TCA8418 and its ISR alive. Substitute one decoded key state only
// after M5Cardputer.update() has serviced the real keyboard on this frame.
unsigned inject() {
    auto& keyboard = M5Cardputer.Keyboard;
    if (keyboard.isPressed() || M5Cardputer.BtnA.isPressed()) touched = true;
    auto& keys = keyboard.keysState();
    keys.reset();
    uint8_t hid;
    char character = 0;
    switch (step) {
        case Step::Sources: hid = 0x08; character = 'e'; break;
        case Step::Space: hid = 0x2c; character = ' '; break;
        case Step::FirstEnter:
        case Step::Enter: hid = 0x28; break;
        case Step::Cancel:
        case Step::Exit: hid = 0x35; character = 0x60; break;
        default: return 0;
    }
    pressed = micros();
    keys.hid_keys.push_back(hid);
    if (character) keys.word.push_back(character);
    keys.enter = hid == 0x28;
    keys.space = hid == 0x2c;
    return 1;
}

void transfer(int x, int y, int w, int h, uint32_t begin, uint32_t end) {
    visible = end;
    if (step == Step::Still) ++stillTransfers;
    if (step != Step::Active) return;
    if (x != 0 || y != 20 || w != 240 || h != 56 || skyCount >= ACTIVE) {
        unexpectedTransfer = true;
        return;
    }
    sky[skyCount++] = end - begin;
    skyTotal += end - begin;
}

void finish(const char* error) {
    failure = error;
    step = Step::Done;
    if (running && error) stopWithError("ADV benchmark failed");
}

uint32_t percentile(const uint32_t* sorted, unsigned count, unsigned p) {
    return sorted[(count * p + 99) / 100 - 1];
}

void report() {
    static bool sent = false;
    if (sent || !Serial) return;
    sent = true;
    constexpr auto caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    unsigned freeHeap = heap_caps_get_free_size(caps);
    unsigned minHeap = heap_caps_get_minimum_free_size(caps);
    unsigned largest = heap_caps_get_largest_free_block(caps);
    Serial.print("{\"schema\":\"ADV-BENCH-v1\",\"image\":\"" BENCH_IMAGE "\",");
    if (failure) {
        Serial.printf("\"ok\":false,\"error\":\"%s\"}\n", failure);
        return;
    }
    std::sort(frames, frames + activeCount);
    std::sort(sky, sky + skyCount);
    Serial.print("\"source_sha256\":\"" BENCH_SOURCE "\",\"ok\":true,");
    Serial.printf("\"startup_us\":%u,\"sources_us\":%u,\"cancel_us\":%u,\"generate_us\":%u,",
                  startupUs, sourcesUs, cancelUs, generateUs);
    Serial.printf("\"active_frames\":%u,\"active_us\":%u,\"frame_p50_us\":%u,\"frame_p95_us\":%u,",
                  activeCount, activeUs, percentile(frames, activeCount, 50), percentile(frames, activeCount, 95));
    Serial.printf("\"sky_transfers\":%u,\"sky_total_us\":%u,\"sky_p50_us\":%u,\"sky_p95_us\":%u,",
                  skyCount, skyTotal, percentile(sky, skyCount, 50), percentile(sky, skyCount, 95));
    Serial.printf("\"still_frames\":%u,\"still_transfers\":%u,\"free_heap_bytes\":%u,"
                  "\"min_heap_bytes\":%u,\"largest_block_bytes\":%u,",
                  stillCount, stillTransfers, freeHeap, minHeap, largest);
    Serial.printf("\"cancel_draws\":%u,\"result_draws\":%u,\"exports\":%u}\n", cancelled, draws, exports);
}

void advance(uint32_t elapsed) {
    if (!running || !btStarted() || !M5.Imu.isEnabled()) return finish("hardware");
    if (touched || exports) return finish("unexpected input or output");
    if (micros() - started > 30000000) return finish("timeout");
    auto* scene = CardGFX::scenes().active();
    switch (step) {
        case Step::Boot:
            if (scene == &bootScene) break;
            if (scene != &menuScene || !visible) return finish("menu");
            startupUs = visible - started;
            step = Step::Sources;
            break;
        case Step::Sources:
            if (scene != &sourcesScene || !visible) return finish("sources");
            sourcesUs = visible - pressed;
            step = Step::Warm;
            break;
        case Step::Warm:
        case Step::Settle:
            if (++warmup == 45) {
                warmup = 0;
                step = step == Step::Warm ? Step::Active : Step::Still;
            }
            break;
        case Step::Active:
            if (scene != &sourcesScene || !sourcesScene.benchLive(false)) return finish("active IMU");
            if (unexpectedTransfer) return finish("unexpected sky region");
            frames[activeCount++] = elapsed;
            activeUs += elapsed;
            if (activeCount == ACTIVE) {
                if (!skyCount) return finish("no sky transfers");
                step = Step::Space;
            }
            break;
        case Step::Space:
            step = Step::Settle;
            break;
        case Step::Still:
            if (scene != &sourcesScene || !sourcesScene.benchLive(true)) return finish("still IMU");
            if (++stillCount == STILL) step = Step::FirstEnter;
            break;
        case Step::FirstEnter:
        case Step::Enter:
            if (scene != &rngScene || draws) return finish("unexpected draw");
            step = step == Step::FirstEnter ? Step::FirstDraws : Step::Generate;
            break;
        case Step::FirstDraws:
            if (draws == 7) step = Step::Cancel;
            break;
        case Step::Cancel:
            if (scene != &menuScene || !visible || !rngScene.benchIdle() || draws != 7)
                return finish("cancellation");
            cancelled = draws;
            draws = 0;
            cancelUs = visible - pressed;
            step = Step::Release;
            break;
        case Step::Release:
            step = Step::Enter;
            break;
        case Step::Generate:
            if (draws < 8) break;
            if (draws != 8 || scene != &rngScene || !rngScene.benchReady() || !visible)
                return finish("generation");
            generateUs = visible - pressed;
            step = Step::Exit;
            break;
        case Step::Exit:
            if (scene != &menuScene || !visible || !rngScene.benchIdle()) return finish("clear");
            finish(nullptr);
            break;
        case Step::Done: break;
    }
}
} // namespace Bench

void setup() {
    Bench::started = micros();
    applicationSetup();
    if (!running || M5.getBoard() != m5::board_t::board_M5CardputerADV
            || !btStarted() || !M5.Imu.isEnabled())
        Bench::finish("ADV with active controller and IMU required");
}

void loop() {
    if (Bench::step == Bench::Step::Done) {
        Bench::report();
        delay(100);
        return;
    }
    Bench::visible = 0;
    const auto begin = micros();
    applicationLoop();
    Bench::advance(micros() - begin);
}
