#pragma once
#include <Arduino.h>
#include <cassert>

// Model periodic task dispatch while delay() is pacing a frame or the
// simulated display is busy. Pins can change independently of timer ticks.
constexpr int ESP_OK = 0;
struct esp_timer_create_args_t {
    void (*callback)(void*);
    void* arg;
    const char* name;
    bool skip_unhandled_events;
};
using esp_timer_handle_t = esp_timer_create_args_t*;
namespace TimerFixture {
inline esp_timer_create_args_t handle{};
inline bool failCreate = false, failStart = false;
inline void (*setPins)() = nullptr;
inline unsigned period, ticks;
inline void tick() {
    if (setPins) setPins();
    if (++ticks == period) {
        ticks = 0;
        handle.callback(handle.arg);
    }
}
}
inline int esp_timer_create(const esp_timer_create_args_t* args, esp_timer_handle_t* timer) {
    assert(!TimerFixture::handle.callback && !clockTick);
    if (TimerFixture::failCreate) return 1;
    TimerFixture::handle = *args;
    *timer = &TimerFixture::handle;
    return ESP_OK;
}
inline int esp_timer_start_periodic(esp_timer_handle_t timer, uint64_t usec) {
    assert(timer == &TimerFixture::handle && usec && usec % 1000 == 0);
    if (TimerFixture::failStart) return 1;
    TimerFixture::period = usec / 1000;
    TimerFixture::ticks = 0;
    clockTick = TimerFixture::tick;
    return ESP_OK;
}
inline int esp_timer_stop(esp_timer_handle_t timer) {
    assert(timer == &TimerFixture::handle && clockTick);
    clockTick = nullptr;
    return ESP_OK;
}
inline int esp_timer_delete(esp_timer_handle_t timer) {
    assert(timer == &TimerFixture::handle && !clockTick);
    *timer = {};
    return ESP_OK;
}
