// Test with a simulated keyboard, clock and display. Run with ASan and UBSan.
#include <cardgfx.h>
#include <M5Cardputer.h>
#include "dice_scene.h"
#include "sources_scene.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <iterator>
#include <string>

using namespace CardGFX;

static uint16_t display[SCREEN_H][SCREEN_W];
static unsigned transfers;
static unsigned transferredPixels;

namespace CardGFX::HAL {
bool init(uint8_t, uint8_t) { return true; }
void clear(uint16_t color) {
    for (auto& row : display) std::fill_n(row, SCREEN_W, color);
}
void pushRegion(int16_t x, int16_t y, uint16_t w, uint16_t h, const uint16_t* buffer) {
    assert(x >= 0 && y >= 0 && x + w <= SCREEN_W && y + h <= SCREEN_H);
    ++transfers;
    transferredPixels += w * h;
    for (int r = 0; r < h; ++r) std::copy_n(buffer + r * w, w, display[y+r] + x);
}
}

static void clipping() {
    Canvas c;
    assert(c.create(8, 7));
    c.drawHLine(9, 0, 4, 1);
    c.drawVLine(0, 8, 4, 1);
    c.drawRect(20, 1, 3, 3, 1);
    c.drawRect(2, 20, 3, 3, 1);
    assert(!c.isDirty());
    c.drawHLine(-2, 6, 4, 2);
    c.drawVLine(7, -1, 4, 3);
    c.drawVLine(1, 6, 50, 4);
    c.drawHLine(6, 1, 50, 5);
    assert(c.getPixel(0, 6) == 2 && c.getPixel(1, 6) == 4);
    assert(c.getPixel(7, 0) == 3 && c.getPixel(7, 1) == 5);
    assert(c.getPixel(2, 6) == 0 && c.getPixel(0, 2) == 0);
    c.clearDirty();
    c.drawText(0, 0, "X\n", 6);
    assert(!c.dirtyRect().empty());
    // Oversized grid cells can position the cursor outside the widget.
    Grid grid;
    grid.setBounds({0, 0, 8, 7});
    grid.setFocused(true);
    grid.setCursor(2, 0);
    grid.onDraw(c, Themes::Dark);
    grid.setCursor(0, 2);
    grid.onDraw(c, Themes::Dark);
}

static void roundedRectangles() {
    Canvas c;
    assert(c.create(16, 16));
    for (int w : {1, 2, 5, 6, 7, 10}) {
        for (int h : {1, 2, 5, 6, 7, 10}) {
            c.fill(0);
            c.clearDirty();
            c.fillRoundRect(3, 3, w, h, 100, 1);  // clamp to the maximum radius
            const auto bounds = c.dirtyRect();
            assert(bounds.x == 3 && bounds.y == 3 && bounds.w == w && bounds.h == h);
            for (int y = 0; y < c.height(); ++y) {
                for (int x = 0; x < c.width(); ++x) {
                    auto pixel = c.getPixel(x, y);
                    if (!bounds.contains(x, y)) assert(!pixel);
                    else {
                        assert(pixel == c.getPixel(5 + w - x, y));
                        assert(pixel == c.getPixel(x, 5 + h - y));
                        if (x == 3 + w / 2 || y == 3 + h / 2) assert(pixel);
                    }
                }
            }
        }
    }
    c.fill(0);
    c.fillRoundRect(-3, -3, 6, 6, 3, 1);
    assert(c.getPixel(0, 0) && !c.getPixel(2, 2) && !c.getPixel(3, 0));
}

static void largeGrid() {
    Bounds cells[17 * 16]{};
    Layout::grid(cells, 17, 16, 5, 5, 0, 0);
    for (int i = 0; i < 17 * 16; ++i) {
        assert(cells[i].x == i % 17 * 5 && cells[i].y == i / 17 * 5);
        assert(cells[i].w == 5 && cells[i].h == 5);
    }
}

static void focus() {
    FocusChain chain;
    List a, b, c;
    assert(chain.add(&a) && chain.add(&b) && chain.add(&c));
    chain.focusWidget(&b);
    chain.remove(&a);
    assert(chain.focused() == &b && b.isFocused() && !c.isFocused());
    chain.remove(&b);
    assert(chain.focused() == &c && c.isFocused());
    c.setVisible(false);
    chain.focusNext();
    assert(!chain.focused() && !c.isFocused());
    c.setVisible(true);
    chain.focusPrev();
    assert(chain.focused() == &c && c.isFocused());
}

static void listScrolling() {
    // Exercise the library's scrolling renderer independently of DiePicker.
    List list;
    list.setBounds({0, 0, SCREEN_W, 112});
    list.setScale(2);
    list.setItemHeight(15);
    for (auto sides : DiceScene::DICE_SIDES)
        list.addItem(("d" + std::to_string(sides)).c_str());
    list.setFocused(true);
    Canvas panel;
    assert(panel.create(list.bounds().w, list.bounds().h));
    auto large = Themes::Dark;
    large.fontScaleMd = 2;
    auto expectRow = [&](const Theme& style, int row, int height) {
        list.onDraw(panel, style);
        for (int y = 1; y < panel.height() - 1; ++y) {
            bool highlighted = (y - 1) / height == row;
            assert((panel.getPixel(2, y) == style.accent) == highlighted);
        }
    };

    // All seven enlarged labels fit at the explicit row height.
    for (int i = 0; i < 6; ++i) {
        assert(list.onInput({EventType::KeyDown, '.'}));
    }
    assert(list.selected() == 6);
    expectRow(Themes::Dark, 6, 15);
    // With automatic row heights only six large rows fit. Scroll to d100.
    list.setScale(0);
    list.setItemHeight(0);
    expectRow(large, 5, 18);
    // Resizing the font should restore the full list without another key.
    expectRow(Themes::Dark, 6, 11);
    expectRow(large, 5, 18);
    list.setSelected(0);
    expectRow(large, 0, 18);
    list.scrollToBottom();
    expectRow(large, 5, 18);

    // A per-list scale overrides the theme. Explicit row heights still win.
    list.setScale(2);
    expectRow(Themes::Dark, 5, 18);
    list.setItemHeight(24);
    expectRow(Themes::Dark, 3, 24);
    list.setItemHeight(0);
    expectRow(Themes::Dark, 5, 18);
    list.setScale(0);
    expectRow(Themes::Dark, 6, 11);
}

static void repeat() {
    auto& state = M5Cardputer.Keyboard.state;
    InputManager keys;
    state.word = {'.'};
    keys.poll();
    assert(keys.nextEvent().isDown());
    delay(KEY_REPEAT_DELAY_MS-1);
    keys.poll();
    assert(!keys.hasEvents());
    delay(1);
    keys.poll();
    assert(keys.nextEvent().isRepeat());
    delay(KEY_REPEAT_RATE_MS);
    keys.poll();
    assert(keys.nextEvent().isRepeat());
    // The pressed-key count stays constant. The previous key must still be released.
    state.word = {'p'};
    keys.poll();
    assert(keys.isKeyReleased('.') && keys.isKeyPressed('p'));
    keys.clearEvents();
    delay(500);
    keys.poll();
    assert(!keys.hasEvents());
    state.word.clear();
    state.hid_keys = {0x28}; // Enter
    keys.poll();
    keys.clearEvents();
    delay(500);
    keys.poll();
    assert(!keys.hasEvents());
    state = {};
}

struct Paint : Widget {
    uint16_t color = 1;
    void onDraw(Canvas& canvas, const Theme&) override {
        canvas.fill(color);
        canvas.drawRect(0, 0, bounds().w, bounds().h, color + 1);
    }
};

struct TestScene : Scene {
    int ticks = 0;
    bool onInput(const InputEvent& event) override {
        if (!event.isDown() || event.key != Key::ESCAPE) return false;
        scenes().pop();
        return true;
    }
    void onTick(uint32_t) override { ++ticks; }
    void onDrawOverlay(Canvas& fb, const Theme&) override { fb.fill(0xFFFF); }
};

static void diceControls() {
    Scene* menu = scenes().active();
    DiceScene dice;
    dice.setup();
    assert(scenes().push(&dice));
    CardGFX::tick();

    auto tap = [](char key, bool g0 = false) {
        auto& state = M5Cardputer.Keyboard.state;
        if (key == Key::ENTER) state.hid_keys = {0x28};
        else state.word = {key};
        M5Cardputer.BtnA.pressed = g0;
        CardGFX::tick();
        state = {};
        M5Cardputer.BtnA.pressed = false;
        CardGFX::tick();
    };
    auto expectList = [&] {
        assert(scenes().active() == &dice && dice.selectingDie);
        assert(!dice.animFrames && !dice.hasResult && dice.diceList.isFocused());
    };
    auto finishRoll = [&](uint16_t expected) {
        assert(dice.animFrames && dice.hasResult && !dice.selectingDie);
        for (int i = 0; i < DiceScene::ANIM_TOTAL; ++i) CardGFX::tick();
        assert(!dice.animFrames && dice.lastResult == expected);
        const auto count = transfers;
        CardGFX::tick();
        assert(transfers == count);
    };

    constexpr uint16_t sizes[] = {4, 6, 8, 10, 12, 20, 100};
    assert(dice.diceList.itemCount() == std::size(sizes));
    for (size_t index = 0; index < std::size(sizes); ++index) {
        const auto sides = sizes[index];
        if (index) tap('.');
        assert(dice.diceList.selected() == index);
        assert(dice.diceList.getItem(index) == "d" + std::to_string(sides));
        // At x=13 even the narrow end of the angled highlight spans the
        // entire selected row. All seven rows must stay visible.
        for (int y = 0; y < UI::BODY; ++y) {
            const int top = 2 + 15 * index;
            assert((display[UI::BAR + y][13] == theme().accent) == (y >= top && y < top + 15));
        }
        hardwareWords = {0};
        tap(Key::ENTER);
        assert(dice.selectedDie == index);
        finishRoll(1);

        // Reroll. Reject the first out-of-range word, then accept the
        // largest in-range word, which must produce the top face.
        const uint32_t limit = UINT32_MAX - UINT32_MAX % sides;
        hardwareWords = {limit, limit - 1};
        tap(Key::ENTER);
        finishRoll(sides);
        tap(Key::SPACE);
        expectList();
    }

    tap(Key::ENTER);
    assert(dice.animFrames);
    tap(Key::SPACE);
    expectList();

    tap(Key::ENTER);
    assert(dice.animFrames);
    const auto reads = hardwareReads;
    tap(Key::ENTER, true);  // G0 and a fresh Enter in the same frame.
    expectList();
    assert(hardwareReads == reads);
    tap(Key::ENTER);
    finishRoll(1);
    tap(Key::ENTER, true);
    expectList();
    tap(Key::ENTER, true);
    assert(scenes().active() == menu);
}

static void rendering() {
    assert(CardGFX::init());
    Scene menu;
    Paint widget;
    widget.setBounds({10, 30, 20, 25});
    assert(menu.addWidget(&widget));
    assert(scenes().push(&menu));
    CardGFX::tick();
    assert(display[30][10] == 2 && display[31][11] == 1);
    assert(display[31][30] == theme().bgPrimary);
    auto count = transfers;
    CardGFX::tick();
    assert(transfers == count);
    transferredPixels = 0;
    widget.color = 3;
    widget.markDirty();
    CardGFX::tick();
    assert(display[31][12] == 3 && transferredPixels == 20 * 25);
    Paint upper;
    upper.setBounds({15, 35, 10, 10});
    upper.color = 5;
    assert(menu.addWidget(&upper));
    CardGFX::tick();
    widget.markDirty();
    CardGFX::tick();
    assert(display[38][18] == 5);
    menu.removeWidget(&upper);
    CardGFX::tick();
    assert(display[38][18] == 3);
    widget.setPosition(-5, -1);
    CardGFX::tick();
    assert(display[0][0] == 3 && display[0][14] == 4);
    assert(display[31][12] == theme().bgPrimary);
    widget.setVisible(false);
    CardGFX::tick();
    assert(display[0][0] == theme().bgPrimary);
    setTheme(Themes::Light);
    CardGFX::tick();
    assert(display[0][0] == Themes::Light.bgPrimary);
    setTheme(Themes::Dark);

    TestScene sensitive;
    assert(scenes().push(&sensitive, Transition::None));
    CardGFX::tick();
    assert(display[60][90] == 0xFFFF);
    auto& state = M5Cardputer.Keyboard.state;
    state.fn = true;
    CardGFX::tick();
    int ticks = sensitive.ticks;
    bool staleCommand = false;
    assert(input().bind('y', Mod::NONE, 1, [&]() { staleCommand = true; return true; }));
    state.word = {'`', 'y'};
    state.hid_keys = {0x28};
    M5Cardputer.BtnA.pressed = true;
    CardGFX::tick();
    assert(scenes().active() == &menu && sensitive.ticks == ticks);
    assert(!input().hasEvents() && !staleCommand);
    input().clearBindings();
    for (auto& row : display) for (auto pixel : row) assert(pixel == theme().bgPrimary);
    M5Cardputer.BtnA.pressed = false;
    state = {};
    CardGFX::tick();

    for (auto transition : {Transition::SlideLeft, Transition::SlideRight, Transition::FadeBlack}) {
        assert(scenes().push(&sensitive, transition));
        CardGFX::tick();
        assert(scenes().isTransitioning());
        if (transition == Transition::SlideLeft) {
            assert(display[0][0] != 0xFFFF && display[0][SCREEN_W-1] == 0xFFFF);
        } else if (transition == Transition::SlideRight) {
            assert(display[0][0] == 0xFFFF && display[0][SCREEN_W-1] != 0xFFFF);
        } else {
            assert(display[0][0] != 0xFFFF);
        }
        for (int i = 0; i < 8; i++) CardGFX::tick();
        assert(!scenes().isTransitioning() && display[0][0] == 0xFFFF);
        scenes().pop();
        assert(display[0][0] == 0);
        CardGFX::tick();
    }

    diceControls();
    scenes().pop();
    CardGFX::tick();
    assert(display[50][50] == theme().bgPrimary);
    CardGFX::shutdown();
    assert(display[50][50] == 0 && scenes().empty());
}

static void relayTiming() {
    constexpr ImuReport accel{true, true, false}, gyro{true, false, true}, quiet{true, false, false};
    RelayHistory history;
    // Cross the millisecond wrap between two reports in the same interval.
    constexpr uint32_t t = UINT32_MAX - 90;
    assert(history.observe(t, accel, false));
    assert(!history.observe(t + 199, gyro, false) && !history.active());
    assert(history.observe(t + 200, accel, false));
    assert(history.slots[0] == 3 && history.pending == 1 && history.phase == 0);
    assert(!history.observe(t + 266, quiet, false));
    assert(history.observe(t + 267, quiet, false));
    assert(!history.observe(t + 333, quiet, false));
    assert(history.observe(t + 334, quiet, false));

    // Only the interval we actually sampled may light up after a late frame.
    assert(history.observe(t + 850, gyro, false));
    assert(history.phase == 50 && history.stripe == 4 && history.pending == 2);
    const uint8_t expected[] = {0, 0, 1, 3, 0, 0};
    assert(std::equal(std::begin(expected), std::end(expected), history.slots));
    assert(history.observe(t + 1800, quiet, false));
    assert(history.slots[4] == 2 && history.active() == 2);
    assert(!history.observe(t + 1870, quiet, false)); // Static echo, no flight.
    assert(history.observe(t + 2000, quiet, false));
    assert(history.observe(t + 2200, accel, false));
    assert(!history.active() && history.stripe == 0);
    assert(!history.observe(t + 3600, quiet, false));
    assert(!history.active() && !history.pending); // More than six intervals elapsed.

    // Disabling drops even a partial interval. Re-enable with a clean clock.
    assert(!history.observe(t + 3650, accel, false));
    assert(history.observe(t + 3690, {}, false));
    assert(!history.enabled && !history.pending && !history.active());
    assert(history.observe(t + 3700, gyro, true));
    assert(history.observe(t + 3900, quiet, true));
    assert(history.active() == 2);
    assert(!history.observe(t + 4900, quiet, true));
    assert(history.observe(t + 5100, quiet, true) && !history.active());
}

int main() {
    relayTiming();
    clipping();
    roundedRectangles();
    largeGrid();
    focus();
    listScrolling();
    repeat();
    rendering();
    puts("CardGFX tests passed");
}
