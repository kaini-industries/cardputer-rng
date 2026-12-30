#include <cardgfx.h>
#include <M5Cardputer.h>
#include "coin_scene.h"
#include "dice_scene.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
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
    scenes().pop();
    unsigned checked=0;
    Canvas expected;
    assert(expected.create(SCREEN_W,28));
    for(unsigned k=0;k<std::size(sizes);++k) {
        DiceScene die;
        die.setup();
        assert(scenes().push(&die));
        die.diceList.setSelected(k);
        frame(false);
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
            expected.fill(theme().bgPrimary);
            auto txt=std::to_string(face);
            unsigned scale=face==100?3:4;
            expected.drawText((SCREEN_W-expected.textWidth(txt.c_str(),scale))/2,0,txt.c_str(),theme().accent,scale);
            for(int y=0;y<28;++y) assert(std::equal(expected.row(y),expected.row(y)+SCREEN_W,panel.begin()+(40+y)*SCREEN_W));
            checked++;
        }
        scenes().pop();
    }
    printf("Animations passed: 4 flips, %u die faces including final pixels, each with a repeated Enter during animation. %u scramble reads per completed roll.\n",checked,DiceScene::ANIM_TOTAL-1);
}
int main(){
    assert(CardGFX::init());
    checkMapping();
    checkVisuals();
    assert(fillCount==0);
    shutdown();
}
