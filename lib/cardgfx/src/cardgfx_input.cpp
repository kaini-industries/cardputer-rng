#include "cardgfx_input.h"
#include "cardgfx_hal.h"
#include <M5Cardputer.h>
#if __has_include(<utility/Adafruit_TCA8418/Adafruit_TCA8418_registers.h>)
#include <utility/Adafruit_TCA8418/Adafruit_TCA8418_registers.h>
#endif
#include <cstring>
#if defined(ARDUINO_ARCH_ESP32) || __has_include(<esp_timer.h>)
#include <esp_timer.h>
#include <utility/Keyboard/KeyboardReader/IOMatrix.h>
#include <atomic>
#define CARDGFX_MATRIX_TIMER
#endif

namespace CardGFX {

#ifdef CARDGFX_MATRIX_TIMER
namespace {
// The K132 and K132-V11 have no event FIFO. Keep a separate, preallocated
// physical scan list so the timer never mutates the keyboard's frame snapshot.
class MatrixScanner : public IOMatrixKeyboardReader {
public:
    void begin() override {
        _key_list.reserve(56);
        IOMatrixKeyboardReader::begin();
    }
};

class MatrixReader;
MatrixReader* matrix = nullptr;
std::atomic_flag scanning = ATOMIC_FLAG_INIT;

class MatrixReader final : public KeyboardReader {
    MatrixScanner scanner;
    esp_timer_handle_t timer = nullptr;
    static constexpr Point2D_t BACK{0, 0}, STOP{8, 3}, SPACE{13, 3}, ENTER{13, 2};
    static constexpr Point2D_t SHIFT_POS{1, 2}, E_POS{3, 1};
    static constexpr uint8_t BACK_BIT = 1, STOP_BIT = 2, SPACE_BIT = 4;
    uint8_t down = 0, pending = 0;
    uint8_t single = 0;
    bool overlap = false;
    // Only periodic samples count towards a stable release. A frame poll
    // can occur immediately after the timer, even in the same millisecond.
    static constexpr uint8_t RELEASE_SAMPLES = 2, BACK_RELEASE_SAMPLES = 4;
    static constexpr uint8_t FRESH_SAMPLES = 9, REPEAT_SAMPLES = 3;
    uint8_t backUp = FRESH_SAMPLES, repeatNeeded = 0, allUp = 0;
    uint8_t spaceUp = FRESH_SAMPLES, spaceRepeat = 0;
    uint8_t waiting = 0;
    bool sawRelease = false, openingShortcut = false;

    static bool shiftE(const std::vector<Point2D_t>& keys) {
        return keys.size() == 2 &&
               ((keys[0] == SHIFT_POS && keys[1] == E_POS) ||
                (keys[0] == E_POS && keys[1] == SHIFT_POS));
    }

    static uint8_t keyId(Point2D_t key) { return 1 + key.x + 14 * key.y; }

    // Separate the logical hold from the action. An initial contact always
    // cancels immediately. A dropout cannot expose the next screen to Enter.
    // For a quick second tap, require sustained contact before going back
    // another level. A 6 ms release rebound cannot supply three timer ticks.
    bool sampleBack(bool pressed, bool periodic) {
        if (!pressed) {
            if (periodic && backUp < FRESH_SAMPLES) ++backUp;
            if (repeatNeeded) repeatNeeded = REPEAT_SAMPLES;
            return backUp < BACK_RELEASE_SAMPLES;
        }
        if (!(down & BACK_BIT)) {
            repeatNeeded = backUp < FRESH_SAMPLES ? REPEAT_SAMPLES : 0;
            if (!repeatNeeded) pending |= BACK_BIT;
        }
        backUp = 0;
        if (periodic && repeatNeeded && --repeatNeeded == 0) pending |= BACK_BIT;
        return true;
    }

    void sample(bool periodic) {
        scanner.update();
        const auto& keys = scanner.keyList();
        if (waiting && (keys.size() != 1 || keyId(keys[0]) != waiting)) waiting = 0;
        // A clean gap after the previous frame's single key can precede
        // a fresh press. Never forgive an observed chord.
        if (keys.empty() && periodic && allUp < RELEASE_SAMPLES) ++allUp;
        if (allUp == RELEASE_SAMPLES && (_key_list.size() == 1 || openingShortcut) && !sawRelease) {
            sawRelease = true;
            single = 0;
        }
        // Reject a hidden chord even if both keys went up before the next
        // frame. Ignore a continuing chord that the last frame already saw.
        if (keys.size() > 1 && (_key_list.size() < 2 ||
            (openingShortcut && (sawRelease || !shiftE(keys))))) overlap = true;
        if (keys.size() == 1) {
            const uint8_t id = keyId(keys[0]);
            // Space can fit entirely inside a slow redraw. Allow only
            // Enter after this hidden tap, never an output confirmation.
            const bool afterSpace = single == keyId(SPACE) && keys[0] == ENTER &&
                                    allUp == RELEASE_SAMPLES;
            if (single && single != id && !afterSpace) overlap = true;
            single = id;
        }
        if (!keys.empty()) allUp = 0;
        uint8_t now = 0;
        for (const auto& key : keys) {
            if (key == BACK) now |= BACK_BIT;
            if (key == STOP) now |= STOP_BIT;
            if (key == SPACE) now |= SPACE_BIT;
        }
        if (sampleBack(now & BACK_BIT, periodic)) now |= BACK_BIT;
        const uint8_t pressed = now & ~down;
        pending |= pressed & STOP_BIT;
        // A UI poll inside a bounce is not a release. After a short but
        // clean gap, three down samples distinguish a second tap from a
        // brief reclosure. Keep both counters across frame boundaries.
        if (now & SPACE_BIT) {
            if (spaceUp >= RELEASE_SAMPLES && (_key_list.empty() || sawRelease)) {
                if (spaceUp == FRESH_SAMPLES) pending |= SPACE_BIT;
                else spaceRepeat = REPEAT_SAMPLES;
            }
            spaceUp = 0;
            if (overlap || keys.size() != 1) spaceRepeat = 0;
            if (periodic && spaceRepeat && --spaceRepeat == 0) pending |= SPACE_BIT;
        } else {
            spaceRepeat = 0;
            if (periodic && spaceUp < FRESH_SAMPLES) ++spaceUp;
        }
        down = now;
    }

    // Dispatch in timer task context. Never wait here. If the main thread
    // owns the scanner it is already taking a fresh sample for this frame.
    static void tick(void*) {
        if (scanning.test_and_set(std::memory_order_acquire)) return;
        if (matrix) matrix->sample(true);
        scanning.clear(std::memory_order_release);
    }

    static void acquire() {
        while (scanning.test_and_set(std::memory_order_acquire)) delay(1);
    }

public:
    // Snapshots consumed by the frame thread only.
    bool ambiguous = false, separated = false;
    bool back = false, backPressed = false;
    bool captureSpace = false, spacePressed = false, previousG0 = false;
    bool delaySelection = false, selectionReady = false;

    void setSpaceCapture(bool enabled) {
        acquire();
        captureSpace = enabled;
        // Only the opening Shift+E is a valid two-key predecessor here.
        openingShortcut = enabled && shiftE(_key_list);
        scanning.clear(std::memory_order_release);
    }

    void begin() override {
        _key_list.reserve(56);
        scanner.begin();
        esp_timer_create_args_t args{};
        args.callback = tick;
        args.name = "matrix";
        args.skip_unhandled_events = true;
        if (esp_timer_create(&args, &timer) != ESP_OK) return;
        if (esp_timer_start_periodic(timer, 4000) != ESP_OK) {
            esp_timer_delete(timer);
            timer = nullptr;
            return;
        }
        acquire();
        matrix = this;
        scanning.clear(std::memory_order_release);
    }

    void update() override {
        acquire();
        sample(false);
        // Enter/E can start after a clean gap but before Back has settled.
        // Qualify it for just one more frame. A release, Back recontact
        // or any chord invalidates it immediately in sample().
        selectionReady = waiting && backUp >= BACK_RELEASE_SAMPLES && !overlap && !pending;
        waiting = 0;
        const auto& keys = scanner.keyList();
        if (sawRelease && backUp >= RELEASE_SAMPLES && backUp < BACK_RELEASE_SAMPLES &&
            !overlap && !pending && _key_list.size() == 1 && _key_list[0] == BACK &&
            keys.size() == 1 && (keys[0] == ENTER || keys[0] == E_POS))
            waiting = keyId(keys[0]);
        delaySelection = waiting != 0;
        _key_list = keys;
        // Back is an action. Replaying the coordinate would let a later
        // Shift or Ctrl change a released Back into a tilde.
        backPressed = pending & BACK_BIT;
        back = (pending | down) & BACK_BIT;
        if (pending & ~down & STOP_BIT) _key_list.push_back(STOP);
        // Do not put a completed tap into the physical snapshot. Doing so
        // makes the next clean tap or Enter look like an overlap.
        spacePressed = captureSpace && pending == SPACE_BIT && !back && !overlap &&
                       (_key_list.empty() || (_key_list.size() == 1 && _key_list[0] == SPACE));
        openingShortcut = openingShortcut && shiftE(_key_list);
        pending = 0;
        ambiguous = overlap;
        separated = sawRelease;
        sawRelease = false;
        allUp = 0;
        overlap = false;
        single = 0;
        scanning.clear(std::memory_order_release);
    }

    void stop() {
        if (!timer) return;
        esp_timer_stop(timer);
        // A callback already dispatched can still run after stop. Detach
        // under the scan lock so it cannot touch a destroyed reader.
        acquire();
        matrix = nullptr;
        scanning.clear(std::memory_order_release);
        esp_timer_delete(timer);
        timer = nullptr;
    }

    ~MatrixReader() override { stop(); }
};
} // namespace
#endif

InputManager::InputManager() {
    memset(m_keyCurrent, 0, sizeof(m_keyCurrent));
    memset(m_keyPrevious, 0, sizeof(m_keyPrevious));
}

#ifdef TCA8418_REG_CFG
static bool readKeyboardRegister(uint8_t reg, uint8_t& value) {
    return M5Cardputer.In_I2C.readRegister(0x34, reg, &value, 1, 400000);
}
#endif

bool InputManager::init() {
#ifdef CARDGFX_MATRIX_TIMER
    if (M5.getBoard() == m5::board_t::board_M5Cardputer) {
        M5Cardputer.Keyboard.begin(std::make_unique<MatrixReader>());
        return matrix != nullptr;
    }
#endif
#ifdef TCA8418_REG_CFG
    // The ADV reader's begin() returns void, even if device setup failed.
    // Read back its 7x8 matrix and key interrupt enable without touching the FIFO.
    if (M5.getBoard() == m5::board_t::board_M5CardputerADV) {
        uint8_t rows = 0, columns = 0, config = 0;
        return readKeyboardRegister(TCA8418_REG_KP_GPIO_1, rows) && rows == 0x7f &&
               readKeyboardRegister(TCA8418_REG_KP_GPIO_2, columns) && columns == 0xff &&
               readKeyboardRegister(TCA8418_REG_CFG, config) && (config & TCA8418_REG_CFG_KE_IEN);
    }
#endif
    return true;
}

void InputManager::shutdown() {
#ifdef CARDGFX_MATRIX_TIMER
    if (matrix) matrix->stop();
#endif
}

void InputManager::setSpaceCapture(bool enabled) {
#ifdef CARDGFX_MATRIX_TIMER
    if (matrix) matrix->setSpaceCapture(enabled);
#else
    (void)enabled;
#endif
}

static uint8_t navigationKey(uint8_t key) {
    switch (key) {
        case ';': case ':': return Key::UP;
        case '.': case '>': return Key::DOWN;
        case ',': case '<': return Key::LEFT;
        case '/': case '?': return Key::RIGHT;
        default: return key;
    }
}

void InputManager::poll() {
    memcpy(m_keyPrevious, m_keyCurrent, sizeof(m_keyCurrent));
    memset(m_keyCurrent, 0, sizeof(m_keyCurrent));
#ifdef CARDGFX_MATRIX_TIMER
    if (matrix || HAL::detail::adv.installed) {
        M5.update();
        M5Cardputer.Keyboard.updateKeyList();
        M5Cardputer.Keyboard.updateKeysState();
    } else
#endif
    {
        M5Cardputer.update();
    }
    const bool g0 = M5Cardputer.BtnA.isPressed();

#ifdef TCA8418_REG_CFG
    // The ADV reader consumes one FIFO event per update. Snapshot the remaining
    // count while G0 is down so new events after release are accepted immediately.
    // If the read fails, keep selections blocked and retry on the next frame.
    m_queuedAtG0 = m_pendingAtG0 != 0;
    if ((g0 || m_pendingAtG0 == UINT8_MAX) && M5.getBoard() == m5::board_t::board_M5CardputerADV) {
        uint8_t count;
        m_pendingAtG0 = readKeyboardRegister(TCA8418_REG_KEY_LCK_EC, count)
                            ? count & 0x0f : UINT8_MAX;
    } else if (m_pendingAtG0 && (!HAL::detail::adv.installed || HAL::detail::adv.consumed)) {
        // Count dequeues, not frames. An empty poll cannot discharge the
        // guard protecting the menu from a pre-G0 Enter.
        --m_pendingAtG0;
    }
#endif

    // Keyboard.isChange() only reports changes in key count. Read the current
    // set every frame so replacements and repeats work while that count is fixed.
    const auto& state = M5Cardputer.Keyboard.keysState();
    const uint8_t modifiers = (state.shift ? Mod::SHIFT_KEY : 0)
                            | (state.fn ? Mod::FN : 0)
                            | (state.opt ? Mod::OPT : 0)
                            | (state.ctrl ? Mod::CTRL : 0)
                            | (state.alt ? Mod::ALT : 0);
    // isPressed() counts physical keys, including modifiers that produce no
    // events. Releasing Ctrl or Shift can change a held key's character.
    m_wasAllUp = allKeysUp();
    m_heldCount = M5Cardputer.Keyboard.isPressed() + g0;
#ifdef CARDGFX_MATRIX_TIMER
    const bool matrixBack = matrix && m_backKey == '`';
    if (matrix) {
        // Output prompts still require distinct press/release frames.
        if (state.enter && matrix->separated && !getKeyState(m_keyPrevious, Key::ESCAPE))
            m_wasAllUp = true;
        if (matrixBack && matrix->back) setKeyState(Key::ESCAPE, true);
        // A released Back can be pending alongside a new physical key.
        if ((matrix->ambiguous || (matrixBack && matrix->back)) && m_heldCount < 2)
            m_heldCount = 2;
    }
#endif
    // M5Cardputer emits one word character per printable HID usage, in
    // order. Ctrl/Shift change that character while the usage stays fixed.
    auto character = state.word.begin();
    uint8_t held[sizeof(m_keyByHid)]{};
    for (auto hid : state.hid_keys) {
        switch (hid) {
            case 0x28: setKeyState(Key::ENTER, true); break;
            case 0x29: setKeyState(Key::ESCAPE, true); break;
            case 0x2A: setKeyState(Key::BACKSPACE, true); break;
            case 0x2B: setKeyState(Key::TAB, true); break;
            case 0x4F: setKeyState(Key::RIGHT, true); break;
            case 0x50: setKeyState(Key::LEFT, true); break;
            case 0x51: setKeyState(Key::DOWN, true); break;
            case 0x52: setKeyState(Key::UP, true); break;
            case 0x4C: setKeyState(Key::DEL, true); break;
            default: {
                if (hid < 0x04 || hid >= sizeof(held) || character == state.word.end()) break;
                uint8_t key = *character++;
#ifdef CARDGFX_MATRIX_TIMER
                // The debounced Back switch is handled above, independently
                // of its current character and the states of other keys.
                if (matrixBack && hid == 0x35) break;
#endif
                // The ADV reports one switch per frame. Recognize Back even
                // when the backtick arrived first, then latch it until release.
                if (state.fn && (key == '`' || key == '~')) {
                    key = Key::ESCAPE;
                } else if (m_keyByHid[hid]) {
                    key = m_keyByHid[hid];
                } else if (state.fn) {
                    key = navigationKey(key);
                }
                held[hid] = key;
                if (key) setKeyState(key, true);
                break;
            }
        }
    }
    memcpy(m_keyByHid, held, sizeof(held));
    // Ignore Enter between the two releases. A second backtick tap while
    // holding Fn can still take the user back another level.
    m_backFnHeld = state.fn && (m_backFnHeld || isKeyDown(Key::ESCAPE));
    if (m_backKey != Key::NONE && isKeyDown(m_backKey)) {
        setKeyState(m_backKey, false);
        setKeyState(Key::ESCAPE, true);
    }
    if (g0) setKeyState(Key::ESCAPE, true);

    const uint32_t now = millis();
    // All Escape sources share one bit. Prioritize cancellation over other
    // keys pressed in this frame, including Enter and export confirmation.
    bool backPressed = isKeyPressed(Key::ESCAPE);
#ifdef CARDGFX_MATRIX_TIMER
    // Use the debounced action, not the edge of the logical hold. Two
    // deliberate presses need not have an intervening all-up UI frame.
    if (matrixBack) {
        // A backtick arriving before we observe G0 up continues that hold.
        if (!g0) backPressed = matrix->backPressed && !matrix->previousG0;
        if (matrix->selectionReady && !matrix->previousG0 && !isBackActive() && m_heldCount == 1) {
            const uint8_t key = state.enter ? Key::ENTER : (isKeyDown('E') ? 'E' : 'e');
            if (isKeyDown(key))
                pushEvent({EventType::KeyDown, key, state.enter ? char(0) : char(key), modifiers});
        }
        matrix->previousG0 = g0;
    }
    if (matrix && matrix->captureSpace) {
        m_spaceTap = matrix->spacePressed && !isBackActive() && !getKeyState(m_keyPrevious, Key::ESCAPE);
        if (m_spaceTap)
            pushEvent({EventType::KeyDown, Key::SPACE, ' ', modifiers});
    } else m_spaceTap = false;
#endif
    if (backPressed) {
        pushEvent({EventType::KeyDown, Key::ESCAPE, 0, modifiers});
        cancelRepeat();
    }
    for (uint16_t i = 1; i < KEY_COUNT; ++i) {
        const auto key = (uint8_t)i;
        const char ch = (key >= 32 && key < 127) ? (char)key : 0;
        if (isKeyReleased(key)) {
            pushEvent({EventType::KeyUp, key, ch, modifiers});
            if (key == m_repeatKey) cancelRepeat();
        } else if (key != Key::ESCAPE && isKeyPressed(key)) {
#ifdef CARDGFX_MATRIX_TIMER
            if (matrixBack && matrix->delaySelection) continue;
            // The Sources toggle uses the qualified edge, held or completed.
            if (key == Key::SPACE && matrix && matrix->captureSpace) continue;
#endif
            pushEvent({EventType::KeyDown, key, ch, modifiers});
            const uint8_t nav = navigationKey(key);
            if (nav == Key::LEFT || nav == Key::RIGHT || nav == Key::UP || nav == Key::DOWN) {
                m_repeatKey = key;
                m_repeatTime = now;
                m_repeatActive = false;
            }
        }
    }

    const auto interval = m_repeatActive ? KEY_REPEAT_RATE_MS : KEY_REPEAT_DELAY_MS;
    if (m_repeatKey && isKeyDown(m_repeatKey) && now - m_repeatTime >= interval) {
        // Menu shortcuts like '.' retain their key code but never insert text on repeat.
        pushEvent({EventType::KeyRepeat, m_repeatKey, 0, modifiers});
        m_repeatTime = now;
        m_repeatActive = true;
    }
}

InputEvent InputManager::nextEvent() {
    if (m_eventHead == m_eventTail) {
        return InputEvent{};
    }
    InputEvent evt = m_eventQueue[m_eventHead];
    m_eventHead = (m_eventHead + 1) % EVENT_QUEUE_SIZE;
    return evt;
}

InputEvent InputManager::peekEvent() const {
    if (m_eventHead == m_eventTail) {
        return InputEvent{};
    }
    return m_eventQueue[m_eventHead];
}

void InputManager::clearEvents() {
    m_eventHead = 0;
    m_eventTail = 0;
}

bool InputManager::isKeyDown(uint8_t key) const {
    return getKeyState(m_keyCurrent, key);
}

bool InputManager::isOnlyKeyDown(uint8_t key) const {
    return m_heldCount == 1 && isKeyDown(key);
}

bool InputManager::isKeyPressed(uint8_t key) const {
    return getKeyState(m_keyCurrent, key) && !getKeyState(m_keyPrevious, key);
}

bool InputManager::isKeyReleased(uint8_t key) const {
    return !getKeyState(m_keyCurrent, key) && getKeyState(m_keyPrevious, key);
}

bool InputManager::bind(uint8_t key, uint8_t modifiers, uint16_t actionId,
                        ActionCallback callback) {
    for (uint8_t i = 0; i < MAX_KEY_BINDINGS; i++) {
        if (!m_bindings[i].active) {
            m_bindings[i].key = key;
            m_bindings[i].modifiers = modifiers;
            m_bindings[i].actionId = actionId;
            m_bindings[i].callback = callback;
            m_bindings[i].active = true;
            return true;
        }
    }
    return false;  // No free binding slots
}

void InputManager::unbind(uint16_t actionId) {
    for (uint8_t i = 0; i < MAX_KEY_BINDINGS; i++) {
        if (m_bindings[i].active && m_bindings[i].actionId == actionId) {
            m_bindings[i].active = false;
            m_bindings[i].callback = nullptr;
        }
    }
}

void InputManager::clearBindings() {
    for (uint8_t i = 0; i < MAX_KEY_BINDINGS; i++) {
        m_bindings[i].active = false;
        m_bindings[i].callback = nullptr;
    }
}

bool InputManager::processBindings(const InputEvent& event) {
    if (event.type != EventType::KeyDown && event.type != EventType::KeyRepeat)
        return false;

    for (uint8_t i = 0; i < MAX_KEY_BINDINGS; i++) {
        if (m_bindings[i].active &&
            m_bindings[i].key == event.key &&
            (m_bindings[i].modifiers == Mod::NONE ||
             m_bindings[i].modifiers == event.modifiers)) {
            if (m_bindings[i].callback && m_bindings[i].callback()) {
                return true;  // Consumed
            }
        }
    }
    return false;
}

// ── Private ──────────────────────────────────────────────────────

void InputManager::pushEvent(const InputEvent& event) {
    uint8_t next = (m_eventTail + 1) % EVENT_QUEUE_SIZE;
    if (next == m_eventHead) return;  // Queue full, drop event
    m_eventQueue[m_eventTail] = event;
    m_eventTail = next;
}

void InputManager::setKeyState(uint8_t key, bool down) {
    if (down) {
        m_keyCurrent[key / 8] |= (1 << (key % 8));
    } else {
        m_keyCurrent[key / 8] &= ~(1 << (key % 8));
    }
}

bool InputManager::getKeyState(const uint8_t* bitfield, uint8_t key) const {
    return bitfield[key / 8] & (1 << (key % 8));
}

} // namespace CardGFX
