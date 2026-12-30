#define main longSimulation
#include "play.cpp"
#undef main

// Capture one real driver update / frame with a sampled G0 and a backed-up FIFO.
// The lower-level mock has no device acquisition delays and no GPIO logic.
void testBack(bool fromDice, int pending, int held) {
    assert(scenes().active()==&menuScene && input().allKeysUp());
    if(fromDice) {burst({enter,-enter,enter,-enter}); stepFrame(20); assert(!diceScene.selectingDie);}
    else {tap(enter); stepFrame(8); assert(scenes().active()==&coinScene);}
    if(pending==1) burst({down});
    if(pending==2) burst({fn,down});
    if(pending==0) enqueue({enter,-enter});
    if(pending==1) enqueue({-down,enter,-enter});
    if(pending==2) enqueue({-down,-fn,enter,-enter});
    const auto before=hardwareReads;
    g0(held); stepFrame(10);
    const bool reopened=fromDice ? !diceScene.selectingDie : scenes().active()==&coinScene;
    printf("%s: %d pending releases before ENTER, G0 down for %d samples: %s, additional draws %d\n",
        fromDice?"Dice":"Coin", pending,held,reopened?"reopened":"stayed back",hardwareReads-before);
    assert(!reopened && hardwareReads==before);
    if(fromDice) g0();
    stepFrame(8);
    compare(initialMenu[fromDice?2:1]);
}
int main() {
    setup(); stepFrame(); baselines();
    for(bool dice : {false,true}) {
        tap(down);
        for(int pending:{0,1,2}) for(int held:{1,2,3}) testBack(dice,pending,held);
    }
    CardGFX::shutdown();
}
