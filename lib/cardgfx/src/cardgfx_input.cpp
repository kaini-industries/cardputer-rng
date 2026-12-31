#include "cardgfx_input.h"
#include "cardgfx_hal.h"
#include <M5Cardputer.h>
#if __has_include(<utility/Adafruit_TCA8418/Adafruit_TCA8418_registers.h>)
#include <utility/Adafruit_TCA8418/Adafruit_TCA8418_registers.h>
#endif
#include <cstring>

namespace CardGFX {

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
    // The checked reader is installed separately, so the library's
    // automatic keyboard updates are disabled.
    M5.update();
    M5Cardputer.Keyboard.updateKeyList();
    if (HAL::keyboardFailed()) return;
    M5Cardputer.Keyboard.updateKeysState();
    const bool g0 = M5Cardputer.BtnA.isPressed();

#ifdef TCA8418_REG_CFG
    // The ADV reader consumes one FIFO event per update. Snapshot the remaining
    // count while G0 is down so new events after release are accepted immediately.
    // Reading the count cannot pop a key. Retry now so the next selection
    // on the release frame cannot be mistaken for an old one.
    m_queuedAtG0 = m_pendingAtG0 != 0;
    if (g0 && M5.getBoard() == m5::board_t::board_M5CardputerADV) {
        uint8_t count;
        if ((!readKeyboardRegister(TCA8418_REG_KEY_LCK_EC, count) &&
             !readKeyboardRegister(TCA8418_REG_KEY_LCK_EC, count)) || (count & 0x0f) > 10) {
            HAL::detail::adv.failed = true;
            return;
        }
        m_pendingAtG0 = count & 0x0f;
    } else if (m_pendingAtG0 && HAL::detail::adv.consumed) {
        // Only a dequeued event advances the guard against pre-G0 input.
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
    if (isKeyPressed(Key::ESCAPE) && (g0 || !m_queuedAtG0)) {
        pushEvent({EventType::KeyDown, Key::ESCAPE, 0, modifiers});
        cancelRepeat();
    }
    // Track the physical state through the last pre-G0 event, but never
    // dispatch its navigation, a second Back, or a repeat into the new scene.
    if (g0 || m_queuedAtG0) {
        cancelRepeat();
        return;
    }
    for (uint16_t i = 1; i < KEY_COUNT; ++i) {
        const auto key = (uint8_t)i;
        const char ch = (key >= 32 && key < 127) ? (char)key : 0;
        if (isKeyReleased(key)) {
            pushEvent({EventType::KeyUp, key, ch, modifiers});
            if (key == m_repeatKey) cancelRepeat();
        } else if (key != Key::ESCAPE && isKeyPressed(key)) {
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
