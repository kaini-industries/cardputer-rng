// Integrated simulated gameplay with the shipping keyboard reader. See check_host.py.
#include "main.cpp"
#include <cardgfx_adv_keyboard.h>
#include <esp_random.h>
#include <utility/Keyboard/KeyboardReader/IOMatrix.h>
#include <array>
#include <cassert>
#include <cstdio>
#include <algorithm>

void IOMatrixKeyboardReader::begin() {}
void IOMatrixKeyboardReader::update() {}

using Screen = std::array<uint16_t, SCREEN_W * SCREEN_H>;
static Screen panel, initialMenu[3], dieList[7], coinBlank;
static int frames, irqEvents, fullComparisons, coinCount, dieCount, keyCount, cancels, calls, g0s, clears;
namespace CardGFX::HAL {
bool init(uint8_t, uint8_t) { M5Cardputer.begin(false); return AdvKeyboardReader::install(); }
void clear(uint16_t c) { ++clears; panel.fill(c); }
void pushRegion(int16_t x, int16_t y, uint16_t w, uint16_t h, const uint16_t* src) {
    ++calls;
    assert(x >= 0 && y >= 0 && x + w <= SCREEN_W && y + h <= SCREEN_H && w && h);
    for (int i = 0; i < h; ++i) std::copy_n(src + i * w, w, panel.begin() + (y+i) * SCREEN_W + x);
}
}
constexpr int enter = 67, space = 68, up = 57, down = 58, prevPg = 54, nextPg = 64;
constexpr int fn = 3, grave = 1, u = 36, y = 32, n = 44;
void stepFrame(int count = 1) {
    while (count--) {
        const auto pending = M5Cardputer.In_I2C.fifo.size();
        auto start = millis();
        ++frames;
        M5.Imu.mask = frames % 4;
        M5.Imu.data.accel.x = float(frames&127);
        loop();
        assert(M5.Imu.updates == unsigned(frames));
        assert(M5Cardputer.In_I2C.fifo.size() == (pending ? pending - 1 : 0));
        assert(millis() - start == FRAME_TIME_MS);
        assert(running && scenes().active() && !input().hasEvents() && Serial.sent.empty());
        assert(scenes().depth() == (scenes().active() == &menuScene ? 1 : 2));
    }
}
void compare(const Screen& saved) { assert(!scenes().isTransitioning() && panel == saved); ++fullComparisons; }
void enqueue(std::initializer_list<int> events) {
    auto& fifo = M5Cardputer.In_I2C.fifo;
    assert(keyboardInterrupt && fifo.empty() && events.size() <= 10);
    for (int code : events) { fifo.push_back(code > 0 ? code | 0x80 : -code); ++irqEvents; }
    keyboardInterrupt(keyboardContext);
}
void burst(std::initializer_list<int> events) { enqueue(events); stepFrame(events.size()); }
void tap(int key) { burst({key,-key}); }
void g0(int held=2) {
    ++g0s;
    M5Cardputer.BtnA.pressed=true; stepFrame(held);
    M5Cardputer.BtnA.pressed=false; stepFrame();
}
void escape() { tap(grave); }
void bootToMenu() {
    setup();
    // A navigation key used to skip must not repeat into the menu.
    burst({down});
    stepFrame(KEY_REPEAT_DELAY_MS / FRAME_TIME_MS + 1);
    burst({-down});
    assert(scenes().active() == &menuScene && menuScene.menuList.selected() == 0);
}
void baselines() {
    initialMenu[0]=panel;
    tap(down); initialMenu[1]=panel;
    tap(enter); stepFrame(8); assert(scenes().active()==&coinScene); coinBlank=panel;
    g0(); stepFrame(8); compare(initialMenu[1]);
    tap(down); initialMenu[2]=panel;
    tap(enter); stepFrame(8); assert(scenes().active()==&diceScene);
    for(int i=0; i<7; i++) {
        if(i) tap(down);
        assert(diceScene.diceList.selected()==i);
        dieList[i]=panel;
    }
    for(int i=5;i>=0;i--) { tap(up); compare(dieList[i]); }
    escape(); stepFrame(8); compare(initialMenu[2]);
    burst({up,-up,up,-up}); compare(initialMenu[0]);
}
void repeat() {
    burst({down,-down,down,-down,enter,-enter}); stepFrame(6); compare(dieList[0]);
    clockMs = UINT32_MAX - 205; // first repeat must cross the 32-bit wrap
    const auto start = millis();
    burst({down}); compare(dieList[1]);
    stepFrame(12); compare(dieList[1]);
    stepFrame(); compare(dieList[2]);
    printf("First repeated navigation after %u ms, subsequent intervals", uint32_t(millis()-start-FRAME_TIME_MS));
    for(int i=3;i<=6;i++) {
        const auto t=millis();
        stepFrame(2); compare(dieList[i-1]);
        stepFrame(); compare(dieList[i]); printf(" %u", uint32_t(millis()-t));
    }
    puts(" ms");
    stepFrame(300); compare(dieList[6]); burst({-down});
    burst({fn,up,-fn}); stepFrame(40); compare(dieList[0]); burst({-up});
    // A held menu key shouldn't repeat into a newly opened list.
    g0(); stepFrame(8); compare(initialMenu[2]);
    burst({down,enter,-enter}); stepFrame(40); compare(dieList[0]); burst({-down});
    g0(); stepFrame(8); compare(initialMenu[2]);
    burst({up,-up,up,-up}); compare(initialMenu[0]);
}
void coin(int i) {
    burst({down,-down,enter,-enter,enter,-enter,enter,-enter});
    assert(scenes().active()==&coinScene && coinScene.hasResult && coinScene.animFrames && hardwareWords.empty());
    ++coinCount;
    if(i%2) {
        stepFrame(12); assert(!coinScene.animFrames && panel != coinBlank);
        auto reads=hardwareReads;
        burst({enter}); stepFrame(20); burst({-enter}); assert(hardwareReads==reads+1);
        ++coinCount;
    }
    // Back during a flip, with overlapping Enter consumed before releasing Escape.
    burst({fn,grave,enter,-enter,-grave,-fn}); stepFrame(8); compare(initialMenu[1]);
    tap(enter); stepFrame(7); compare(coinBlank);
    g0(); stepFrame(8); compare(initialMenu[1]);
}
void dice(int i) {
    assert(diceScene.diceList.selected()==0);
    burst({down,-down,enter,-enter,enter,-enter}); ++dieCount;
    assert(scenes().active()==&diceScene && diceScene.animFrames && diceScene.selectedDie==0);
    burst({space,enter,-enter,-space}); stepFrame(8); compare(dieList[0]);
    for(int j=0;j<7;++j) {
        if(j) tap(down);
        compare(dieList[j]);
        const int high=DiceScene::DICE_SIDES[j];
        hardwareWords={UINT32_MAX,uint32_t(high-1)};
        burst({enter,-enter,enter,-enter,enter,-enter}); ++dieCount;
        assert(diceScene.selectedDie==j && diceScene.animFrames && diceScene.lastResult==high);
        stepFrame(10); assert(!diceScene.animFrames && diceScene.hasResult && diceScene.lastResult==high);
        burst({enter,-enter}); ++dieCount;
        assert(diceScene.lastResult==1 && diceScene.animFrames);
        if((j+i)%2) g0(); else burst({space,enter,-enter,-space});
        compare(dieList[j]);
    }
    burst({up}); stepFrame(36); burst({-up}); compare(dieList[0]);
    escape(); stepFrame(8); compare(initialMenu[2]);
    burst({up,-up,up,-up}); compare(initialMenu[0]);
}
void key(int i) {
    auto old=fillCount;
    burst({enter}); stepFrame(i%8); g0();
    assert(fillCount==old+i%8); compare(initialMenu[0]); ++cancels;
    burst({-enter,enter,-enter}); stepFrame(7);
    assert(fillCount==old+i%8+8); ++keyCount;
    auto first=panel;
    burst({space,-space,space,-space,space,-space});
    auto binary=panel;
    assert(binary!=first);
    burst({nextPg}); stepFrame(30); burst({-nextPg}); assert(panel!=binary);
    auto last=panel;
    burst({nextPg,-nextPg}); compare(last);
    burst({prevPg}); stepFrame(30); burst({-prevPg}); compare(binary);
    tap(space); assert(panel!=binary && panel!=first);
    tap(space); compare(first);
    burst({u,-u,n,-n,y,-y}); compare(first);
    burst({u,-u,y,n,-n,-y}); compare(first);
    tap(enter); assert(panel!=first); stepFrame(7); ++keyCount;
    assert(fillCount==old+i%8+16);
    burst({u,-u,y}); enqueue({-y}); g0(); compare(initialMenu[0]);
}
void overlap() {
    // Two tap actions already in the FIFO before G0. Log effective scene for each frame.
    burst({down,-down,enter,-enter}); stepFrame(8); compare(coinBlank);
    enqueue({enter,-enter,enter,-enter});
    for(int j=0;j<4;j++) {
        M5Cardputer.BtnA.pressed=j<2;
        stepFrame();
        printf("Backlog frame %d: G0=%d remaining=%zu scene=%s\n", j+1,
            M5Cardputer.BtnA.pressed, M5Cardputer.In_I2C.fifo.size(), scenes().active()->name());
    }
    assert(scenes().active()==&menuScene);
    stepFrame(8); compare(initialMenu[1]);
}
int main(int argc,char** argv) {
    int rounds=argc>1?std::atoi(argv[1]):500;
    bootToMenu(); baselines(); repeat();
    for(int i=0;i<rounds;i++) {
        hardwareWords={uint32_t(i%2)}; coin(i);
        dice(i); key(i);
        assert(input().allKeysUp());
    }
    printf("PASS %d rounds, %d frames (%.1f min simulated), %d FIFO events, %d G0 presses, %d flips, %d rolls, %d completed requests, %d generation cancels, %d identical full-screen comparisons, %d panel pushes, %d clears\n", rounds,frames,frames*33./60000,irqEvents,g0s,coinCount,dieCount,keyCount,cancels,fullComparisons,calls,clears);
    overlap();
    CardGFX::shutdown(); return 0;
}
