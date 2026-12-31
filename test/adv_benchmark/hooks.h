#pragma once
#include <stdint.h>

namespace Bench {
extern unsigned draws;
unsigned inject();
void workComplete();
void transfer(int x, int y, int w, int h, uint32_t begin, uint32_t end);
bool blockOutput();
}
