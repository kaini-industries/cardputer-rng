# CardGFX

CardGFX provides widgets, keyboard input and scene management for the Cardputer's 240×135 display.

## Rendering

CardGFX allocates one RGB565 framebuffer at startup. Each widget draws through a clipped view into that buffer. Use the canvas drawing methods within `onDraw()` and let the view expire when the callback returns. Rows of a view can be farther apart in memory than the widget width.

The renderer transfers the bounding rectangle of the changed pixels. It sends full-width strips in one transfer and narrower regions one row at a time. Static frames generate no display traffic.

- Call `markDirty()` when a custom widget changes.
- Call `invalidateOverlay()` on each animation step and paint the old and new overlay area in `onDrawOverlay()`.
- Call `invalidate()` to repaint the entire scene. Scene changes, theme changes and widget layout changes do this automatically.

## Architecture

```
Application Layer           ← Your game / app code
Scene Manager               ← Screen states & transitions
Widget System               ← Composable UI components
Layout Engine + Theme       ← Positioning + visual config
Canvas Layer                ← RGB565 framebuffer and clipped views
Input Manager               ← Keyboard event routing
Display HAL                 ← Wraps M5GFX / LovyanGFX
```

## Quick Start

```cpp
#include <cardgfx.h>
using namespace CardGFX;

class MyScene : public Scene {
public:
    MyScene() : Scene("main") {}
    Label hello;

    void setup() {
        hello.setText("Hello Cardputer!");
        hello.setBounds({10, 50, 220, 20});
        hello.setAlign(Label::Align::Center);
        hello.setScale(2);
        addWidget(&hello);
    }

    void onEnter() override {}
};

MyScene mainScene;

void setup() {
    if (!CardGFX::init()) return;
    mainScene.setup();
    CardGFX::scenes().registerScene(&mainScene);
    CardGFX::scenes().push(&mainScene);
}

void loop() {
    CardGFX::tick();
}
```

## Built-in Widgets

| Widget      | Description                              |
|-------------|------------------------------------------|
| `Label`     | Static/dynamic text with alignment       |
| `TextInput` | Keyboard text entry with cursor + blink  |
| `List`      | Scrollable list with selection. Use `setScale(2)` for larger text or `setScale(0)` for the theme font size. |
| `Grid`      | 2D navigable grid (chessboard, menus)    |
| `Modal`     | Overlay dialog with buttons              |
| `StatusBar` | Slim bar with left/center/right segments |
| `Bitmap`    | Static image (1-bit or RGB565)           |

## Theming

The built-in themes are `Themes::Dark`, `Themes::Light` and `Themes::HighContrast`. Create custom themes as static const `Theme` structs.

```cpp
CardGFX::setTheme(Themes::Dark);
```

## Scene Management

Scenes use a push/pop stack. A stack change calls `onExit()` on the outgoing scene and `onEnter()` on the incoming one. The panel clears and the new scene repaints from a clean background. Use `Transition::None` for sensitive screens. Optional slides and fades animate only the incoming scene against black.

```cpp
CardGFX::scenes().push(&gameScene);
CardGFX::scenes().push(&settingsScene, Transition::SlideLeft);
CardGFX::scenes().pop(Transition::SlideRight);
```

## Input

On the ADV, startup checks the TCA8418 matrix and key interrupt configuration. If `CardGFX::init()` fails, `CardGFX::initError()` gives the reason. The application can report that message on the display or serial console.

Each frame processes input before tick callbacks. Key bindings run first, followed by the focused widget and the scene. A scene change discards the remaining queued events and cancels repeat. G0 and Fn + backtick both generate Escape. Simultaneous Escape sources produce a single press.

The RNG app calls `InputManager::setBackKey` to map the top-left backtick key to Escape on its own. The extra mapping is off by default in other apps. Fn and backtick also trigger Escape in either press order when they overlap. Menu selection waits for both keys to come up. Holding Fn and tapping backtick again sends another Escape. Other characters and navigation commands retain their initial mapping while held, even if a modifier is released first. Use `Mod::SHIFT_KEY` for Shift bindings to avoid the M5Cardputer driver's `SHIFT` macro.

Arrow keys and the navigation shortcuts `;`, `.`, `,` and `/` repeat after 400 ms and at intervals of at least 80 ms. Repeat events carry no printable character. Selection, confirmation and cancellation require a fresh key press.

```cpp
CardGFX::input().bind(Key::ESCAPE, Mod::NONE, 1, []() {
    if (CardGFX::scenes().depth() > 1) CardGFX::scenes().pop();
    return true;
});
```

## Grid Widget (The Chessboard)

The `Grid` widget handles cursor navigation, cell state flags (selected, highlighted, marked), and custom cell rendering via callback.

```cpp
Grid board;
board.setCellSize(15, 15);
board.setGridSize(8, 8);
board.setCellRenderer([](Canvas& c, uint8_t col, uint8_t row,
                         int16_t cx, int16_t cy, uint8_t cw, uint8_t ch,
                         Grid::CellState state, const Theme& theme,
                         void* ctx) {
    // Draw your cell content here
});
board.setOnAction([](uint8_t col, uint8_t row) {
    // Handle Enter/Space on a cell
});
```

## Memory Budget

| Pixel storage | Size | Location |
|---------------|------|----------|
| Main framebuffer (240×135×2) | 64,800 bytes | SRAM by default |
| Widget view | No extra pixels | Shares the framebuffer |
| Transition scanline | 480 bytes | Stack during animation |

Budget separately for widget state, callbacks and the M5 drivers. The optional `CanvasPool` allocates pixel storage on acquisition and frees it on release. The scene renderer does not use it. On boards with PSRAM, set `CARDGFX_USE_PSRAM=1` to allocate the framebuffer there. Check the return value of `CardGFX::init()` before use. Calling `shutdown()` clears the panel and wipes the framebuffer before releasing it.

## Installation

Copy the `cardgfx/` folder into your PlatformIO project's `lib/` directory, or symlink it. Requires `m5stack/M5Cardputer` as a dependency.

## File Structure

```
cardgfx/
├── library.json
├── src/
│   ├── cardgfx.h              # Single-include header
│   ├── cardgfx.cpp            # Main init/tick/shutdown
│   ├── cardgfx_config.h       # Compile-time constants
│   ├── cardgfx_hal.h/.cpp     # Display hardware abstraction
│   ├── cardgfx_canvas.h/.cpp  # RGB565 surfaces and clipped views
│   ├── cardgfx_theme.h        # Theme structs + built-ins
│   ├── cardgfx_layout.h/.cpp  # Box model + positioning
│   ├── cardgfx_input.h/.cpp   # Keyboard + event routing
│   ├── cardgfx_widget.h/.cpp  # Widget base + focus chain
│   ├── cardgfx_scene.h/.cpp   # Scene stack + transitions
│   └── widgets/
│       ├── label.h
│       ├── text_input.h
│       ├── list.h
│       ├── grid.h
│       ├── modal.h
│       ├── status_bar.h
│       └── bitmap.h
└── examples/
    └── chess_demo/
        └── chess_demo.ino
```

## License

MIT
