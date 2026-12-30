#include "../host/keyboard_fixture.h"
#include <tusb.h>
#include <device/dcd.h>
#include <string>
#include <cstdlib>

using std::string;
static string reference() {
    string otp, d, b, hex;
    for (unsigned i = 0; i < 256; ++i) {
        if (i < 250) {
            if (i) otp += ' ';
            otp += char('0' + i / 50);
            otp += char('0' + i / 5 % 10);
            d += char('0' + i / 25);
        }
        for (int j = 7; j >= 0; --j) b += (i >> j & 1) ? '1' : '0';
        char buf[3];
        snprintf(buf, sizeof(buf), "%02X", i);
        hex += buf;
        if (i % 32 == 31) hex += '\n';
    }
    return "--- KEY (OTP) ---\n" + otp + "\n--- KEY (normalized digits) ---\n" + d +
        "\n--- KEY (binary) ---\n" + b + "\n--- KEY (raw hex) ---\n" + hex;
}

static unsigned seen = 0, holdMs = 0, startPacket = 0, frames = 0;
static bool callbackPending;
void instrumentedPoll() {
    if (Serial.flushes != seen) {
        assert(Serial.flushes == seen + 1);
        startPacket = millis();
        seen = Serial.flushes;
    }
    cdc.busy = seen && uint32_t(millis() - startPacket) < holdMs;
}
void appFrame() {
    auto before = millis();
    auto polls = M5.Imu.updates;
    auto packets = Serial.flushes;
    ++frames;
    loop();
    assert(millis() - before == FRAME_TIME_MS && M5.Imu.updates == polls+1);
    assert(Serial.flushes - packets <= (holdMs ? 1 : 8));
}
void startExport() {
    const auto old = Serial.sent;
    enqueue({u,-u,y,-y});
    for (int i = 0; i < 3; ++i) {
        appFrame();
        assert(Serial.sent == old);
    }
    appFrame();
    assert(old.size() < Serial.sent.size());
}
void retry() {
    const auto partial = Serial.sent;
    cdc.onPoll = cdc.onClaim = cdc.onSubmit = nullptr;
    holdMs = 0;
    enqueue({y,-y});
    appFrame();
    appFrame();
    assert(Serial.sent == partial);
    startExport();
    for (int i=0; i<20; ++i) appFrame();
    const auto expected = partial + (partial.back() == '\n' ? "" : "\n") + reference();
    assert(Serial.sent == expected);
    std::puts("fresh U/Y retry matches independent four-format reference with separator");
}
int main(int argc, char** argv) {
    assert(argc >= 2);
    string mode = argv[1];
    setup();
    assert(running && keyboardInterrupt);
    appFrame();
    expectNoSend({space,-space});
    assert(scenes().active() == &menuScene && !fillCount);
    expectNoSend({enter,-enter});
    for (int i=0; i<7; ++i) appFrame();
    assert(scenes().active() == &rngScene && fillCount == 8);
    expectNoSend({u,-u,y,n,-n,-y});
    expectNoSend({u,-u,n,-n,y,-y});
    enqueue({u,-u,y,-y});
    for (int i=0; i<3; ++i) appFrame();
    tud_event_hook_cb(0,DCD_EVENT_SETUP_RECEIVED,true);
    appFrame();
    assert(!Serial.flushes);
    expectNoSend({y,-y});
    if (mode == "callback" || mode == "callback-busy") {
        // Force a preceding CDC completion to try to drain the next packet.
        // Our transfer now claims the endpoint and never enters this FIFO.
        callbackPending = mode == "callback-busy";
        cdc.onClaim = [] { assert(!cdc.count && !tud_cdc_write_flush()); };
        cdc.onSubmit = [] { if (Serial.flushes == 2) cdc.busy = callbackPending; };
        startExport();
        if (callbackPending) {
            appFrame();
            assert(Serial.flushes == 2 && cdc.busy && !cdc.detached);
            cdc.busy = false;
        }
        for (int i=0; i<30; ++i) appFrame();
        assert(!cdc.detached && Serial.sent == reference() && Serial.flushes == 70);
        std::printf("%s, submitted=%zu, packets=%u, detached=%d\n",mode.c_str(),Serial.sent.size(),Serial.flushes,cdc.detached);
        // Now interrupt a new export just after packet two and check the retry.
        Serial.sent.clear();
        Serial.flushes = 0;
        cdc.onSubmit = [] { if (Serial.flushes == 2) tud_event_hook_cb(0,DCD_EVENT_SETUP_RECEIVED,true); };
        startExport();
        assert(Serial.flushes == 2 && Serial.sent.back() != '\n' && !cdc.detached);
        retry();
    } else {
        assert(argc>=3);
        holdMs = std::atoi(argv[2]);
        clockMs = UINT32_MAX - 1200;
        cdc.onPoll = instrumentedPoll;
        auto t0 = millis() + 3*FRAME_TIME_MS;
        startExport();
        if (mode == "slow") {
            unsigned finalTime = 0;
            for (int i=0; i<340; ++i) {
                appFrame();
                if (!finalTime && !cdc.busy && Serial.sent.size() == reference().size()) finalTime = millis()-FRAME_TIME_MS-t0;
            }
            assert(reference().starts_with(Serial.sent));
            std::printf("dwell=%ums, bytes=%zu/%zu, packets=%u, last submission=%ums, drain=%ums, detached=%d\n",holdMs, Serial.sent.size(),reference().size(),Serial.flushes,startPacket-t0,finalTime,cdc.detached);
            if (holdMs <= 100) assert(finalTime && Serial.sent == reference() && !cdc.detached);
        } else {
            while (Serial.flushes < 2) appFrame();
            string partial = Serial.sent;
            if (mode == "setup") tud_event_hook_cb(0,DCD_EVENT_SETUP_RECEIVED,true);
            if (mode == "reset") tud_event_hook_cb(0,DCD_EVENT_BUS_RESET,true);
            if (mode == "N") enqueue({n,-n});
            if (mode == "G0") M5Cardputer.BtnA.pressed = true;
            appFrame();
            assert(Serial.sent == partial && cdc.count == 0);
            M5Cardputer.BtnA.pressed = false;
            for (int i=0;i<90;++i) appFrame();
            assert(Serial.sent == partial && cdc.count == 0);
            assert(scenes().active() == (mode == "G0" ? (Scene*)&menuScene : (Scene*)&rngScene));
            std::printf("%s, dwell=%ums, bytes=%zu, packets=%u, detached=%d, no further output\n",mode.c_str(),holdMs,Serial.sent.size(),Serial.flushes,cdc.detached);
            if (!cdc.detached && mode != "G0") retry();
            else if (cdc.detached && mode != "G0") {
                cdc = {};
                enqueue({u,-u,y,-y});
                for (int i=0;i<30;++i) appFrame();
                assert(Serial.sent == partial);
                std::puts("retry remains disabled");
            }
        }
    }
    CardGFX::shutdown();
    return 0;
}
