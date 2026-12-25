#include "movegen.h"

namespace well {

namespace movegen {

static void add_pawn_promotions(MoveList& list, Square from, Square to, uint32_t flags) {
    list.push(make_move(from, to, QUEEN, flags));
    list.push(make_move(from, to, ROOK, flags));
    list.push(make_move(from, to, BISHOP, flags));
    list.push(make_move(from, to, KNIGHT, flags));
}

template <bool CapturesOnly>
static void generate_pawns(const Position& pos, MoveList& list) {
    Color us = pos.side_to_move();
    Color them = ~us;
    Bitboard pawns = pos.pieces(us, PAWN);
    Bitboard occ = pos.occupied();
    Bitboard empty = ~occ;
    Bitboard enemies = pos.pieces(them);
    Square ep = pos.ep_square();

    if (us == WHITE) {
        Bitboard promo_rank = RANK_7_BB;
        Bitboard non_promo = pawns & ~promo_rank;
        Bitboard promo_pawns = pawns & promo_rank;

        if constexpr (!CapturesOnly) {
            Bitboard single = shift_north(non_promo) & empty;
            Bitboard tmp = single;
            while (tmp) {
                Square to = pop_lsb(tmp);
                list.push(make_move(to - 8, to));
            }
            Bitboard doubles = shift_north(single & RANK_3_BB) & empty;
            while (doubles) {
                Square to = pop_lsb(doubles);
                list.push(make_move(to - 16, to, NO_PIECE_TYPE, MF_DOUBLE_PUSH));
            }
        }

        // Promotion pushes
        Bitboard promo_push = shift_north(promo_pawns) & empty;
        while (promo_push) {
            Square to = pop_lsb(promo_push);
            add_pawn_promotions(list, to - 8, to, MF_NONE);
        }

        // Non-promo captures
        Bitboard cap_ne = shift_ne(non_promo) & enemies;
        while (cap_ne) {
            Square to = pop_lsb(cap_ne);
            list.push(make_move(to - 9, to, NO_PIECE_TYPE, MF_CAPTURE));
        }
        Bitboard cap_nw = shift_nw(non_promo) & enemies;
        while (cap_nw) {
            Square to = pop_lsb(cap_nw);
            list.push(make_move(to - 7, to, NO_PIECE_TYPE, MF_CAPTURE));
        }

        // Promo captures
        Bitboard pcap_ne = shift_ne(promo_pawns) & enemies;
        while (pcap_ne) {
            Square to = pop_lsb(pcap_ne);
            add_pawn_promotions(list, to - 9, to, MF_CAPTURE);
        }
        Bitboard pcap_nw = shift_nw(promo_pawns) & enemies;
        while (pcap_nw) {
            Square to = pop_lsb(pcap_nw);
            add_pawn_promotions(list, to - 7, to, MF_CAPTURE);
        }

        // En passant
        if (ep != SQ_NONE) {
            Bitboard attackers = bb::pawn_attacks[BLACK][ep] & pawns;
            while (attackers) {
                Square from = pop_lsb(attackers);
                list.push(make_move(from, ep, NO_PIECE_TYPE, MF_CAPTURE | MF_EN_PASSANT));
            }
        }
    } else {
        Bitboard promo_rank = RANK_2_BB;
        Bitboard non_promo = pawns & ~promo_rank;
        Bitboard promo_pawns = pawns & promo_rank;

        if constexpr (!CapturesOnly) {
            Bitboard single = shift_south(non_promo) & empty;
            Bitboard tmp = single;
            while (tmp) {
                Square to = pop_lsb(tmp);
                list.push(make_move(to + 8, to));
            }
            Bitboard doubles = shift_south(single & RANK_6_BB) & empty;
            while (doubles) {
                Square to = pop_lsb(doubles);
                list.push(make_move(to + 16, to, NO_PIECE_TYPE, MF_DOUBLE_PUSH));
            }
        }

        Bitboard promo_push = shift_south(promo_pawns) & empty;
        while (promo_push) {
            Square to = pop_lsb(promo_push);
            add_pawn_promotions(list, to + 8, to, MF_NONE);
        }

        Bitboard cap_se = shift_se(non_promo) & enemies;
        while (cap_se) {
            Square to = pop_lsb(cap_se);
            list.push(make_move(to + 7, to, NO_PIECE_TYPE, MF_CAPTURE));
        }
        Bitboard cap_sw = shift_sw(non_promo) & enemies;
        while (cap_sw) {
            Square to = pop_lsb(cap_sw);
            list.push(make_move(to + 9, to, NO_PIECE_TYPE, MF_CAPTURE));
        }

        Bitboard pcap_se = shift_se(promo_pawns) & enemies;
        while (pcap_se) {
            Square to = pop_lsb(pcap_se);
            add_pawn_promotions(list, to + 7, to, MF_CAPTURE);
        }
        Bitboard pcap_sw = shift_sw(promo_pawns) & enemies;
        while (pcap_sw) {
            Square to = pop_lsb(pcap_sw);
            add_pawn_promotions(list, to + 9, to, MF_CAPTURE);
        }

        if (ep != SQ_NONE) {
            Bitboard attackers = bb::pawn_attacks[WHITE][ep] & pawns;
            while (attackers) {
                Square from = pop_lsb(attackers);
                list.push(make_move(from, ep, NO_PIECE_TYPE, MF_CAPTURE | MF_EN_PASSANT));
            }
        }
    }
}

template <bool CapturesOnly>
static void generate_pieces(const Position& pos, MoveList& list) {
    Color us = pos.side_to_move();
    Color them = ~us;
    Bitboard occ = pos.occupied();
    Bitboard enemies = pos.pieces(them);
    Bitboard target = CapturesOnly ? enemies : ~pos.pieces(us);

    const PieceType pts[5] = {KNIGHT, BISHOP, ROOK, QUEEN, KING};
    for (PieceType pt : pts) {
        Bitboard pieces = pos.pieces(us, pt);
        while (pieces) {
            Square from = pop_lsb(pieces);
            Bitboard attacks = bb::attacks_bb(pt, from, occ) & target;
            while (attacks) {
                Square to = pop_lsb(attacks);
                uint32_t flags = (enemies & sq_bb(to)) ? MF_CAPTURE : MF_NONE;
                list.push(make_move(from, to, NO_PIECE_TYPE, flags));
            }
        }
    }

    if constexpr (!CapturesOnly) {
        uint8_t cr = pos.castling_rights();
        if (us == WHITE) {
            if ((cr & WHITE_OO) && !(occ & (sq_bb(SQ_F1) | sq_bb(SQ_G1)))) {
                if (!pos.is_attacked(SQ_E1, BLACK) && !pos.is_attacked(SQ_F1, BLACK) && !pos.is_attacked(SQ_G1, BLACK))
                    list.push(make_move(SQ_E1, SQ_G1, NO_PIECE_TYPE, MF_CASTLE));
            }
            if ((cr & WHITE_OOO) && !(occ & (sq_bb(SQ_B1) | sq_bb(SQ_C1) | sq_bb(SQ_D1)))) {
                if (!pos.is_attacked(SQ_E1, BLACK) && !pos.is_attacked(SQ_D1, BLACK) && !pos.is_attacked(SQ_C1, BLACK))
                    list.push(make_move(SQ_E1, SQ_C1, NO_PIECE_TYPE, MF_CASTLE));
            }
        } else {
            if ((cr & BLACK_OO) && !(occ & (sq_bb(SQ_F8) | sq_bb(SQ_G8)))) {
                if (!pos.is_attacked(SQ_E8, WHITE) && !pos.is_attacked(SQ_F8, WHITE) && !pos.is_attacked(SQ_G8, WHITE))
                    list.push(make_move(SQ_E8, SQ_G8, NO_PIECE_TYPE, MF_CASTLE));
            }
            if ((cr & BLACK_OOO) && !(occ & (sq_bb(SQ_B8) | sq_bb(SQ_C8) | sq_bb(SQ_D8)))) {
                if (!pos.is_attacked(SQ_E8, WHITE) && !pos.is_attacked(SQ_D8, WHITE) && !pos.is_attacked(SQ_C8, WHITE))
                    list.push(make_move(SQ_E8, SQ_C8, NO_PIECE_TYPE, MF_CASTLE));
            }
        }
    }
}

void generate_all(const Position& pos, MoveList& list) {
    list.clear();
    generate_pawns<false>(pos, list);
    generate_pieces<false>(pos, list);
}

void generate_captures(const Position& pos, MoveList& list) {
    list.clear();
    generate_pawns<true>(pos, list);
    generate_pieces<true>(pos, list);
}

void generate_legal(Position& pos, MoveList& list) {
    MoveList pseudo;
    generate_all(pos, pseudo);
    list.clear();
    UndoInfo u;
    for (Move m : pseudo) {
        if (pos.make_move(m, u)) {
            list.push(m);
            pos.unmake_move(m, u);
        }
    }
}

Move parse_uci(Position& pos, const std::string& uci) {
    MoveList legal;
    generate_legal(pos, legal);
    for (Move m : legal) {
        if (move_to_uci(m) == uci) return m;
    }
    return MOVE_NONE;
}

} // namespace movegen

} // namespace well
