#pragma once

#include "position.h"

namespace well {

namespace eval {

// Configurable Mikhail Tal aggressiveness (100 = normal, 130-160 = strong Tal style)
extern int tal_aggression;
extern bool tal_overlay_enabled;

// Returns score from the perspective of the side to move (centipawns)
Score evaluate(const Position& pos);

// Fast Mikhail Tal attacking overlay (returns 0 in quiet/endgame positions)
Score tal_overlay(const Position& pos);

// Material value for move ordering (MVV-LVA) and SEE
int piece_value(PieceType pt);

} // namespace eval

} // namespace well
