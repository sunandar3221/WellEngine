#pragma once

#include "position.h"

namespace well {

namespace movegen {

void generate_all(const Position& pos, MoveList& list);
void generate_captures(const Position& pos, MoveList& list);
void generate_legal(Position& pos, MoveList& list);
Move parse_uci(Position& pos, const std::string& uci);

} // namespace movegen

} // namespace well
