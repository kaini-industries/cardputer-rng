// Exercise the actual setup, loop and scenes with simulated hardware.
#include "main.cpp"
#include <esp_random.h>
#include <tusb.h>
#include <device/dcd.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <string>
#include <vector>

namespace {
using Panel = std::array<uint16_t, SCREEN_W * SCREEN_H>;
Panel panel{};
bool panelAvailable = true;
unsigned transfers = 0;
Rect lastTransfer;

void frames(int count) {
    while (count--) loop();
}

void press(char key) {
    auto& keys = M5Cardputer.Keyboard.state;
    if (key == '\n') keys.hid_keys = {0x28};
    else keys.word = {key};
    loop();
    keys = {};
    loop();
}

void cancel() {
    M5Cardputer.BtnA.pressed = true;
    loop();
    M5Cardputer.BtnA.pressed = false;
    loop();
}

void boot(bool original = false) {
    auto& message = M5Cardputer.Display.message;
    panelAvailable = false;
    setup();
    assert(!running && message == "Display init failed");
    panelAvailable = true;
    M5.type = m5::board_t::board_unknown;
    setup();
    assert(!running && message == "M5 Cardputer required" && !radioRunning);
    M5.type = original ? m5::board_t::board_M5Cardputer : m5::board_t::board_M5CardputerADV;
    M5.Imu.enabled = !original;
    radioCanStart = false;
    setup();
    loop();
    assert(!running && message == "RNG radio unavailable" && hardwareReads == 0);
    assert(!fillCount);
    radioCanStart = true;
    clockMs = UINT32_MAX - BootScene::DURATION_MS / 2; // Wrap during the rain.
    setup();
    assert(running && radioRunning && scenes().active() == &bootScene);

    // Each tick samples the clock before its frame delay. The first tick at
    // or past the deadline must replace the intro, leaving just the menu.
    constexpr auto rainFrames = (BootScene::DURATION_MS + FRAME_TIME_MS - 1) / FRAME_TIME_MS;
    frames(rainFrames / 2);
    assert(scenes().active() == &bootScene);
    const auto rain = panel;
    frames(rainFrames - rainFrames / 2);
    assert(scenes().active() == &bootScene);
    // Only the rain is drawn above the logo. The progress bar alone
    // must not satisfy the motion check.
    assert(!std::equal(rain.begin(), rain.begin() + 35 * SCREEN_W, panel.begin()));
    loop();
    assert(scenes().active() == &menuScene && scenes().depth() == 1 && panel != rain);
    assert(M5.Imu.updates == (original ? 0 : rainFrames + 1) && !M5.Imu.reads);
    assert(!hardwareReads && !fillCount && Serial.sent.empty() && Serial1.sent.empty());
}

void checkTitle(const char* title, const char* pages) {
    Canvas expected;
    assert(expected.create(SCREEN_W, UI::BAR));
    UI::Header header;
    header.setCenter(title);
    header.setRight(pages);
    header.onDraw(expected, theme());
    // Only the fingerprint on the left varies with the generated data.
    for (int row = 0; row < UI::BAR; ++row)
        assert(std::equal(expected.row(row) + 60, expected.row(row) + SCREEN_W,
                          panel.begin() + row * SCREEN_W + 60));
}

void checkHint(const char* text) {
    Canvas expected;
    assert(expected.create(SCREEN_W, UI::BAR));
    const int width = expected.textWidth(text);
    assert(width <= SCREEN_W);
    UI::Hint hint;
    hint.setText(text);
    hint.onDraw(expected, theme());
    for (int row = 0; row < UI::BAR; ++row)
        assert(std::equal(expected.row(row), expected.row(row) + SCREEN_W,
                          panel.begin() + (UI::FOOT + row) * SCREEN_W));
}

void generateKey() {
    const auto previous = fillCount;
    const auto bytes = fillBytes;
    press('\n');
    // The press enters the scene, then the release frame supplies block one.
    assert(scenes().active() == &rngScene && scenes().depth() == 2 && fillCount == previous + 1);
    frames(7);
    assert(fillCount == previous + 8 && fillBytes == bytes + KeySession::SIZE);
    assert(Serial.sent.empty());
}

constexpr int accel = m5::IMU_Class::sensor_mask_accel;
constexpr int gyro = m5::IMU_Class::sensor_mask_gyro;
constexpr int both = accel | gyro;

// Check rendered glyphs without depending on the scenery behind them.
void checkText(int x, int y, const char* text, uint16_t ink) {
    Canvas label;
    assert(label.create(label.textWidth(text), FONT_CHAR_H));
    label.fill(0);
    label.drawText(0, 0, text, ink);
    for (int row = 0; row < label.height(); ++row)
        for (int col = 0; col < label.width(); ++col)
            assert((panel[(y + row) * SCREEN_W + x + col] == ink) ==
                   (label.getPixel(col, row) == ink));
}

void checkActivity(int active) {
    for (int axis : {accel, gyro}) {
        const bool live = active & axis;
        const auto color = axis == accel ? theme().accent : theme().success;
        const int x = axis == accel ? 16 : 199;
        if (!M5.Imu.enabled) checkText(x + 3, 31, "OFF", theme().fgSecondary);
        else checkText(x, 31, live ? "LIVE" : "IDLE", live ? color : theme().fgSecondary);
    }
}

// Only count normal watch frames here. Navigation can repaint the full panel.
unsigned watch(int count, int mask = 0) {
    const auto start = transfers;
    M5.Imu.mask = mask;
    while (count--) {
        const auto updates = M5.Imu.updates, reads = M5.Imu.reads;
        const auto before = transfers;
        const auto time = millis();
        loop();
        assert(millis() - time == FRAME_TIME_MS);
        assert(M5.Imu.updates == updates + M5.Imu.enabled);
        assert(M5.Imu.reads == reads + (M5.Imu.enabled && (mask & both)));
        if (transfers != before) {
            assert(transfers == before + 1);
            assert(lastTransfer.x == 0 && lastTransfer.y == 20 &&
                   lastTransfer.w == 240 && lastTransfer.h == 56);
        }
    }
    M5.Imu.mask = 0;
    return transfers - start;
}

void checkSun(const Panel& idle, int mask, bool echo = false) {
    int stripes = 0;
    for (int y = 24; y <= 74; y += 5) {
        const auto* stripe = panel.data() + y * SCREEN_W;
        const auto* background = idle.data() + y * SCREEN_W;
        const int lit = (stripe[117] != background[117] ? accel : 0) |
                        (stripe[121] != background[121] ? gyro : 0);
        if (lit) {
            assert(lit == mask);
            if (lit & accel) assert((stripe[117] == theme().accent) == !echo);
            if (lit & gyro) assert((stripe[121] == theme().success) == !echo);
            ++stripes;
        }
        for (int x : {119, 120})
            assert((stripe[x] == theme().fgPrimary) == (lit == both && !echo));
    }
    assert(stripes == (mask != 0));
}

void testSources() {
    const auto menu = panel;
    checkHint("[; .] Move  [ENT] Select  [E] Sources");
    auto& keys = M5Cardputer.Keyboard.state;
    keys.word = {'e'};
    press('\n'); // Simultaneous E and Enter must not trigger either action.
    assert(scenes().active() == &menuScene && panel == menu);
    keys.hid_keys = {0x29}; // Back and E in one scan.
    press('e');
    assert(scenes().active() == &menuScene && panel == menu);
    press('E');
    assert(scenes().active() == &sourcesScene && scenes().depth() == 2);
    checkTitle("ENTROPY SOURCES", "");
    checkHint("[ENT] Generate  [SPC] Still  [`] Menu");
    checkText(19, 20, "ACCEL", theme().fgPrimary);
    checkText(205, 20, "GYRO", theme().fgPrimary);
    checkText(12, 110, "IMU reports  /  Key bytes on request", theme().fgSecondary);
    checkActivity(0);
    const auto idle = panel;
    keys.word = {'E'};
    press('\n');
    assert(scenes().active() == &sourcesScene && panel == idle);
    keys.word = {'e', '`'};
    press('\n');
    assert(scenes().active() == &menuScene && panel == menu);

    // Split the paired report across polls. The four masks exercise independent
    // arrivals, the white join, two fading echoes and six empty intervals.
    for (int mask : {0, accel, gyro, both}) {
        press('e'); // Samples t=0 and t=33 ms.
        watch(1, mask & accel);
        watch(1, mask & gyro);
        watch(3, 4); // Unrelated sensor flags through t=198 ms.
        assert(panel == idle);
        watch(6); // In flight at t=396 ms.
        checkActivity(mask);
        checkSun(idle, 0);
        const auto flying = panel;
        watch(6);
        assert((panel != flying) == (mask != 0));
        watch(9); // At the sun at t=891 ms.
        checkSun(idle, mask);
        for (int echo = 0; echo < 2; ++echo) {
            const auto previous = panel;
            watch(6);
            checkActivity(mask);
            checkSun(idle, mask, true);
            assert((panel != previous) == (mask != 0));
        }
        watch(6);
        assert(panel == idle && watch(30) == 0);
        cancel();
    }

    // Identical flags and timing must produce identical pixels on every frame.
    auto stream = [](m5::imu_data_t sample) {
        M5.Imu.data = sample;
        press('e');
        watch(10, both);
        std::vector<Panel> replay(60);
        const auto start = transfers;
        for (auto& frame : replay) {
            watch(1, both);
            frame = panel;
        }
        assert(transfers - start >= 28 && transfers - start <= 31);
        cancel();
        return replay;
    };
    const auto stationary = stream({});
    clockMs = UINT32_MAX - 1000; // Wrap during the second animation.
    const auto moving = stream({{1, 2, 3}, {-10, 20, -30}});
    assert(stationary == moving);

    press('e');
    assert(panel == idle);
    watch(30, both);
    checkActivity(both);
    // The pinned IMU driver stays enabled on a failed burst. No fresh
    // reports for longer than six windows must decay to IDLE.
    watch(48, 0);
    checkActivity(0);
    assert(panel == idle && M5.Imu.enabled);
    watch(30, both);
    checkActivity(both);
    M5.Imu.enabled = false;
    watch(1, both);
    checkActivity(0);
    checkSun(idle, 0);
    assert(watch(30, both) == 0);
    M5.Imu.enabled = true;
    watch(1);
    assert(panel == idle);

    press(' ');
    checkHint("[ENT] Generate [SPC] Animate [`] Menu");
    watch(10, accel);
    checkActivity(accel);
    assert(watch(60, accel) == 0);
    checkSun(idle, 0);
    watch(10, gyro);
    checkActivity(both);
    watch(40, gyro);
    checkActivity(gyro);
    assert(watch(60, gyro) == 0);
    watch(50);
    checkActivity(0);
    assert(watch(30) == 0);
    press('u');
    press('p');
    press('y');
    assert(!hardwareReads && !fillCount && !fillBytes);
    assert(Serial.sent.empty() && !Serial.flushes && Serial1.sent.empty() && !Serial1);
    cancel();
    press('e');
    assert(panel == idle); // Re-entry restores animation, even after Still.
    cancel();
}

void testOriginalSources() {
    const auto menu = panel;
    press('e');
    assert(scenes().active() == &sourcesScene);
    checkTitle("ENTROPY SOURCES", "");
    checkHint("[SPC] Details [ENT] Generate [`] Menu");
    checkText(9, 41, "HARDWARE RNG", theme().fgPrimary);
    checkText(21, 53, "ESP32-S3", theme().accent);
    checkText(168, 41, "BLUETOOTH", theme().fgPrimary);
    checkText(174, 53, "ENABLED", theme().accent);
    checkText(18, 110, "No motion sensor  /  256 B per key", theme().fgSecondary);
    const auto start = panel;
    const auto pushes = watch(32, both);
    assert(pushes >= 12 && pushes <= 16 && panel != start);
    const auto skyline = panel;
    assert(watch(65, both) == 0);
    press(' ');
    checkHint("[SPC] Skyline [ENT] Generate [`] Menu");
    checkText(108, 20, "ESP32-S3 hardware RNG", theme().fgPrimary);
    checkText(132, 34, "Bluetooth enabled", theme().accent);
    checkText(96, 48, "No sensor on this model", theme().fgPrimary);
    checkText(138, 62, "256 B (8 x 32 B)", theme().fgPrimary);
    checkText(27, 110, "Key bytes drawn only on request", theme().fgSecondary);
    const auto details = panel;
    assert(panel != skyline && watch(65, both) == 0);
    press(' ');
    assert(panel == skyline && watch(32) == 0);
    press(' ');
    for (char key : {'u', 'p', 'y'}) press(key);
    press('`');
    assert(panel == menu && !hardwareReads && !fillCount);
    assert(!M5.Imu.reads && !M5.Imu.updates && Serial.sent.empty() && Serial1.sent.empty());
    clockMs = UINT32_MAX - 300; // Wrap partway through the sunrise.
    press('e');
    assert(panel == start && watch(32) == pushes && panel == skyline);
    cancel();
    press('e');
    press(' '); // Stop mid-rise, with no latent repaint on either view.
    assert(panel == details && watch(32) == 0);
    press(' ');
    assert(panel == skyline && watch(32) == 0);
    cancel();
    M5Cardputer.Keyboard.state.shift = true;
    press('E');
    assert(panel == skyline && watch(32) == 0);
    cancel();
    assert(panel == menu && !hardwareReads && !fillCount);
    assert(!M5.Imu.reads && !M5.Imu.updates && Serial.sent.empty() && Serial1.sent.empty());
}

void testSourcesGeneration() {
    const auto menu = panel;
    const auto before = fillCount;
    press('e');
    press('\n');
    checkHint("[`] Cancel");
    frames(6);
    assert(scenes().active() == &rngScene && scenes().depth() == 2 && fillCount == before + 7);
    cancel(); // Back on tick eight must go straight to the menu.
    assert(fillCount == before + 7 && panel == menu && scenes().depth() == 1);

    if (M5.type == m5::board_t::board_M5Cardputer) {
        for (int choice = 0; choice < 3; ++choice) {
            menuScene.menuList.setSelected(choice);
            loop();
            const auto selected = panel;
            press('e');
            press(' ');
            press('`');
            assert(panel == selected);
            press('e');
            if (choice) press(' ');
            generateKey();
            checkTitle("OTP", "[,/] 1/2");
            cancel();
            assert(scenes().active() == &menuScene && panel == selected);
        }
        return;
    }

    // Replay the same hardware bytes and IMU sample on the menu and in Still.
    // The sample must survive leaving Sources and disabling the sensor.
    const auto offset = fillBytes;
    M5.Imu.data = {{1, 2, 3}, {4, 5, 6}};
    M5.Imu.mask = both;
    loop();
    M5.Imu.mask = 0;
    generateKey();
    checkTitle("OTP +IMU", "[,/] 1/2");
    press(' ');
    press(' '); // Compare all 256 bytes across both hex pages.
    checkTitle("HEX +IMU", "[,/] 1/2");
    const auto first = panel;
    press('/');
    const auto second = panel;
    cancel();

    fillBytes = offset;
    for (int choice = 0; choice < 3; ++choice) {
        if (choice) press('.');
        const auto selected = panel;
        press('e');
        press(' ');
        if (!choice) watch(1, both);
        press('`');
        assert(scenes().active() == &menuScene && panel == selected);
    }
    const auto diceMenu = panel;
    M5.Imu.enabled = false;
    press('e');
    checkActivity(0);
    generateKey();
    checkTitle("OTP +IMU", "[,/] 1/2");
    press(' ');
    press(' ');
    assert(panel == first); // Includes fingerprint and +IMU.
    press('/');
    assert(panel == second);
    cancel();
    assert(scenes().active() == &menuScene && panel == diceMenu && scenes().depth() == 1);
    M5.Imu.enabled = true;
}

// With IMU disabled, the fixture supplies a known byte stream. Compare
// every pixel of the data area, including the last row and unused space.
void checkKeyRows(DisplayMode mode, size_t page = 0) {
    uint8_t data[KeySession::SIZE];
    for (size_t i = 0; i < sizeof(data); ++i)
        data[i] = fillByteAt(fillBytes - sizeof(data) + i);
    KeyView current(data, sizeof(data), mode);
    Canvas expected;
    assert(expected.create(SCREEN_W, UI::BODY));
    expected.fill(theme().bgPrimary);
    for (size_t i = 0; i < KeyView::ROWS; ++i) {
        KeyView::Row row;
        if (!current.row(page * KeyView::ROWS + i, row)) break;
        assert(expected.textWidth(row) <= SCREEN_W - 12 && 3 + i * 8 + 7 <= UI::BODY);
        expected.drawText(6, 3 + i * 8, row, i % 2 ? theme().fgPrimary : theme().accent);
    }
    for (int row = 0; row < UI::BODY; ++row)
        assert(std::equal(expected.row(row), expected.row(row) + SCREEN_W,
                          panel.begin() + (UI::BAR + row) * SCREEN_W));
}

void checkExportedHex(const std::string& output) {
    const std::string heading = "--- KEY (raw hex) ---\n";
    const auto hex = output.find(heading);
    assert(hex != std::string::npos);
    const auto offset = hex + heading.size();
    assert(output.size() - offset == 8 * 65);
    for (size_t row = offset; row < output.size(); row += 65) {
        assert(output.find_first_not_of("0123456789ABCDEF", row) == row + 64);
        assert(output[row + 64] == '\n');
    }
}

void testUsbConsent() {
    auto& keys = M5Cardputer.Keyboard.state;
    const auto firstPage = panel;
    auto expectCancelled = [&] {
        keys = {};
        loop();
        press('y'); // A later Y without a fresh U must also be harmless.
        assert(panel == firstPage && Serial.sent.empty() && !Serial.flushes);
    };

    keys.word = {'u', 'y'};
    loop();
    expectCancelled();
    keys.word = {'u'};
    loop();
    keys.word = {'y'}; // U-up and Y-down in the same frame.
    loop();
    expectCancelled();
    press('u');
    keys.word = {'y', 'z'};
    loop();
    expectCancelled();
    press('u');
    keys.hid_keys = {0x2B};
    loop();
    expectCancelled();
    press('u');
    checkTitle("USB EXPORT", "256 B");
    checkHint("[Y] Send to USB   [N] Cancel");
    // Confirmation replaces the data rows and keeps the fingerprint visible.
    for (int row = 0; row < UI::BAR; ++row) {
        const auto offset = row * SCREEN_W;
        assert(std::equal(panel.begin() + offset, panel.begin() + offset + 54,
                          firstPage.begin() + offset));
    }
    assert(panel[26 * SCREEN_W + 21] == theme().warning);
    press('n');
    expectCancelled();
    press('u');
    press('u');
    expectCancelled();
    press('u');
    keys.word = {'y'};
    frames(3);
    keys.word = {'z'}; // Y-up and another press in the same frame.
    loop();
    expectCancelled();

    using State = Keyboard_Class::KeysState;
    for (auto mod : {&State::fn, &State::opt, &State::ctrl, &State::shift, &State::alt}) {
        keys.*mod = true;
        press('u');
        expectCancelled();
        press('u');
        keys.*mod = true;
        press('y');
        expectCancelled();
        press('u');
        keys.word = {'y'};
        loop();
        keys = {};
        keys.*mod = true; // The modifier appears as Y is released.
        loop();
        expectCancelled();
    }

    press('u');
    delay(10000);
    expectCancelled();
    const uint32_t requestedAt = millis();
    press('u');
    keys.word = {'y'};
    frames(3);
    delay(10000 - uint32_t(millis() - requestedAt));
    expectCancelled(); // Release exactly at the original deadline.
    for (bool holdY : {false, true}) {
        press('u');
        if (holdY) {
            keys.word = {'y'};
            loop();
        }
        Serial.connected = false;
        keys = {};
        loop();
        Serial.connected = true;
        expectCancelled();
    }

    // A reconnect between frames still cancels the original request.
    for (auto event : {DCD_EVENT_BUS_RESET, DCD_EVENT_UNPLUGGED,
                       DCD_EVENT_SETUP_RECEIVED, DCD_EVENT_SUSPEND}) {
        press('u');
        keys.word = {'y'};
        loop();
        tud_event_hook_cb(0, event, true);
        expectCancelled();
    }

    keys.word = {'u'};
    frames(4);
    keys = {};
    loop();
    keys.word = {'y'};
    frames(4);
    assert(Serial.sent.empty() && !Serial.flushes);
    keys = {};
    loop();
}

void testInterface() {
    const auto menu = panel;
    press('\n');
    assert(scenes().active() == &rngScene && fillCount == 1);
    checkHint("[`] Cancel");
    frames(6);
    assert(fillCount == 7);
    cancel(); // A back event on tick eight must prevent the final fill.
    assert(fillCount == 7 && fillBytes == 7 * KeySession::BLOCK_SIZE);
    assert(scenes().active() == &menuScene && panel == menu && Serial.sent.empty());

    generateKey();
    checkTitle("OTP", "[,/] 1/2");
    checkKeyRows(DisplayMode::OTP);
    checkHint("[SPC]View [P]Print [U]USB [ENT]New [`]Up");
    const auto firstPage = panel;
    press('/');
    checkTitle("OTP", "[,/] 2/2");
    checkKeyRows(DisplayMode::OTP, 1);
    assert(panel != firstPage);
    press(',');
    assert(panel == firstPage);
    for (int i = 0; i < 5; ++i) {
        press(' ');
        checkKeyRows(static_cast<DisplayMode>((i + 1) % 5));
        if (i == 3) checkTitle("ALPHANUM", "1/1");
        assert((panel == firstPage) == (i == 4));
    }
    testUsbConsent();
    checkHint("Sending USB...  [N] Stop  [`] Menu");
    assert(Serial.sent.starts_with("--- KEY (OTP) ---\n") && Serial.flushes <= 8);
    assert(Serial.sent.find("--- KEY (raw hex) ---") == std::string::npos);
    frames(20);
    const auto& output = Serial.sent;
    assert(output.starts_with("--- KEY (OTP) ---\n"));
    const auto digit = output.find("--- KEY (normalized digits) ---\n");
    const auto binary = output.find("--- KEY (binary) ---\n");
    const auto hex = output.find("--- KEY (raw hex) ---\n");
    assert(digit < binary && binary < hex && hex < output.size());
    checkExportedHex(output);
    assert(Serial.flushes > 1 && !cdc.count && !cdc.busy && !cdc.detached);
    const std::string complete = output;
    const auto flushes = Serial.flushes;
    Serial.sent.clear();
    press('y');
    press('u');
    Serial.failNextWrite = true;
    press('y');
    assert(Serial.sent.empty() && Serial.flushes == flushes && !Serial.connected);
    Serial.connected = true;
    press('u');
    cdc.onClaim = [] { tud_event_hook_cb(0, DCD_EVENT_BUS_RESET, true); };
    press('y');
    cdc.onClaim = nullptr;
    assert(!cdc.claimed && !cdc.count && Serial.sent.empty() && !cdc.detached);
    press('y');
    assert(Serial.sent.empty());
    press('u');
    press('y');
    frames(20);
    assert(Serial.sent == complete);
    Serial.sent.clear();

    // An interruption mid-line must not join the next heading to old digits.
    Serial.flushes = 0;
    press('u');
    cdc.onPoll = [] {
        if (Serial.flushes == 2) tud_event_hook_cb(0, DCD_EVENT_SETUP_RECEIVED, true);
    };
    press('y');
    cdc.onPoll = nullptr;
    assert(Serial.flushes == 2 && !Serial.sent.empty() && Serial.sent.back() != '\n');
    const auto partial = Serial.sent;
    press('y');
    press('u');
    assert(Serial.sent == partial);
    press('y');
    frames(20);
    assert(Serial.sent == partial + "\n" + complete);
    Serial.sent.clear();

    // N stops an in-progress export before the next batch, preserving the view.
    press('u');
    press('y');
    const auto stopped = Serial.sent;
    assert(!stopped.empty() && stopped.size() < complete.size());
    press('n');
    frames(80);
    assert(panel == firstPage && Serial.sent == stopped);
    press('u');
    press('y');
    frames(20);
    assert(Serial.sent == stopped + (stopped.back() == '\n' ? "" : "\n") + complete);
    Serial.sent.clear();

    // Regenerating from the key screen must immediately replace the old view.
    // U and Y during generation must not authorize sending either result.
    const auto previous = fillCount;
    const auto next = fillBytes;
    M5.Imu.mask = m5::IMU_Class::sensor_mask_accel | m5::IMU_Class::sensor_mask_gyro;
    M5.Imu.data = {{0.1f, -0.2f, 1.0f}, {0.5f, 0.0f, -1.0f}};
    const auto reads = M5.Imu.reads;
    press('\n');
    assert(panel != firstPage && fillCount > previous && fillCount < previous + 8);
    press('u');
    press('y');
    frames(4);
    assert(M5.Imu.enabled ? M5.Imu.reads > reads : M5.Imu.reads == 0);
    M5.Imu.mask = 0;
    assert(fillCount == previous + 8 && fillBytes == next + KeySession::SIZE);
    assert(panel != firstPage && Serial.sent.empty());
    checkTitle(M5.Imu.enabled ? "OTP +IMU" : "OTP", "[,/] 1/2");
    press(' ');
    checkTitle(M5.Imu.enabled ? "DIGITS +IMU" : "DIGITS", "1/1");
    press('u');
    press('y');
    frames(20);
    checkExportedHex(Serial.sent);
    assert(Serial.sent != complete);
    Serial.sent.clear();
    press('u');
    M5Cardputer.Keyboard.state.word = {'y'};
    cancel(); // Simultaneous confirm and exit must never authorize USB.
    M5Cardputer.Keyboard.state = {};
    loop();
    assert(Serial.sent.empty() && panel == menu && scenes().active() == &menuScene);

    // A slow monitor owns the first packet across frames. Input and the IMU
    // must keep running. G0 stops the transfer even as the host becomes ready.
    generateKey();
    press('u');
    const auto before = millis();
    const auto polls = M5.Imu.updates;
    cdc.onPoll = [] { if (!Serial.sent.empty()) cdc.busy = true; };
    press('y');
    frames(2);
    assert(millis() - before == 4 * FRAME_TIME_MS);
    assert(M5.Imu.updates == polls + (M5.Imu.enabled ? 4 : 0));
    assert(Serial.sent == "--- KEY (OTP) ---\n" && !cdc.detached);
    cdc.onPoll = nullptr;
    cdc.busy = false;
    cancel();
    frames(10);
    assert(scenes().active() == &menuScene && panel == menu && !cdc.detached);
    assert(Serial.sent == "--- KEY (OTP) ---\n");
    Serial.sent.clear();

    // A packet still owned by the controller at timeout forces a detach.
    // The scene's transport must stay blocked across a fresh key request.
    M5.Imu.mask = m5::IMU_Class::sensor_mask_gyro;
    loop(); // Include a fresh menu sample even if later updates are empty.
    M5.Imu.mask = 0;
    generateKey();
    checkTitle(M5.Imu.enabled ? "OTP +IMU" : "OTP", "[,/] 1/2");
    press('u');
    cdc.onPoll = [] { if (!Serial.sent.empty()) cdc.busy = true; };
    press('y');
    frames(10);
    assert(cdc.detached && !cdc.count && Serial.sent == "--- KEY (OTP) ---\n");
    cdc = {};
    Serial.sent.clear();
    cancel();
    generateKey();
    checkTitle("OTP", "[,/] 1/2");
    press('u');
    press('y');
    assert(Serial.sent.empty());
    cancel();
}

void testPrint() {
    menuScene.menuList.setSelected(0);
    generateKey();
    const auto original = panel;
    const auto draws = fillCount;
    press('p');
    checkTitle("GROVE PRINT", "TTL 8N1");
    checkHint("[Y] Print  [N] Cancel  [`] Menu");
    const auto options = panel;
    press('2');
    assert(panel != options);
    press('1');
    assert(panel == options);
    press(' ');
    assert(panel != options);
    press('n');
    assert(panel == original);
    press('y');
    press('p');
    delay(30000);
    press('y');
    assert(panel == original && Serial1.sent.empty() && !Serial1);

    // A test slip carries only fixed samples, preserves both copies, and
    // lets the user change the baud rate and try again before committing.
    press('p');
    press('b');
    press('t');
    frames(40);
    assert(!Serial1 && Serial1.baud == 19200);
    assert(Serial1.sent.starts_with("\x1b@GROVE TEST  19200  8N1\n"));
    checkHint("Check test slip  [Y] Print  [N] Cancel");
    Serial1.sent.clear();
    press('2');
    press('y');
    frames(15);
    assert(Serial1 && Serial1.sent.find("00-49  N=") != std::string::npos);
    press('u');
    press('y');
    press('\n');
    press('n');
    const auto partial = Serial1.sent;
    frames(300);
    assert(!Serial1 && Serial1.sent == partial && partial.find("END") == std::string::npos);
    assert(panel == original && Serial.sent.empty() && fillCount == draws);

    // Exactly one matching slip remains. Chords must preserve the result,
    // including the fingerprint, page, selected format and copy budget.
    auto& keys = M5Cardputer.Keyboard.state;
    for (char other : {'p', 'u', ' ', '/', '.', 'n'}) {
        keys.hid_keys = {0x28};
        keys.word = {other};
        frames(20);
        keys.hid_keys.clear();
        frames(4);
        keys = {};
        frames(10);
        assert(panel == original && fillCount == draws && Serial1.sent == partial && Serial.sent.empty());
    }
    keys.hid_keys = {0x28};
    frames(15);
    assert(panel == original && fillCount == draws);
    keys.shift = true;
    loop();
    keys.shift = false;
    loop();
    keys = {};
    frames(10);
    assert(panel == original && fillCount == draws);

    // A fresh prompt cannot change the format or request a second pair.
    for (int i = 0; i < 4; ++i) press(' ');
    checkTitle("ALPHANUM", "1/1");
    press('p');
    const auto locked = panel;
    press(' ');
    press('2');
    assert(panel == locked);
    Serial1.sent.clear();
    press('y');
    frames(300);
    const auto last = Serial1.sent;
    checkTitle("OTP", "[,/] 1/2");
    assert(last.starts_with(partial) && last.find("END ") != std::string::npos);
    assert(last.find("\x1b", 1) == std::string::npos && Serial1.baud == 19200);
    press('p');
    checkHint("Two-copy limit reached. [ENT] New key");
    press('y');
    frames(300);
    assert(!Serial1 && Serial1.sent == last && Serial.sent.empty() && fillCount == draws);

    // Regenerating resets the budget. Back stops the job and clears the key.
    press('\n');
    frames(8);
    for (int i = 0; i < 4; ++i) press(' ');
    Serial1.sent.clear();
    press('p');
    press('y');
    frames(12);
    assert(Serial1 && Serial1.sent.find("1-9 0 A-Z") != std::string::npos);
    press('`');
    const auto stopped = Serial1.sent;
    frames(50);
    assert(scenes().active() == &menuScene && !Serial1 && Serial1.sent == stopped);
    assert(Serial.sent.empty() && fillCount == draws + 8);
    Serial1.sent.clear();
}

void testCoin() {
    const auto initialReads = hardwareReads;
    press('.');
    press('\n');
    frames(10);
    assert(scenes().active() == &coinScene && !coinScene.hasResult);
    checkHint("[SPC] Best of 3  [`] Menu");
    assert(hardwareReads == initialReads && panel[55 * SCREEN_W + 134] == theme().warning);
    const auto invitation = panel;
    const auto reads = hardwareReads;
    const auto fills = fillCount;
    hardwareWords = {2, 3};
    press('\n');
    assert(coinScene.animFrames);
    press('\n'); // Ignore repeat flips during the animation.
    frames(CoinScene::ANIM_TOTAL);
    assert(coinScene.hasResult && coinScene.isHeads && !coinScene.animFrames);
    checkHint("[ENT] Flip  [SPC] Best of 3  [`] Menu");
    assert(hardwareReads == reads + 1 && panel != invitation);
    press('\n');
    frames(CoinScene::ANIM_TOTAL);
    assert(coinScene.hasResult && !coinScene.isHeads && !coinScene.animFrames);
    assert(hardwareReads == reads + 2 && hardwareWords.empty() && fillCount == fills);
    press(' ');
    checkHint("[SPC] Single flip  [`] Menu");
    hardwareWords = {0, 0};
    press('\n');
    frames(CoinScene::ANIM_TOTAL);
    checkHint("[ENT] Flip  [SPC] Single  [`] Menu");
    press('\n');
    frames(CoinScene::ANIM_TOTAL);
    checkHint("[ENT] Rematch  [SPC] Single  [`] Menu");
    assert(coinScene.heads == 2 && coinScene.tails == 0);
    cancel();
    frames(10);
    assert(scenes().active() == &menuScene);
    press('\n');
    frames(10);
    assert(!coinScene.hasResult && panel == invitation && hardwareReads == reads + 4);
    cancel();
    frames(10);
}

void testDiceHints() {
    menuScene.menuList.setSelected(2);
    press('\n');
    frames(10);
    assert(scenes().active() == &diceScene);
    const auto picker = panel;
    checkHint("[; .] Move [ENT] One [2] Pair [`] Menu");
    press('\n');
    frames(DiceScene::ANIM_TOTAL);
    checkHint("[ENT] Reroll  [SPC] or [`] Back");

    auto& keys = M5Cardputer.Keyboard.state;
    for (int tap = 0; tap < 2; ++tap) {
        keys.word = {'`'};
        frames(20);  // Holding the key past repeat delay must not skip a level.
        keys.word.clear();
        loop();
        if (!tap) assert(panel == picker);
    }
    keys = {};
    frames(10);
    assert(scenes().active() == &menuScene);
}

// Each scenario has its own process because radio loss halts the application.
void stopAt(const std::string& stage) {
    if (stage == "sources") {
        press('e');
        press(' ');
        assert(scenes().active() == &sourcesScene);
    } else if (stage.starts_with("coin") || stage.starts_with("dice")) {
        const bool coin = stage.starts_with("coin");
        menuScene.menuList.setSelected(coin ? 1 : 2);
        press('\n');
        frames(10);
        assert(coin ? scenes().active() == &coinScene : scenes().active() == &diceScene);
        if (stage.ends_with("-animation")) {
            press('\n');
            assert(hardwareReads);
        }
    } else {
        generateKey();
        if (stage.starts_with("usb")) {
            press('u');
            checkTitle("USB EXPORT", "256 B");
            if (stage == "usb-stream") {
                press('y');
                assert(!Serial.sent.empty() && Serial.sent.find("raw hex") == std::string::npos);
            }
        } else if (stage.starts_with("printer")) {
            press('p');
            checkTitle("GROVE PRINT", "TTL 8N1");
            if (stage == "printer-stream") {
                press('y');
                frames(12);
                assert(Serial1 && Serial1.sent.find("00-49") != std::string::npos);
            }
        } else assert(stage == "result");
    }
    const auto usb = Serial.sent, printed = Serial1.sent;
    const auto fills = fillCount;
    const auto reads = hardwareReads;
    radioRunning = false;
    press('\n');
    press('y');
    frames(10);
    assert(!running && scenes().empty() && !Serial1);
    assert(M5Cardputer.Display.message == "RNG radio stopped");
    assert(std::all_of(panel.begin(), panel.end(), [](auto b) { return b == 0; }));
    assert(fillCount == fills && hardwareReads == reads);
    assert(Serial.sent == usb && Serial1.sent == printed);
}

void testRadioLoss() {
    menuScene.menuList.setSelected(0);
    const auto previous = fillCount;
    press('\n');
    frames(6);
    assert(scenes().active() == &rngScene && fillCount == previous + 7);
    // Interrupt the last block. No result may survive controller failure.
    afterFill = [] { radioRunning = false; };
    loop();
    afterFill = nullptr;
    loop();
    assert(!radioRunning && fillCount == previous + 8);
    assert(!running && scenes().empty() && Serial.sent.empty());
    assert(M5Cardputer.Display.message == "RNG radio stopped");
    assert(std::all_of(panel.begin(), panel.end(), [](auto b) { return b == 0; }));
}
} // namespace

namespace CardGFX::HAL {
bool init(uint8_t, uint8_t) { return panelAvailable; }
void clear(uint16_t color) { panel.fill(color); }
void pushRegion(int16_t x, int16_t y, uint16_t w, uint16_t h, const uint16_t* data) {
    assert(x >= 0 && y >= 0 && x + w <= SCREEN_W && y + h <= SCREEN_H);
    ++transfers;
    lastTransfer = {x, y, w, h};
    for (int i = 0; i < h; ++i)
        std::copy_n(data + i * w, w, panel.begin() + (y + i) * SCREEN_W + x);
}
}

int main(int argc, char** argv) {
    const bool original = argc > 1 && std::string(argv[1]) == "original";
    boot(original);
    if (argc == 3) {
        stopAt(argv[2]);
        return 0;
    }
    if (original) testOriginalSources();
    else testSources();
    testInterface();
    testSourcesGeneration();
    testPrint();
    testCoin();
    testDiceHints();
    testRadioLoss();
    if (original) assert(!M5.Imu.reads && !M5.Imu.updates);
    std::puts(original ? "Cardputer and v1.1 integration passed" : "ADV integration passed");
    return 0;
}
