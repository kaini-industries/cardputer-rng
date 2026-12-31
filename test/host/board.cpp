// Compile the shipping HAL against boot fixtures. Never attach a reader when
// the reported model and its keyboard wiring disagree.
#include "cardgfx_hal.h"
#include <M5Cardputer.h>
#include <string_view>

namespace {
using namespace CardGFX;
using namespace m5gfx;
using BoardType = m5::board_t;

void rejected(std::string_view error) {
    M5.ready = false;
    assert(!HAL::init());
    assert(HAL::initError() == error && !M5Cardputer.starts);
    assert(modes[0] == pin_mode_t::input && modes[1] == pin_mode_t::input);
}
}

int main(int argc, char** argv) {
    const bool original = argc == 2 && std::string_view(argv[1]) == "--original";
    M5.display = false;
    rejected("Display init failed");
    M5.display = true;
    rejected("M5 Cardputer required");
    M5.type = BoardType::board_M5CardputerADV;
    rejected("ADV keyboard unavailable");
    assert(M5Cardputer.In_I2C.probes == 1 && !samples);

    M5.type = BoardType::board_M5Cardputer;
    for (auto a : {Line::Floating, Line::Low, Line::High}) {
        for (auto b : {Line::Floating, Line::Low, Line::High}) {
            if (a == Line::Floating && b == Line::Floating) continue;
            lines[0] = a;
            lines[1] = b;
            rejected("Board unclear. Power cycle");
        }
    }
    lines[0] = lines[1] = Line::Floating;
    tied = true;
    rejected("Board unclear. Power cycle");
    tied = false;
    assert(M5Cardputer.In_I2C.probes == 1);

    M5.ready = false;
    samples = 0;
    if (!original) {
        M5.type = BoardType::board_M5CardputerADV;
        M5Cardputer.In_I2C.present = true;
    }
    assert(HAL::init() && !HAL::initError());
    assert(HAL::init()); // Idempotent. No second keyboard or re-probing.
    assert(M5Cardputer.starts == 1 && M5Cardputer.defaultReader == !original);
    assert(samples == (original ? 4 : 0));
    assert(M5Cardputer.In_I2C.probes == (original ? 1 : 2));
    assert(modes[0] == pin_mode_t::input && modes[1] == pin_mode_t::input);
    std::puts(original ? "Matrix startup guard passed" : "ADV startup guard passed");
}
