#pragma once

#include "position.h"
#include <string>

namespace well {

namespace book {

// Returns a book move (UCI string) if the current position is in WellEngine's
// handcrafted classic Mikhail Tal / GM opening book, else empty string.
Move probe(const Position& pos);

} // namespace book

} // namespace well
