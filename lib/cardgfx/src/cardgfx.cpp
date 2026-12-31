#include "cardgfx.h"
#include <Arduino.h>

namespace CardGFX {

// ── Singletons ───────────────────────────────────────────────────

static SceneManager  s_sceneManager;
static InputManager  s_inputManager;
static Canvas        s_framebuffer;
static Theme         s_activeTheme = Themes::Dark;
static uint32_t      s_lastTickMs = 0;
static bool          s_initialized = false;
static const char*   s_initError = nullptr;

// ── Public API ───────────────────────────────────────────────────

bool init(uint8_t rotation, uint8_t brightness) {
    if (s_initialized) return true;

    // 1. Initialize display hardware
    if (!HAL::init(rotation, brightness)) {
        s_initError = HAL::initError();
        return false;
    }

    // 2. Initialize input
    if (!s_inputManager.init()) {
        s_initError = "Keyboard init failed";
        return false;
    }

    // 3. Allocate the framebuffer once.
    if (!s_framebuffer.create(SCREEN_W, SCREEN_H, true)) {
        s_initError = "Framebuffer allocation failed";
        return false;
    }
    s_framebuffer.fill(s_activeTheme.bgPrimary);

    // 4. Set initial tick time
    s_lastTickMs = millis();

    s_initError = nullptr;
    s_initialized = true;
    return true;
}

const char* initError() { return s_initError; }

uint32_t tick() {
    if (!s_initialized) return 0;

    // Calculate delta time
    uint32_t now = millis();
    uint32_t dt = now - s_lastTickMs;
    s_lastTickMs = now;

    // 1. Poll input
    s_inputManager.poll();
    // Never tick a sender or dispatch an incomplete input snapshot on failure.
    if (HAL::keyboardFailed()) return 0;

    // 2. Route input before ticking and repainting the active scene.
    s_sceneManager.processFrame(dt, s_inputManager, s_framebuffer, s_activeTheme);

    // 3. Frame rate limiting
    uint32_t elapsed = millis() - now;
    if (elapsed < FRAME_TIME_MS) {
        delay(FRAME_TIME_MS - elapsed);
    }

    return dt;
}

void shutdown() {
    s_inputManager.shutdown();
    HAL::clear();
    // Volatile writes keep the wipe observable even immediately before free().
    volatile uint16_t* pixels = s_framebuffer.buffer();
    for (size_t i = 0; i < (size_t)s_framebuffer.width() * s_framebuffer.height(); ++i) {
        pixels[i] = 0;
    }
    s_framebuffer.destroy();
    s_sceneManager = SceneManager{};
    s_inputManager = InputManager{};
    s_initialized = false;
}

SceneManager& scenes() { return s_sceneManager; }
InputManager& input()  { return s_inputManager; }
const Theme& theme()   { return s_activeTheme; }

void setTheme(const Theme& theme) {
    s_activeTheme = theme;
    if (auto* active = s_sceneManager.active()) active->invalidate();
}

} // namespace CardGFX
