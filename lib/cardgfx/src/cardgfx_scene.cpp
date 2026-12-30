#include "cardgfx_scene.h"
#include <cstring>
#include <algorithm>

namespace CardGFX {

// ── Scene ────────────────────────────────────────────────────────

Scene::Scene(const char* name) : m_name(name) {}

bool Scene::addWidget(Widget* widget, bool focusable) {
    if (!widget || m_widgetCount >= MAX_WIDGETS_PER_SCENE) return false;

    // Check for duplicates
    for (uint8_t i = 0; i < m_widgetCount; i++) {
        if (m_widgets[i] == widget) return false;
    }

    if (focusable && !m_focusChain.add(widget)) return false;
    m_widgets[m_widgetCount++] = widget;
    invalidate();
    return true;
}

void Scene::removeWidget(Widget* widget) {
    if (!widget) return;
    m_focusChain.remove(widget);

    for (uint8_t i = 0; i < m_widgetCount; i++) {
        if (m_widgets[i] == widget) {
            for (uint8_t j = i; j < m_widgetCount - 1; j++) {
                m_widgets[j] = m_widgets[j + 1];
            }
            m_widgetCount--;
            m_widgets[m_widgetCount] = nullptr;
            invalidate();
            return;
        }
    }
}

Widget* Scene::widgetById(uint8_t id) {
    for (uint8_t i = 0; i < m_widgetCount; i++) {
        if (m_widgets[i]->id() == id) return m_widgets[i];
    }
    return nullptr;
}

void Scene::tickWidgets(uint32_t dt_ms) {
    for (uint8_t i = 0; i < m_widgetCount; i++) {
        if (m_widgets[i]->isVisible()) {
            m_widgets[i]->onTick(dt_ms);
        }
    }
}

void Scene::drawWidgets(Canvas& framebuffer, const Theme& theme) {
    m_focusChain.refresh();
    // Movement or hiding can expose the background or other widgets.
    for (uint8_t i = 0; i < m_widgetCount; ++i) {
        if (m_widgets[i]->layoutDirty()) m_repaint = true;
    }
    if (m_repaint) framebuffer.fill(theme.bgPrimary);

    for (uint8_t i = 0; i < m_widgetCount; ++i) {
        Widget* w = m_widgets[i];
        const Rect bounds = w->bounds().toRect();
        // Repaint overlapping later widgets to preserve their stacking order.
        const bool exposed = framebuffer.isDirty() && bounds.intersects(framebuffer.dirtyRect());
        if (w->isVisible() && (m_repaint || w->isDirty() || exposed)) {
            Canvas view(framebuffer, bounds);
            if (view.valid()) {
                view.fill(theme.bgPrimary);
                w->onDraw(view, theme);
                framebuffer.markDirty(bounds);
            }
        }
        w->clearDirty();
    }
    m_repaint = false;
    if (m_overlayDirty || framebuffer.isDirty()) {
        m_overlayDirty = false;
        onDrawOverlay(framebuffer, theme);
    }
}

bool Scene::routeInput(const InputEvent& event) {
    m_focusChain.refresh();
    // First, try the focused widget
    Widget* focused = m_focusChain.focused();
    if (focused && focused->isVisible() && focused->onInput(event)) {
        return true;
    }

    // Tab to change focus
    if (focused && event.isDown() && event.key == Key::TAB) {
        if (event.hasShift()) {
            m_focusChain.focusPrev();
        } else {
            m_focusChain.focusNext();
        }
        return true;
    }

    // Fall through to scene handler
    return onInput(event);
}

// ── Scene Manager ────────────────────────────────────────────────

SceneManager::SceneManager() = default;

bool SceneManager::registerScene(Scene* scene) {
    if (!scene || m_registeredCount >= MAX_SCENES_REGISTERED) return false;
    m_registered[m_registeredCount++] = scene;
    return true;
}

bool SceneManager::push(Scene* scene, Transition transition) {
    if (!scene || m_stackDepth >= MAX_SCENE_STACK) return false;

    // Exit current scene
    if (m_stackDepth > 0) {
        m_stack[m_stackDepth - 1]->onExit();
    }

    // Push new scene
    m_stack[m_stackDepth++] = scene;
    activateScene(transition);
    return true;
}

bool SceneManager::pushByName(const char* name, Transition transition) {
    Scene* scene = findByName(name);
    if (!scene) return false;
    return push(scene, transition);
}

Scene* SceneManager::pop(Transition transition) {
    if (m_stackDepth == 0) return nullptr;

    Scene* popped = m_stack[--m_stackDepth];
    popped->onExit();
    m_stack[m_stackDepth] = nullptr;

    activateScene(transition);
    return popped;
}

bool SceneManager::replace(Scene* scene, Transition transition) {
    if (!scene) return false;
    if (m_stackDepth > 0) {
        m_stack[m_stackDepth - 1]->onExit();
        m_stack[m_stackDepth - 1] = scene;
    } else {
        m_stack[m_stackDepth++] = scene;
    }
    activateScene(transition);
    return true;
}

Scene* SceneManager::active() const {
    if (m_stackDepth == 0) return nullptr;
    return m_stack[m_stackDepth - 1];
}

Scene* SceneManager::findByName(const char* name) const {
    if (!name) return nullptr;
    for (uint8_t i = 0; i < m_registeredCount; i++) {
        if (strcmp(m_registered[i]->name(), name) == 0) {
            return m_registered[i];
        }
    }
    return nullptr;
}

void SceneManager::processFrame(uint32_t dt_ms, InputManager& input,
                                Canvas& fb, const Theme& theme) {
    Scene* current = active();
    const uint32_t revision = m_revision;
    // Allow cancellation before the scene can complete work in this frame.
    while (current && input.hasEvents() && revision == m_revision) {
        const InputEvent event = input.nextEvent();
        if (!input.processBindings(event) && revision == m_revision) {
            current->routeInput(event);
        }
    }
    if (current && revision == m_revision) {
        current->onTick(dt_ms);
        if (revision == m_revision) current->tickWidgets(dt_ms);
    }

    if (!current || revision != m_revision) {
        input.clearEvents();
        input.cancelRepeat();
        current = active();
    }
    if (!current) {
        if (m_emptyRepaint) {
            fb.fill(theme.bgPrimary);
            fb.pushToScreen(0, 0);
            m_emptyRepaint = false;
        }
        return;
    }

    current->drawWidgets(fb, theme);
    if (m_transitioning) updateTransition(dt_ms, fb);
    if (!m_transitioning) fb.pushToScreen(0, 0);
}

void SceneManager::activateScene(Transition t) {
    ++m_revision;
    m_emptyRepaint = empty();
    m_transitioning = !empty() && t != Transition::None;
    m_transitionType = t;
    m_transitionTime = 0;
    // Wipe the panel immediately. No transition may reuse outgoing pixels.
    HAL::clear();
    if (Scene* incoming = active()) {
        incoming->invalidate();
        incoming->onEnter();
    }
}

void SceneManager::updateTransition(uint32_t dt_ms, Canvas& fb) {
    m_transitionTime += dt_ms;
    if (m_transitionTime >= m_transitionDuration || fb.width() > SCREEN_W) {
        m_transitioning = false;
        fb.markAllDirty();
        return;
    }

    // Transform the new scene one scanline at a time, leaving the original
    // framebuffer intact. The final frame can be pushed without recomputing it.
    uint16_t line[SCREEN_W];
    const int width = fb.width();
    const int visible = width * m_transitionTime / m_transitionDuration;
    const uint32_t alpha = 255 * m_transitionTime / m_transitionDuration;
    for (uint16_t y = 0; y < fb.height(); ++y) {
        const auto* src = fb.row(y);
        if (m_transitionType == Transition::FadeBlack) {
            for (int x = 0; x < width; ++x) {
                const uint16_t pixel = src[x];
                const auto r = (pixel >> 11) * alpha / 255;
                const auto g = ((pixel >> 5) & 63) * alpha / 255;
                const auto b = (pixel & 31) * alpha / 255;
                line[x] = (r << 11) | (g << 5) | b;
            }
        } else {
            std::fill_n(line, width, 0);
            if (m_transitionType == Transition::SlideLeft) {
                std::copy_n(src, visible, line + width - visible);
            } else {
                std::copy_n(src + width - visible, visible, line);
            }
        }
        HAL::pushRegion(0, y, width, 1, line);
    }
    fb.clearDirty();
}

} // namespace CardGFX
