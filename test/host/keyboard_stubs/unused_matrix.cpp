// The pinned Keyboard_Class references both readers. An ADV boot should
// never select the matrix reader, even on a misidentified board.
#include <utility/Keyboard/KeyboardReader/IOMatrix.h>
#include <cassert>

void IOMatrixKeyboardReader::begin() { assert(false); }
void IOMatrixKeyboardReader::update() { assert(false); }
