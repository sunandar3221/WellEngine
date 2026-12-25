#pragma once

#include "types.h"

namespace well {

namespace bb {

extern Bitboard pawn_attacks[COLOR_NB][SQ_NB];
extern Bitboard knight_attacks[SQ_NB];
extern Bitboard king_attacks[SQ_NB];
extern Bitboard king_zone[COLOR_NB][SQ_NB]; // Expanded zone around king for Tal attack eval
extern Bitboard passed_pawn_mask[COLOR_NB][SQ_NB];
extern Bitboard isolated_pawn_mask[8];
extern Bitboard forward_file_mask[COLOR_NB][SQ_NB];
extern Bitboard line_between[SQ_NB][SQ_NB]; // exclusive between a and b

void init();

Bitboard bishop_attacks(Square s, Bitboard occ);
Bitboard rook_attacks(Square s, Bitboard occ);
inline Bitboard queen_attacks(Square s, Bitboard occ) {
    return bishop_attacks(s, occ) | rook_attacks(s, occ);
}

inline Bitboard attacks_bb(PieceType pt, Square s, Bitboard occ) {
    switch (pt) {
        case KNIGHT: return knight_attacks[s];
        case BISHOP: return bishop_attacks(s, occ);
        case ROOK:   return rook_attacks(s, occ);
        case QUEEN:  return queen_attacks(s, occ);
        case KING:   return king_attacks[s];
        default:     return 0;
    }
}

} // namespace bb

} // namespace well
