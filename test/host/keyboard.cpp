#include "keyboard_fixture.h"
#include <algorithm>
#include <string_view>

namespace {
void testStartup() {
    auto& bus = M5Cardputer.In_I2C;
    auto expectFailure = [] {
        M5Cardputer.Display.message.clear();
        setup();
        assert(!running && !radioRunning && scenes().empty());
        assert(M5Cardputer.Display.message == "Keyboard init failed");
    };

    std::puts("Simulating a missing keyboard (one driver error expected)");
    bus.respond = false;
    expectFailure();
    assert(!keyboardInterrupt);
    bus.respond = true;
    // The driver does not propagate failures in these three writes.
    for (int reg : {TCA8418_REG_KP_GPIO_1, TCA8418_REG_KP_GPIO_2, TCA8418_REG_CFG}) {
        bus.registers[reg] = 0;
        bus.failedWrite = reg;
        expectFailure();
    }
    bus.failedWrite = -1;
    setup();
    assert(running && keyboardInterrupt && !CardGFX::initError());
    loop();
    assert(scenes().active() == &bootScene);

    // A held Enter skips the intro without selecting Generate Key.
    enqueue({enter});
    loop();
    assert(scenes().active() == &menuScene && scenes().depth() == 1);
    for (uint32_t ms = 0; ms < BootScene::DURATION_MS; ms += FRAME_TIME_MS) loop();
    assert(input().isKeyDown(Key::ENTER));
    expectNoSend({-enter});
    assert(scenes().active() == &menuScene && menuScene.menuList.selected() == 0);
    assert(!hardwareReads && !fillCount && Serial1.sent.empty());
}

void testModifierMapping() {
    // Releasing Fn first used to produce a second Down via the period shortcut.
    expectNoSend({fn, period, -fn, -period});
    assert(menuScene.menuList.selected() == 1);
    menuScene.menuList.setSelected(0);
    expectNoSend({period, fn, -fn, -period});
    assert(menuScene.menuList.selected() == 1);
    menuScene.menuList.setSelected(0);

    InputManager keys;
    for (int mod : {shift, ctrl}) {
        enqueue({mod, a, -mod, -a});
        keys.poll();
        assert(!keys.hasEvents());
        keys.poll();
        auto down = keys.nextEvent();
        assert(down.isDown() && down.character == 'A');
        assert(mod == shift ? down.hasShift() : down.hasCtrl());
        keys.poll();
        assert(keys.isOnlyKeyDown('A') && !keys.hasEvents());
        keys.poll();
        auto up = keys.nextEvent();
        assert(up.isUp() && up.key == 'A' && !keys.hasEvents());

        // A held letter stays lowercase if the modifier came later.
        enqueue({a, mod, -mod, -a});
        keys.poll();
        assert(keys.nextEvent().character == 'a');
        keys.poll();
        keys.poll();
        assert(keys.isOnlyKeyDown('a') && !keys.hasEvents());
        keys.poll();
        assert(keys.nextEvent().isUp() && keys.allKeysUp());
    }

    // Printable HID positions still line up with word[] around a control key.
    enqueue({enter, a, shift, u, -enter, -a, -shift, -u});
    constexpr uint8_t expected[] = {Key::ENTER, 'a', Key::NONE, 'U'};
    for (auto type : {EventType::KeyDown, EventType::KeyUp}) {
        for (auto key : expected) {
            keys.poll();
            const auto event = keys.nextEvent();
            assert(key ? event.type == type && event.key == key : event.isNone());
        }
    }
    assert(keys.allKeysUp() && !keys.hasEvents());
}

void testOverlappingReturn() {
    expectNoSend({period, -period, enter, -enter});
    assert(scenes().active() == &coinScene);
    // The ADV delivers Enter one frame after Fn + backtick returns to the menu.
    expectNoSend({fn, backtick, enter, -enter, -backtick, -fn});
    assert(scenes().active() == &menuScene);

    expectNoSend({period, -period, enter, -enter, enter, -enter});
    for (int i = 0; i < DiceScene::ANIM_TOTAL; ++i) loop();
    assert(scenes().active() == &diceScene && diceScene.hasResult && !diceScene.animFrames);
    const auto reads = hardwareReads;
    expectNoSend({space, enter, -enter, -space});
    assert(diceScene.selectingDie && hardwareReads == reads);
    // A fresh press immediately after Space comes up must still work.
    expectNoSend({enter, -enter});
    assert(diceScene.hasResult && !diceScene.selectingDie);

    M5Cardputer.BtnA.pressed = true;
    loop();
    expectNoSend({enter, -enter});
    assert(diceScene.selectingDie);
    M5Cardputer.BtnA.pressed = false;
    loop();
    expectNoSend({fn, backtick, -backtick, -fn});
    assert(scenes().active() == &menuScene);
    menuScene.menuList.setSelected(0);
}

void testQueuedReturn() {
    auto& bus = M5Cardputer.In_I2C;
    auto& g0 = M5Cardputer.BtnA.pressed;
    for (bool dice : {false, true}) {
        menuScene.menuList.setSelected(dice ? 2 : 1);
        expectNoSend({enter, -enter, enter, -enter});
        for (int releases : {0, 1, 2}) {
            for (int held : {1, 2, 3}) {
                // The driver reads one event per frame. Enter can reach the
                // newly focused list one or two frames after G0 went up.
                if (releases == 2) {
                    enqueue({fn, period, -period, -fn, enter, -enter});
                } else if (releases == 1) {
                    enqueue({period, -period, enter, -enter});
                } else {
                    enqueue({enter, -enter});
                }
                for (int i = 0; i < releases; ++i) loop();
                const auto reads = hardwareReads;
                for (int frame = 0; frame <= held || !bus.fifo.empty(); ++frame) {
                    g0 = frame < held;
                    const auto pending = bus.fifo.size();
                    loop();
                    assert(bus.fifo.size() == (pending ? pending - 1 : 0));
                    assert(dice ? scenes().active() == &diceScene && diceScene.selectingDie
                                : scenes().active() == &menuScene);
                    assert(hardwareReads == reads && Serial.sent.empty());
                }
                // Immediately accept a new selection after the queue drains.
                expectNoSend({enter, -enter});
                if (!dice) expectNoSend({enter, -enter});
                assert(dice ? scenes().active() == &diceScene && diceScene.hasResult
                            : scenes().active() == &coinScene && coinScene.hasResult);
            }
        }

        // With nothing pending, Enter on the very frame G0 comes up is fresh.
        g0 = true;
        loop();
        g0 = false;
        expectNoSend({enter, -enter});
        assert(dice ? !diceScene.selectingDie : scenes().active() == &coinScene);
        if (dice) expectNoSend({space, -space});
        expectNoSend({fn, backtick, -backtick, -fn});
        assert(scenes().active() == &menuScene);
    }
    menuScene.menuList.setSelected(0);
}

void testQueueBoundary() {
    auto& bus = M5Cardputer.In_I2C;
    menuScene.menuList.setSelected(1);
    expectNoSend({enter, -enter});
    for (bool failCount : {false, true}) {
        // Fill all ten slots before Back. A single count read failure must
        // neither leak a queued Enter nor prevent a later selection.
        enqueue({enter, -enter, enter, -enter, enter, -enter, enter, -enter, enter, -enter});
        bus.failNextCount = failCount;
        M5Cardputer.BtnA.pressed = true;
        loop();
        M5Cardputer.BtnA.pressed = false;
        loop();
        assert(bus.fifo.size() == 8 && !bus.failNextCount);
        // A fresh tap can arrive before the original queue has drained.
        enqueue({enter, -enter}, true);
        for (int i = 0; i < 8; ++i) {
            loop();
            assert(scenes().active() == &menuScene);
        }
        assert(bus.fifo.size() == 2);
        loop();
        assert(scenes().active() == &coinScene && !coinScene.hasResult);
        loop();
        assert(input().allKeysUp());
    }
    expectNoSend({fn, backtick, -backtick, -fn});
    menuScene.menuList.setSelected(0);
}

void testGameShortcuts() {
    menuScene.menuList.setSelected(1);
    expectNoSend({enter, -enter, space, -space});
    assert(scenes().active() == &coinScene && coinScene.bestOfThree);
    // Holding Enter through the landing must score just one flip, even on a rematch.
    auto flip = [](unsigned word, int heads, int tails) {
        hardwareWords = {word};
        const auto reads = hardwareReads;
        enqueue({enter});
        for (int i = 0; i < 2 * CoinScene::ANIM_TOTAL; ++i) loop();
        expectNoSend({-enter});
        assert(hardwareReads == reads + 1 && !coinScene.animFrames);
        assert(coinScene.heads == heads && coinScene.tails == tails);
    };
    flip(0, 1, 0);
    flip(1, 1, 1);
    flip(0, 2, 1);
    flip(1, 0, 1);
    expectNoSend({space, -space});
    assert(!coinScene.bestOfThree && !coinScene.hasResult);
    expectNoSend({backtick, -backtick});

    constexpr int two = 11;  // TCA8418 switch for the top-row 2 key.
    expectNoSend({period, -period, enter, -enter, period, -period});
    assert(scenes().active() == &diceScene && diceScene.diceList.selected() == 1);
    hardwareWords = {5, 5};
    enqueue({two});
    for (int i = 0; i < 2 * DiceScene::ANIM_TOTAL; ++i) loop();
    expectNoSend({-two});
    assert(!diceScene.animFrames && diceScene.lastResult == 6 && diceScene.secondResult == 6);
    hardwareWords = {0, 4};
    expectNoSend({enter, -enter});
    assert(diceScene.animFrames && diceScene.lastResult == 1 && diceScene.secondResult == 5);
    // Cancel mid-roll. A 2 arriving while Back is down must not roll from the picker.
    expectNoSend({backtick, two, -two, -backtick});
    assert(diceScene.selectingDie && diceScene.diceList.selected() == 1);
    expectNoSend({enter, -enter});
    assert(diceScene.hasResult && !diceScene.secondResult);
    expectNoSend({backtick, -backtick, backtick, -backtick});
    assert(scenes().active() == &menuScene);
    diceScene.diceList.setSelected(0);
    menuScene.menuList.setSelected(0);
}

void testConsent() {
    assert(!fillCount);
    expectNoSend({enter, -enter});
    assert(fillCount == 1);
    for (int i = 0; i < 7; ++i) loop();
    assert(fillCount == 8 && fillBytes == KeySession::SIZE && Serial.sent.empty());

    // Both press and release orders matter because the ADV reports only
    // one switch per frame. No chord may discard the displayed result.
    constexpr int p = 52;
    for (int other : {p, u, space, period, fn, ctrl, shift, opt, alt}) {
        expectNoSend({enter, other, -other, -enter});
        expectNoSend({enter, other, -enter, -other});
        expectNoSend({other, enter, -enter, -other});
        expectNoSend({other, enter, -other, -enter});
        for (int i = 0; i < 10; ++i) loop();
        assert(fillCount == 8 && !Serial1 && Serial1.sent.empty());
    }

    // The reader reports Y alone on frame three with N still queued.
    expectNoSend({u, -u, y, n, -n, -y});
    expectNoSend({u, -u, n, y, -y, -n});
    expectNoSend({u, y, -u, -y});
    for (int mod : {fn, ctrl, shift, opt, alt}) {
        // Releasing Ctrl or Shift can remap a still-held 'U' to 'u'.
        expectNoSend({mod, u, -mod, -u, y, -y});
        expectNoSend({u, mod, -mod, -u, y, -y});
        expectNoSend({u, -u, mod, -mod, y, -y});
        expectNoSend({u, -u, mod, y, -y, -mod});
        expectNoSend({u, -u, y, mod, -mod, -y});
    }

    enqueue({u, -u, y, -y});
    for (int i = 0; i < 3; ++i) {
        loop();
        assert(Serial.sent.empty());
    }
    assert(M5Cardputer.Keyboard.isKeyPressed('y'));
    loop();
    assert(!M5Cardputer.Keyboard.isPressed() && Serial.sent.starts_with("--- KEY (OTP) ---\n"));
    assert(Serial.sent.find("--- KEY (raw hex) ---") == std::string::npos);
    for (int i = 0; i < 20; ++i) loop();
    assert(Serial.sent.find("--- KEY (raw hex) ---") != std::string::npos);
    Serial.sent.clear();
    expectNoSend({y, -y});

    // A G0 press on the release frame has priority over sending.
    enqueue({u, -u, y, -y});
    for (int i = 0; i < 3; ++i) loop();
    M5Cardputer.BtnA.pressed = true;
    loop();
    assert(Serial.sent.empty() && scenes().active() == &menuScene);
    M5Cardputer.BtnA.pressed = false;
    loop();
}

void testPrintConsent() {
    constexpr int p = 52, two = 11;
    auto generate = [] {
        assert(scenes().active() == &menuScene && menuScene.menuList.selected() == 0);
        expectNoSend({enter, -enter});
        for (int i = 0; i < 7; ++i) loop();
        assert(scenes().active() == &rngScene && Serial1.sent.empty());
    };
    auto reject = [&](std::initializer_list<int> events) {
        generate();
        expectNoSend(events);
        for (int i = 0; i < 10; ++i) loop();
        assert(Serial1.sent.empty() && Serial.sent.empty());
        if (scenes().active() == &rngScene) expectNoSend({backtick, -backtick});
    };

    // One switch per frame. Y can appear to be the only key down while
    // the second switch of a chord is still waiting in the FIFO.
    reject({p, y, -p, -y});
    reject({p, -p, n, -n, y, -y});
    reject({p, -p, y, n, -n, -y});
    reject({p, -p, y, backtick, -y, -backtick});
    for (int mod : {fn, ctrl, shift, opt, alt}) {
        reject({p, mod, -mod, -p, y, -y});
        reject({p, -p, y, mod, -mod, -y});
    }

    generate();
    enqueue({p, -p, y, -y});
    for (int i = 0; i < 3; ++i) loop();
    M5Cardputer.BtnA.pressed = true; // G0 on the confirmation release frame.
    loop();
    M5Cardputer.BtnA.pressed = false;
    loop();
    assert(scenes().active() == &menuScene && Serial1.sent.empty() && Serial.sent.empty());

    generate();
    expectNoSend({p, -p, space, -space, two, -two});
    enqueue({y});
    for (int i = 0; i < 10; ++i) loop();
    assert(M5Cardputer.Keyboard.isKeyPressed('y') && Serial1.sent.empty());
    expectNoSend({-y});
    for (int i = 0; i < 300; ++i) loop();
    // Each fixture traverses every byte once, giving seven of each symbol.
    const auto bytes = Serial1.sent.size();
    const auto half = bytes / 2;
    assert(half >= 252 && bytes % 2 == 0 && Serial.sent.empty());
    assert(Serial1.sent.compare(0, half, Serial1.sent, half, half) == 0);
    assert(std::count(Serial1.sent.begin(), Serial1.sent.end(), 'Z') >= 14);
    for (int i = 0; i < 30; ++i) loop();
    assert(Serial1.sent.size() == bytes && Serial.sent.empty());
    expectNoSend({backtick, -backtick});
    assert(scenes().active() == &menuScene);
    Serial1.sent.clear();
}

void testSources() {
    const auto fills = fillCount;
    const auto reads = hardwareReads;
    assert(menuScene.menuList.itemCount() == 3 && menuScene.menuList.selected() == 0);
    for (int choice = 0; choice < 3; ++choice) {
        if (choice) expectNoSend({period, -period});
        // Enter arrives one frame after E. It must not start generation
        // even if E is released first and Enter remains held.
        enqueue({e, enter, -e});
        for (int i = 0; i < 20; ++i) loop();
        assert(scenes().active() == &sourcesScene && scenes().depth() == 2);
        expectNoSend({-enter, fn, backtick, -backtick, e, -e, -fn});
        assert(scenes().active() == &menuScene && scenes().depth() == 1);
        assert(menuScene.menuList.selected() == choice);
    }

    // Leave Sources with E still held. The newly focused list must
    // ignore Enter, even if Shift came up and the original key was 'E'.
    enqueue({shift, e});
    loop();
    loop();
    assert(scenes().active() == &sourcesScene && input().isKeyDown('E'));
    expectNoSend({-shift, backtick, -backtick, enter, -enter, -e});
    assert(scenes().active() == &menuScene);
    expectNoSend({e, enter, -e, backtick, -backtick, e, -e, -enter});
    assert(scenes().active() == &menuScene);

    // G0 takes priority over Enter and blocks queued E until the FIFO drains.
    expectNoSend({e, -e});
    enqueue({enter, -enter, e, -e, enter, -enter});
    M5Cardputer.BtnA.pressed = true;
    for (int frame = 0; frame < 6; ++frame) {
        loop();
        M5Cardputer.BtnA.pressed = false;
        assert(scenes().active() == &menuScene);
    }
    assert(M5Cardputer.In_I2C.fifo.empty() && input().allKeysUp());

    M5.Imu.mask = m5::IMU_Class::sensor_mask_accel;
    expectNoSend({e, space, -e, -space});
    assert(scenes().active() == &sourcesScene);
    auto checkMotion = [](bool moving) {
        const auto before = HAL::skyTransfers;
        for (int i = 0; i < 24; ++i) loop();
        assert((HAL::skyTransfers > before) == moving);
    };
    checkMotion(true);  // Space overlapped E.
    enqueue({space});
    loop();
    checkMotion(false);
    expectNoSend({enter, -enter, -space});
    // Fn has no key event of its own, but still prevents a fresh press.
    expectNoSend({fn, enter, -enter, space, -space, -fn});
    assert(scenes().active() == &sourcesScene);
    checkMotion(false);
    expectNoSend({space, -space});
    checkMotion(true);
    M5.Imu.mask = 0;
    assert(fillCount == fills && hardwareReads == reads && Serial1.sent.empty());

    // A fresh Enter replaces Sources. Back before block eight returns
    // straight to the same menu choice.
    expectNoSend({enter, -enter});
    assert(scenes().active() == &rngScene && scenes().depth() == 2);
    for (int i = 0; i < 6; ++i) loop();
    assert(fillCount == fills + 7);
    expectNoSend({backtick, -backtick});
    assert(scenes().active() == &menuScene && scenes().depth() == 1);
    assert(menuScene.menuList.selected() == 2 && fillCount == fills + 7);
    menuScene.menuList.setSelected(0);
}

void testKeyboardBack() {
    menuScene.menuList.setSelected(1);
    expectNoSend({enter, -enter, enter, -enter});
    assert(scenes().active() == &coinScene && coinScene.animFrames);
    expectNoSend({backtick, enter, -enter, -backtick});
    assert(scenes().active() == &menuScene);

    menuScene.menuList.setSelected(2);
    expectNoSend({enter, -enter, enter, -enter});
    assert(diceScene.hasResult);
    expectNoSend({backtick, -backtick});
    assert(scenes().active() == &diceScene && diceScene.selectingDie);
    expectNoSend({backtick, -backtick});
    assert(scenes().active() == &menuScene);

    // The TCA8418 can report the same two-key gesture in either order.
    for (int first : {fn, backtick}) {
        for (int released : {fn, backtick}) {
            const int second = first == fn ? backtick : fn;
            const int last = released == fn ? backtick : fn;
            expectNoSend({enter, -enter, enter, -enter});
            assert(diceScene.hasResult);
            expectNoSend({first, second, -released, enter, -enter, -last});
            assert(scenes().active() == &diceScene && diceScene.selectingDie);
            expectNoSend({first, second, -released, enter, -enter, -last});
            assert(scenes().active() == &menuScene);
        }
    }

    // Holding Fn for two separate taps should still go back two levels.
    expectNoSend({enter, -enter, enter, -enter});
    expectNoSend({fn, backtick, -backtick, backtick, -backtick, -fn});
    assert(scenes().active() == &menuScene);

    menuScene.menuList.setSelected(0);
    expectNoSend({enter, -enter});
    const auto partial = fillCount;
    expectNoSend({backtick, -backtick});
    assert(scenes().active() == &menuScene && fillCount == partial);

    for (bool prompt : {false, true}) {
        expectNoSend({enter, -enter});
        for (int i = 0; i < 7; ++i) loop();
        assert(scenes().active() == &rngScene);
        if (prompt) expectNoSend({u, -u});
        expectNoSend({backtick, -backtick});
        assert(scenes().active() == &menuScene);
    }

    // Stop an active transfer on the frame when backtick arrives.
    // Bytes that already reached the host cannot be recalled.
    expectNoSend({enter, -enter});
    for (int i = 0; i < 7; ++i) loop();
    expectNoSend({u, -u});
    enqueue({y, -y, backtick, -backtick});
    loop();  // Hold Y.
    loop();  // Release Y to start the export.
    const auto partialBytes = Serial.sent.size();
    assert(partialBytes && Serial.sent.find("--- KEY (raw hex) ---") == std::string::npos);
    loop();
    assert(scenes().active() == &menuScene);
    for (int i = 0; i < 20; ++i) loop();
    assert(Serial.sent.size() == partialBytes && input().allKeysUp());
    Serial.sent.clear();
}

void testSourcesRadioLoss() {
    expectNoSend({e, -e});
    assert(scenes().active() == &sourcesScene);
    const auto fills = fillCount;
    const auto polls = M5.Imu.updates;
    radioRunning = false;
    loop();
    assert(!running && scenes().empty() && M5Cardputer.Display.message == "RNG radio stopped");
    loop();
    assert(M5.Imu.updates == polls && fillCount == fills && Serial.sent.empty() && Serial1.sent.empty());
}

namespace original {
// Physical switches on the K132 and K132-V11. Unlike the ADV FIFO, a
// single scan can report several new keys or a release and press together.
struct Switch { unsigned line, pin; };
constexpr Switch enter{1, 7}, back{7, 13}, fn{5, 13}, shift{1, 13}, ctrl{4, 13};
constexpr Switch up{1, 6}, down{0, 6}, space{0, 7}, two{7, 15}, e{2, 15};
constexpr Switch u{2, 4}, p{6, 6}, y{6, 4}, n{4, 5}, t{2, 3}, b{0, 4};

void scan(std::initializer_list<Switch> held = {}, int frames = 1) {
    std::fill_n(matrixKeys, 8, 0);
    for (auto key : held) matrixKeys[key.line] |= 1u << key.pin;
    while (frames--) {
        loop();
        assert(running && M5Cardputer.Keyboard.isPressed() == held.size());
        assert(!M5Cardputer.In_I2C.accesses && !M5Cardputer.Ex_I2C.accesses);
        assert(!M5.Imu.updates && !M5.Imu.reads);
    }
}

void tap(Switch key) {
    scan({key});
    scan();
}

void sources() {
    scan({e, enter});
    scan();
    assert(scenes().active() == &menuScene && !fillCount);
    for (int choice = 0; choice < 3; ++choice) {
        if (choice) tap(down);
        scan({e});
        scan({e, enter});
        scan({enter});
        scan();
        assert(scenes().active() == &sourcesScene);
        scan({}, 32);  // Allow the original's entrance animation to settle.
        for (int view = 0; view < 2; ++view) {
            const auto before = HAL::transfers;
            scan({}, 65);
            assert(HAL::transfers == before);
            tap(space);
            assert(HAL::transfers > before);
        }
        scan({fn, back, enter});
        scan();
        assert(scenes().active() == &menuScene && menuScene.menuList.selected() == choice);
    }
    assert(!hardwareReads && !fillCount && Serial.sent.empty() && Serial1.sent.empty());

    tap(e);
    tap(space);
    tap(enter);
    scan({}, 6);
    assert(scenes().active() == &rngScene && fillCount == 7);
    M5Cardputer.BtnA.pressed = true;
    scan({enter}); // G0 beats Enter and cancels before the final block.
    M5Cardputer.BtnA.pressed = false;
    scan({enter});
    scan();
    assert(scenes().active() == &menuScene && menuScene.menuList.selected() == 2 && fillCount == 7);
}

void games() {
    tap(up);
    tap(enter);
    assert(scenes().active() == &coinScene);
    tap(space);
    hardwareWords = {1};
    scan({enter}, 2 * CoinScene::ANIM_TOTAL);
    scan();
    assert(coinScene.bestOfThree && coinScene.tails == 1 && hardwareReads == 1);
    tap(back);
    tap(down);
    tap(enter);
    tap(down);
    assert(scenes().active() == &diceScene && diceScene.diceList.selected() == 1);
    hardwareWords = {5, 0};
    tap(two);
    assert(diceScene.lastResult == 6 && diceScene.secondResult == 1);
    scan({back, enter}, 10);
    scan();
    assert(diceScene.selectingDie);
    tap(enter);
    assert(diceScene.hasResult && !diceScene.secondResult);
    tap(back);
    tap(back);
    tap(up);
    tap(up);
    assert(scenes().active() == &menuScene && menuScene.menuList.selected() == 0);
}

void overlappingEnter() {
    const auto before = fillCount;
    scan({down, enter});
    scan();
    assert(scenes().active() == &menuScene && menuScene.menuList.selected() == 1);
    tap(down);
    tap(enter);
    scan({down, enter});
    scan();
    assert(diceScene.selectingDie && !diceScene.hasResult);
    tap(enter);
    scan({}, DiceScene::ANIM_TOTAL);
    const auto reads = hardwareReads;
    scan({space, enter});
    scan();
    assert(diceScene.selectingDie && hardwareReads == reads);
    tap(back);
    tap(up);
    tap(up);
    assert(menuScene.menuList.selected() == 0 && fillCount == before);
    tap(enter);
    scan({}, 7);
    const auto complete = fillCount;
    assert(complete == before + 8);
    for (auto other : {p, u, space, down, fn, ctrl, shift}) {
        scan({other, enter});
        scan({enter});
        scan();
        scan({enter});
        scan({enter, other});
        scan({other});
        scan();
        scan({other});
        scan({other, enter});
        scan({enter});
        scan({}, 10);
        assert(fillCount == complete && Serial.sent.empty() && Serial1.sent.empty());
    }
    scan({enter}, 15);
    assert(fillCount == complete);
    scan({}, 8);
    assert(fillCount == complete + 8);
    scan({enter});
    scan({enter, back});
    scan();
    assert(scenes().active() == &menuScene && fillCount == complete + 8);
}

void output() {
    const auto before = fillCount;
    tap(e);
    tap(enter);
    scan({}, 7);
    assert(scenes().active() == &rngScene && fillCount == before + 8 && fillBytes == fillCount * 32);
    for (auto request : {u, p}) {
        scan({request});
        scan({request, y});
        scan({y});
        scan();
        scan({request});
        scan({y}); // Same key count, no all-up scan between keys.
        scan();
        for (auto other : {fn, ctrl, shift, n}) {
            tap(request);
            scan({y, other});
            scan({y});
            scan();
        }
        scan({}, 10);
        assert(Serial.sent.empty() && Serial1.sent.empty() && !Serial1);
    }

    tap(u);
    scan({y}, 10);
    assert(Serial.sent.empty());
    scan();
    const auto partial = Serial.sent.size();
    assert(partial && Serial.sent.starts_with("--- KEY (OTP) ---\n"));
    tap(n);
    scan({}, 20);
    assert(scenes().active() == &rngScene && Serial.sent.size() == partial);
    Serial.sent.clear();
    tap(u);
    tap(y);
    scan({}, 20);
    assert(Serial.sent.find("--- KEY (raw hex) ---") != std::string::npos);
    Serial.sent.clear();

    tap(p);
    tap(b);
    tap(t);
    scan({}, 40);
    assert(Serial1.sent.find("GROVE TEST  19200") != std::string::npos);
    Serial1.sent.clear();
    tap(space);
    tap(two);
    scan({y}, 10);
    assert(!Serial1 && Serial1.sent.empty());
    scan();
    assert(Serial1 && Serial1.tx == 1 && Serial1.rx == -1);
    scan({}, 180);
    const auto half = Serial1.sent.size() / 2;
    assert(!Serial1 && half >= 252 && Serial1.sent.substr(0, half) == Serial1.sent.substr(half));
    assert(Serial1.sent.find("1-9 0 A-Z  N=252\n") != std::string::npos);
    Serial1.sent.clear();
    tap(p);
    tap(y);
    scan({}, 10);
    assert(Serial1.sent.empty() && Serial.sent.empty() && !Serial1);
    tap(back);
}

void run() {
    M5.type = m5::board_t::board_M5Cardputer;
    M5.Imu.enabled = false;
    M5Cardputer.In_I2C.respond = false;
    setup();
    assert(running && radioRunning && !keyboardInterrupt && scenes().active() == &bootScene);
    scan({enter}, 20);
    scan();
    assert(scenes().active() == &menuScene && !fillCount);
    sources();
    games();
    overlappingEnter();
    output();

    const auto fills = fillCount;
    tap(enter);
    afterFill = [] { radioRunning = false; };
    loop();
    afterFill = nullptr;
    loop();
    assert(!running && scenes().empty() && fillCount == fills + 2);
    assert(M5Cardputer.Display.message == "RNG radio stopped");
    assert(Serial.sent.empty() && Serial1.sent.empty());
    std::puts("Original Cardputer matrix keyboard checks passed");
}
} // namespace original
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--original") {
        original::run();
        return 0;
    }
    assert(argc == 1);
    testStartup();
    testModifierMapping();
    testOverlappingReturn();
    testQueuedReturn();
    testQueueBoundary();
    testGameShortcuts();
    testConsent();
    testPrintConsent();
    testSources();
    testKeyboardBack();
    testSourcesRadioLoss();
    std::puts("ADV keyboard checks passed");
}
