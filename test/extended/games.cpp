#include <cardgfx.h>
#include <M5Cardputer.h>
#include "coin_scene.h"
#include "dice_scene.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <string>
using namespace CardGFX;
static std::array<uint16_t,SCREEN_W*SCREEN_H> panel{};
namespace CardGFX::HAL {
    bool init(uint8_t,uint8_t) {return true;}
    void clear(uint16_t rgb) {panel.fill(rgb);}
    void pushRegion(int16_t x,int16_t y,uint16_t w,uint16_t h,const uint16_t* data) {
        assert(x>=0 && y>=0 && x+w<=SCREEN_W && y+h<=SCREEN_H);
        for(int i=0;i<h;++i) std::copy_n(data+i*w,w,panel.begin()+(y+i)*SCREEN_W+x);
    }
}
constexpr InputEvent enter{EventType::KeyDown,Key::ENTER};
constexpr unsigned sizes[]{4,6,8,10,12,20,100};
constexpr uint64_t domain=1ULL<<32;
static void checkMapping() {
    CoinScene coin;
    coin.setup();
    unsigned heads=0,tails=0;
    for(unsigned i=0;i<65536;++i) for(auto word:{i,UINT32_MAX-i}) {
        coin.onEnter();
        const auto previous=hardwareReads;
        hardwareWords.push_back(word);
        assert(coin.routeInput(enter));
        assert(coin.hasResult && coin.isHeads==(word%2==0));
        assert(hardwareReads==previous+1 && hardwareWords.empty());
        ++(coin.isHeads ? heads: tails);
    }
    assert(heads==65536 && tails==65536);
    printf("coin synthetic inputs: %u heads, %u tails\n",heads,tails);
    for(unsigned k=0;k<std::size(sizes);++k) {
        DiceScene die;
        die.setup();
        die.onEnter();
        die.diceList.setSelected(k);
        unsigned sides=sizes[k], hist[101]{};
        uint64_t rejected=(domain%sides)?domain%sides:sides;
        uint64_t cut=domain-rejected;
        auto roll=[&](unsigned word,unsigned expected,unsigned n) {
            const auto previous=hardwareReads;
            hardwareWords.push_back(word);
            assert(die.routeInput(enter));
            assert(hardwareReads==previous+n && hardwareWords.empty());
            assert(die.hasResult && die.selectedDie==k && die.lastResult==expected);
            assert(die.animFrames==DiceScene::ANIM_TOTAL);
            while(die.animFrames) die.onTick(33);
        };
        for(unsigned cycle=0;cycle<10000;++cycle) for(unsigned face=1;face<=sides;++face) {
            roll(cycle*sides+face-1,face,1);
            ++hist[die.lastResult];
            roll(cut-(cycle+1)*sides+face-1,face,1);
            ++hist[die.lastResult];
        }
        for(unsigned i=1;i<=sides;++i) assert(hist[i]==20000);
        for(uint64_t r=cut;r<domain;++r) {
            hardwareWords.push_back(r);
            roll(cut-1,sides,2);
        }
        for(uint64_t r=cut;r<domain;++r) hardwareWords.push_back(r);
        roll(0,1,rejected+1);
        printf("d%u: %u synthetic accepted draws, 20000 per face, %llu out-of-range words each retried and chained, %llu possible words/face\n",sides,20000*sides,rejected,cut/sides);
    }
}
static void frame(bool press) {
    auto& state=M5Cardputer.Keyboard.state;
    state={};
    if(press) state.hid_keys={0x28};
    CardGFX::tick();
}
static void tap(char key) {
    M5Cardputer.Keyboard.state.word = {key};
    CardGFX::tick();
    frame(false);
}
static void expectPixels(Canvas& expected, int y) {
    for (int row = 0; row < expected.height(); ++row)
        assert(std::equal(expected.row(row), expected.row(row) + SCREEN_W,
                          panel.begin() + (y + row) * SCREEN_W));
}
static void expectLine(int y, const std::string& text, uint16_t color, int scale = 2) {
    Canvas expected;
    assert(expected.create(SCREEN_W, scale == 2 ? 14 : 28));
    expected.fill(theme().bgPrimary);
    const int width = expected.textWidth(text.c_str(), scale);
    // Check the entire text area, excluding skyline, reticle and flanking stars.
    const int margin = scale == 4 ? 78 : (y == 101 ? 65 : 60);
    assert(width <= SCREEN_W - 2 * margin);
    expected.drawText((SCREEN_W - width) / 2, 0, text.c_str(), color, scale);
    for (int row = 0; row < expected.height(); ++row)
        assert(std::equal(expected.row(row) + margin, expected.row(row) + SCREEN_W - margin,
                          panel.begin() + (y + row) * SCREEN_W + margin));
}
static void checkMatches(CoinScene& coin) {
    Canvas header;
    assert(header.create(SCREEN_W, UI::BAR));
    UI::Header score;
    score.setCenter("BEST OF 3");
    for (const std::string game : {"HH", "TT", "HTH", "HTT", "THH", "THT"}) {
        tap(' ');
        assert(coin.bestOfThree && !coin.hasResult && !coin.heads && !coin.tails);
        unsigned heads = 0, tails = 0;
        for (char side : game) {
            auto reads = hardwareReads;
            hardwareWords.push_back(side == 'T');
            frame(true);
            for (int i = 1; i < CoinScene::ANIM_TOTAL; ++i) {
                assert(coin.heads == heads && coin.tails == tails);
                frame(i == 3); // Ignore another Enter before the coin lands.
            }
            assert(!coin.animFrames && hardwareReads == reads + 1);
            if (side == 'H') ++heads;
            else ++tails;
            assert(coin.heads == heads && coin.tails == tails);
            score.setLeft(("HEADS " + std::to_string(heads)).c_str());
            score.setRight(("TAILS " + std::to_string(tails)).c_str());
            score.onDraw(header, theme());
            expectPixels(header, 0);
            const bool win = heads == 2 || tails == 2;
            expectLine(89, std::string(side == 'H' ? "HEADS" : "TAILS") + (win ? " WIN!" : ""),
                       side == 'H' ? theme().accent : theme().success);
        }
        hardwareWords.push_back(1);
        for (int i = 0; i < CoinScene::ANIM_TOTAL; ++i) frame(i == 0);
        assert(coin.bestOfThree && coin.heads == 0 && coin.tails == 1);
        tap(' ');
        assert(!coin.bestOfThree && !coin.hasResult && !coin.heads && !coin.tails);
    }
}
static void checkPairs(DiceScene& die, unsigned sides) {
    auto check = [&](unsigned a, unsigned b) {
        assert(die.animFrames && die.lastResult == a && die.secondResult == b);
        expectLine(101, "", theme().warning);
        for (int i = 0; i < DiceScene::ANIM_TOTAL; ++i) frame(i == 3);
        assert(!die.animFrames && die.lastResult == a && die.secondResult == b);
        expectLine(39, std::to_string(a + b), theme().accent, 4);
        expectLine(78, std::to_string(a) + " + " + std::to_string(b),
                   theme().fgPrimary);
        expectLine(101, a == b ? "DOUBLES!" : "", theme().warning);
    };
    // Each die must retry independently, including the largest 100 + 100 roll.
    hardwareWords = {UINT32_MAX, sides - 1, UINT32_MAX, sides - 1};
    tap('2');
    check(sides, sides);
    hardwareWords = {UINT32_MAX, 0, UINT32_MAX, sides - 2};
    frame(true);
    check(1, sides - 1); // A total of 20 on 2d20 is not a natural 20.
    tap('`');
    assert(die.selectingDie && !die.hasResult);
}
static void checkVisuals() {
    CoinScene coin;
    coin.setup();
    assert(scenes().push(&coin));
    frame(false);
    for(uint32_t word:{0U,1U,UINT32_MAX-1,UINT32_MAX}) {
        auto prev=hardwareReads;
        hardwareWords.push_back(word);
        for(int i=0;i<CoinScene::ANIM_TOTAL+2;++i) {
            frame(!i || i==3);
            assert(coin.hasResult && coin.isHeads==(word%2==0));
            assert(hardwareWords.empty() && hardwareReads==prev+1);
            // Sample above the letter. One full turn shows the opposite
            // face only between the two narrow gold edges.
            const int left=coin.animFrames;
            const bool edge=left==3 || left==9;
            const bool heads=coin.isHeads != (left>3 && left<9);
            assert(panel[40*SCREEN_W+120]==(edge ? theme().warning :
                                            heads ? theme().accent : theme().success));
            if (edge) assert(panel[55*SCREEN_W+125]==theme().bgPrimary);
        }
        assert(!coin.animFrames);
        assert(panel[55*SCREEN_W+134]==(word%2==0 ? theme().accent : theme().success));
    }
    checkMatches(coin);
    scenes().pop();
    unsigned checked=0;
    for(unsigned k=0;k<std::size(sizes);++k) {
        DiceScene die;
        die.setup();
        assert(scenes().push(&die));
        die.diceList.setSelected(k);
        frame(false);
        checkPairs(die, sizes[k]);
        for(unsigned face=1;face<=sizes[k];++face) {
            auto prev=hardwareReads;
            hardwareWords.push_back(UINT32_MAX);
            hardwareWords.push_back(face-1);
            for(int i=1;i<DiceScene::ANIM_TOTAL;++i) hardwareWords.push_back(face%sizes[k]);
            for(int i=0;i<DiceScene::ANIM_TOTAL+2;++i) {
                frame(!i || i==3);
                assert(die.selectedDie==k && die.hasResult && die.lastResult==face);
            }
            assert(!die.animFrames && hardwareWords.empty());
            assert(hardwareReads==prev+2+DiceScene::ANIM_TOTAL-1);
            assert(!die.secondResult);
            expectLine(39, std::to_string(face), theme().accent, 4);
            expectLine(101, sizes[k] == 20 && face == 20 ? "NAT 20!" : "", theme().warning);
            checked++;
        }
        scenes().pop();
    }
    printf("Animations passed: 4 flips, 6 match outcomes and rematches, %u single faces, "
           "7 pair sizes and rerolls, and both celebrations.\n", checked);
}
int main(){
    assert(CardGFX::init());
    setTheme(UI::nightTheme());
    input().setBackKey('`');
    checkMapping();
    checkVisuals();
    assert(fillCount==0);
    shutdown();
}
