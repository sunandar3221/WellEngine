#include "eval.h"
#include <algorithm>
#include <cstdlib>

namespace well {

namespace eval {

int tal_aggression = 135; // Default Mikhail Tal attacking personality

struct S {
    int mg = 0;
    int eg = 0;
    S& operator+=(const S& o) { mg += o.mg; eg += o.eg; return *this; }
    S& operator-=(const S& o) { mg -= o.mg; eg -= o.eg; return *this; }
};

static constexpr int MG_MAT[PIECE_TYPE_NB] = { 0, 82, 337, 365, 477, 1025, 0 };
static constexpr int EG_MAT[PIECE_TYPE_NB] = { 0, 94, 281, 297, 512, 936, 0 };
static constexpr int PHASE_VAL[PIECE_TYPE_NB] = { 0, 0, 1, 1, 2, 4, 0 };

// Handcrafted Piece-Square Tables (laid out visually rank 8 -> rank 1)
static constexpr int MG_PAWN_PST[64] = {
      0,   0,   0,   0,   0,   0,   0,   0,
     98, 134,  61,  95,  68, 126,  34, -11,
     -6,   7,  26,  31,  65,  56,  25, -20,
    -14,  13,   6,  21,  23,  12,  17, -23,
    -27,  -2,  -5,  14,  20,   6,  10, -25,
    -26,  -4,  -4, -10,   5,   8,  30, -12,
    -35,  -1, -20, -23, -15,  24,  38, -22,
      0,   0,   0,   0,   0,   0,   0,   0
};

static constexpr int EG_PAWN_PST[64] = {
      0,   0,   0,   0,   0,   0,   0,   0,
    178, 173, 158, 134, 147, 132, 165, 187,
     94, 100,  85,  67,  56,  53,  82,  84,
     32,  24,  13,   5,  -2,   4,  17,  17,
     13,   9,  -3,  -7,  -7,  -8,   3,  -1,
      4,   7,  -6,   1,   0,  -5,  -1,  -8,
     13,   8,   8,  10,  13,   0,   2,  -7,
      0,   0,   0,   0,   0,   0,   0,   0
};

static constexpr int MG_KNIGHT_PST[64] = {
    -100, -60, -35, -35, -35, -35, -60, -100,
     -55, -15,  15,  40,  40,  15, -15,  -55,
     -35,  18,  45,  55,  55,  45,  18,  -35,
     -20,  16,  35,  45,  45,  35,  16,  -20,
     -25,   5,  20,  32,  32,  20,   5,  -25,
     -40,  -5,  16,  18,  18,  20,  -5,  -40,
     -55, -25,  -5,   5,   5,  -5, -25,  -55,
     -95, -50, -30, -20, -20, -30, -50,  -95
};

static constexpr int EG_KNIGHT_PST[64] = {
    -60, -40, -25, -20, -20, -25, -40, -60,
    -35, -10,   5,  15,  15,   5, -10, -35,
    -25,   5,  22,  30,  30,  22,   5, -25,
    -15,  10,  25,  32,  32,  25,  10, -15,
    -18,   8,  20,  28,  28,  20,   8, -18,
    -28,  -2,  10,  15,  15,  10,  -2, -28,
    -40, -18,  -5,   2,   2,  -5, -18, -40,
    -65, -40, -25, -15, -15, -25, -40, -65
};

static constexpr int MG_BISHOP_PST[64] = {
    -30,  -5, -12, -10, -10, -12,  -5, -30,
    -15,  15,  18,  20,  20,  18,  15, -15,
     -8,  22,  28,  32,  32,  28,  22,  -8,
    -10,  15,  22,  30,  30,  22,  15, -10,
     -5,  12,  18,  25,  25,  18,  12,  -5,
     -5,  14,  14,  18,  18,  14,  14,  -5,
     -5,  20,  12,   8,   8,  12,  20,  -5,
    -25,  -8, -12, -10, -10, -12,  -8, -25
};

static constexpr int EG_BISHOP_PST[64] = {
    -20, -10,  -5,  -5,  -5,  -5, -10, -20,
    -10,   5,  10,  10,  10,  10,   5, -10,
     -5,  10,  15,  18,  18,  15,  10,  -5,
     -5,   8,  15,  20,  20,  15,   8,  -5,
     -5,   8,  15,  18,  18,  15,   8,  -5,
     -8,   5,  10,  12,  12,  10,   5,  -8,
    -12,  -2,   2,   5,   5,   2,  -2, -12,
    -22, -12,  -8,  -5,  -5,  -8, -12, -22
};

static constexpr int MG_ROOK_PST[64] = {
     20,  25,  30,  35,  35,  30,  25,  20,
     32,  38,  42,  48,  48,  42,  38,  32,
     -5,   8,  14,  20,  20,  14,   8,  -5,
    -12,   0,   6,  14,  14,   6,   0, -12,
    -15,  -4,   4,  10,  10,   4,  -4, -15,
    -18,  -5,   2,   8,   8,   2,  -5, -18,
    -22,  -8,   0,   5,   5,   0,  -8, -22,
    -20, -12,   2,  14,  14,   2, -12, -20
};

static constexpr int EG_ROOK_PST[64] = {
     14,  14,  14,  14,  14,  14,  14,  14,
     20,  22,  22,  24,  24,  22,  22,  20,
      8,   8,   8,  10,  10,   8,   8,   8,
      4,   4,   4,   6,   6,   4,   4,   4,
      0,   0,   0,   2,   2,   0,   0,   0,
     -4,  -4,  -4,  -2,  -2,  -4,  -4,  -4,
     -8,  -8,  -8,  -6,  -6,  -8,  -8,  -8,
    -12, -10,  -8,  -4,  -4,  -8, -10, -12
};

static constexpr int MG_QUEEN_PST[64] = {
    -28,   0,  22,  16,  16,  22,   0, -28,
    -20,  -8,  12,  18,  18,  12,  -8, -20,
    -12,   6,  16,  24,  24,  16,   6, -12,
    -10,   4,  12,  18,  18,  12,   4, -10,
     -8,   2,  10,  14,  14,  10,   2,  -8,
    -12,   0,   6,  10,  10,   6,   0, -12,
    -18,  -5,   4,   6,   6,   4,  -5, -18,
    -26, -12,  -5,   4,   4,  -5, -12, -26
};

static constexpr int EG_QUEEN_PST[64] = {
    -10,  10,  15,  18,  18,  15,  10, -10,
     -5,  14,  20,  24,  24,  20,  14,  -5,
     -5,  12,  18,  22,  22,  18,  12,  -5,
     -8,  10,  16,  20,  20,  16,  10,  -8,
    -10,   8,  14,  18,  18,  14,   8, -10,
    -14,   2,   8,  12,  12,   8,   2, -14,
    -20,  -5,   0,   4,   4,   0,  -5, -20,
    -30, -14,  -8,  -4,  -4,  -8, -14, -30
};

static constexpr int MG_KING_PST[64] = {
    -65, -70, -70, -80, -80, -70, -70, -65,
    -55, -60, -65, -75, -75, -65, -60, -55,
    -45, -50, -55, -65, -65, -55, -50, -45,
    -35, -40, -45, -55, -55, -45, -40, -35,
    -25, -30, -35, -45, -45, -35, -30, -25,
    -12, -15, -22, -30, -30, -22, -15, -12,
      8,  10,  -5, -15, -15,  -5,  10,   8,
     18,  32,  14, -18, -18,  10,  34,  20
};

static constexpr int EG_KING_PST[64] = {
    -55, -35, -25, -20, -20, -25, -35, -55,
    -30, -10,   5,  12,  12,   5, -10, -30,
    -20,   5,  18,  26,  26,  18,   5, -20,
    -15,  10,  24,  34,  34,  24,  10, -15,
    -15,  10,  24,  34,  34,  24,  10, -15,
    -22,   2,  16,  24,  24,  16,   2, -22,
    -35, -12,   2,   8,   8,   2, -12, -35,
    -60, -35, -22, -18, -18, -22, -35, -60
};

static inline int pst_idx(Color c, Square s) {
    return (c == WHITE) ? (s ^ 56) : s;
}

static inline int chebyshev(Square a, Square b) {
    return std::max(std::abs(file_of(a) - file_of(b)), std::abs(rank_of(a) - rank_of(b)));
}

static inline int manhattan(Square a, Square b) {
    return std::abs(file_of(a) - file_of(b)) + std::abs(rank_of(a) - rank_of(b));
}

static inline int center_distance(Square s) {
    int f = file_of(s), r = rank_of(s);
    int fd = std::max(3 - f, f - 4);
    int rd = std::max(3 - r, r - 4);
    return fd + rd;
}

static constexpr int KNIGHT_MOB_MG = 4;
static constexpr int KNIGHT_MOB_EG = 4;
static constexpr int BISHOP_MOB_MG = 5;
static constexpr int BISHOP_MOB_EG = 5;
static constexpr int ROOK_MOB_MG = 3;
static constexpr int ROOK_MOB_EG = 4;
static constexpr int QUEEN_MOB_MG = 2;
static constexpr int QUEEN_MOB_EG = 3;

static constexpr int ATTACK_WEIGHT[PIECE_TYPE_NB] = { 0, 0, 22, 22, 34, 52, 0 };

static constexpr int KING_DANGER_TABLE[16] = {
      0,   6,  18,  36,  64, 102, 148, 204,
    270, 345, 428, 515, 600, 680, 750, 820
};

static constexpr int PASSED_MG[8] = { 0, 6, 12, 26, 52, 92, 150, 0 };
static constexpr int PASSED_EG[8] = { 0, 14, 24, 46, 88, 152, 245, 0 };

static constexpr Bitboard CENTER_FILES = FILE_C_BB | FILE_D_BB | FILE_E_BB | FILE_F_BB;
static constexpr Bitboard WHITE_SPACE_MASK = CENTER_FILES & (RANK_2_BB | RANK_3_BB | RANK_4_BB);
static constexpr Bitboard BLACK_SPACE_MASK = CENTER_FILES & (RANK_5_BB | RANK_6_BB | RANK_7_BB);

int piece_value(PieceType pt) {
    static constexpr int VAL[PIECE_TYPE_NB] = { 0, 100, 325, 345, 500, 975, 20000 };
    return VAL[pt];
}

Score evaluate(const Position& pos) {
    S score[COLOR_NB];
    int phase = 0;

    Bitboard occ = pos.occupied();
    Bitboard pawns[COLOR_NB] = { pos.pieces(WHITE, PAWN), pos.pieces(BLACK, PAWN) };

    Bitboard pawn_att[COLOR_NB];
    pawn_att[WHITE] = shift_ne(pawns[WHITE]) | shift_nw(pawns[WHITE]);
    pawn_att[BLACK] = shift_se(pawns[BLACK]) | shift_sw(pawns[BLACK]);

    Square ksq[COLOR_NB] = { pos.king_sq(WHITE), pos.king_sq(BLACK) };
    Bitboard kzone[COLOR_NB] = {
        bb::king_zone[WHITE][ksq[WHITE]],
        bb::king_zone[BLACK][ksq[BLACK]]
    };

    int attack_count[COLOR_NB] = {0, 0};
    int attack_units[COLOR_NB] = {0, 0};

    for (int ci = 0; ci < 2; ++ci) {
        Color us = static_cast<Color>(ci);
        Color them = ~us;
        Bitboard our_pawns = pawns[us];
        Bitboard their_pawns = pawns[them];
        Bitboard safe_mob = ~pos.pieces(us) & ~pawn_att[them];
        Bitboard our_rooks = pos.pieces(us, ROOK);

        // Bishop pair (Texel-informed)
        if (popcount(pos.pieces(us, BISHOP)) >= 2) {
            score[us].mg += 40;
            score[us].eg += 54;
        }

        // Pawn threats against enemy pieces (tactical sharpening!)
        Bitboard enemy_minors = pos.pieces(them, KNIGHT) | pos.pieces(them, BISHOP);
        Bitboard enemy_majors = pos.pieces(them, ROOK) | pos.pieces(them, QUEEN);
        int pt_minor = popcount(pawn_att[us] & enemy_minors);
        int pt_major = popcount(pawn_att[us] & enemy_majors);
        if (pt_minor) {
            score[us].mg += pt_minor * 18;
            score[us].eg += pt_minor * 12;
        }
        if (pt_major) {
            score[us].mg += pt_major * 24;
            score[us].eg += pt_major * 18;
        }

        // Space bonus (safe squares in central territory)
        Bitboard space_mask = (us == WHITE) ? WHITE_SPACE_MASK : BLACK_SPACE_MASK;
        int space_sq = popcount(space_mask & ~our_pawns & ~pawn_att[them]);
        score[us].mg += space_sq * 3;

        // Pawns
        Bitboard p_bb = our_pawns;
        while (p_bb) {
            Square s = pop_lsb(p_bb);
            int idx = pst_idx(us, s);
            int r = relative_rank(us, rank_of(s));
            int f = file_of(s);

            score[us].mg += MG_MAT[PAWN] + MG_PAWN_PST[idx];
            score[us].eg += EG_MAT[PAWN] + EG_PAWN_PST[idx];

            // Passed pawn
            if ((bb::passed_pawn_mask[us][s] & their_pawns) == 0) {
                score[us].mg += PASSED_MG[r];
                score[us].eg += PASSED_EG[r];

                // Defended / connected passer
                if (bb::pawn_attacks[them][s] & our_pawns) {
                    score[us].mg += PASSED_MG[r] / 4;
                    score[us].eg += PASSED_EG[r] / 3;
                }

                // King distance to passed pawn in endgame
                if (r >= 3) {
                    Square next_sq = (us == WHITE) ? (s + 8) : (s - 8);
                    int our_kd = chebyshev(ksq[us], next_sq);
                    int their_kd = chebyshev(ksq[them], next_sq);
                    score[us].eg += (their_kd * 5 - our_kd * 3) * (r - 2);

                    // Rule of the Square: huge bonus when enemy has no non-pawn pieces and king can't catch passer
                    if (!pos.has_non_pawn_material(them)) {
                        int dist_promo = 7 - r;
                        int tempo_adj = (pos.side_to_move() == us) ? 0 : 1;
                        Square promo_sq = make_square(f, (us == WHITE) ? 7 : 0);
                        if (chebyshev(ksq[them], promo_sq) > dist_promo + tempo_adj) {
                            score[us].eg += 500 + r * 35;
                        }
                    }
                }

                // Rook behind passed pawn (Tarrasch rule - strongly confirmed by Texel tuning!)
                if (bb::forward_file_mask[them][s] & our_rooks) {
                    score[us].mg += 12;
                    score[us].eg += 28;
                }
            }

            // Isolated pawn
            if ((bb::isolated_pawn_mask[f] & our_pawns) == 0) {
                score[us].mg -= 14;
                score[us].eg -= 18;
            }

            // Doubled pawn
            if (bb::forward_file_mask[us][s] & our_pawns) {
                score[us].mg -= 12;
                score[us].eg -= 18;
            }

            // Pawn storm toward enemy castled king (stronger on opposite-side castling!)
            int kf = file_of(ksq[them]);
            if (std::abs(f - kf) <= 1 && r >= 3) {
                if (kf <= 2 || kf >= 5) {
                    bool opp_castled = std::abs(file_of(ksq[us]) - kf) >= 3;
                    score[us].mg += (r - 2) * (opp_castled ? 14 : 9);
                }
            }
        }

        // Knights
        Bitboard n_bb = pos.pieces(us, KNIGHT);
        while (n_bb) {
            Square s = pop_lsb(n_bb);
            phase += PHASE_VAL[KNIGHT];
            int idx = pst_idx(us, s);
            int r = relative_rank(us, rank_of(s));
            score[us].mg += MG_MAT[KNIGHT] + MG_KNIGHT_PST[idx];
            score[us].eg += EG_MAT[KNIGHT] + EG_KNIGHT_PST[idx];

            Bitboard att = bb::knight_attacks[s];
            int mob = popcount(att & safe_mob);
            score[us].mg += (mob - 4) * KNIGHT_MOB_MG;
            score[us].eg += (mob - 4) * KNIGHT_MOB_EG;

            // Threat on enemy rook/queen
            if (att & pos.pieces(them, ROOK)) { score[us].mg += 10; score[us].eg += 6; }
            if (att & pos.pieces(them, QUEEN)) { score[us].mg += 14; score[us].eg += 8; }

            // Outpost bonus
            if (r >= 3 && r <= 5 && (bb::pawn_attacks[them][s] & our_pawns)) {
                Bitboard enemy_ahead = bb::passed_pawn_mask[us][s] & bb::isolated_pawn_mask[file_of(s)] & their_pawns;
                if (enemy_ahead == 0) {
                    score[us].mg += 28;
                    score[us].eg += 18;
                }
            }

            Bitboard kz_hits = att & kzone[them];
            if (kz_hits) {
                ++attack_count[us];
                attack_units[us] += ATTACK_WEIGHT[KNIGHT] * popcount(kz_hits);
            }
        }

        // Bishops
        Bitboard b_bb = pos.pieces(us, BISHOP);
        while (b_bb) {
            Square s = pop_lsb(b_bb);
            phase += PHASE_VAL[BISHOP];
            int idx = pst_idx(us, s);
            score[us].mg += MG_MAT[BISHOP] + MG_BISHOP_PST[idx];
            score[us].eg += EG_MAT[BISHOP] + EG_BISHOP_PST[idx];

            Bitboard att = bb::bishop_attacks(s, occ);
            int mob = popcount(att & safe_mob);
            score[us].mg += (mob - 6) * BISHOP_MOB_MG;
            score[us].eg += (mob - 6) * BISHOP_MOB_EG;

            // Threat on enemy rook/queen
            if (att & pos.pieces(them, ROOK)) { score[us].mg += 22; score[us].eg += 14; }
            if (att & pos.pieces(them, QUEEN)) { score[us].mg += 30; score[us].eg += 16; }

            // X-ray bishop attack on enemy king zone
            Bitboard att_xray = bb::bishop_attacks(s, occ ^ pos.pieces(us, QUEEN));
            Bitboard kz_hits = att_xray & kzone[them];
            if (kz_hits) {
                ++attack_count[us];
                attack_units[us] += ATTACK_WEIGHT[BISHOP] * popcount(kz_hits);
            }
        }

        // Rooks
        Bitboard r_bb = our_rooks;
        Square rook_sq_arr[8];
        int num_rooks = 0;
        while (r_bb) {
            Square s = pop_lsb(r_bb);
            if (num_rooks < 8) rook_sq_arr[num_rooks++] = s;
            phase += PHASE_VAL[ROOK];
            int idx = pst_idx(us, s);
            int f = file_of(s);
            int r = relative_rank(us, rank_of(s));
            score[us].mg += MG_MAT[ROOK] + MG_ROOK_PST[idx];
            score[us].eg += EG_MAT[ROOK] + EG_ROOK_PST[idx];

            Bitboard att = bb::rook_attacks(s, occ);
            int mob = popcount(att & safe_mob);
            score[us].mg += (mob - 7) * ROOK_MOB_MG;
            score[us].eg += (mob - 7) * ROOK_MOB_EG;

            // Threat on enemy queen
            if (att & pos.pieces(them, QUEEN)) { score[us].mg += 12; score[us].eg += 6; }

            // Open and semi-open files
            bool our_pawn_file = (FILE_BB[f] & our_pawns) != 0;
            bool their_pawn_file = (FILE_BB[f] & their_pawns) != 0;
            if (!our_pawn_file) {
                if (!their_pawn_file) {
                    score[us].mg += 28;
                    score[us].eg += 14;
                } else {
                    score[us].mg += 18;
                    score[us].eg += 8;
                }
                if (std::abs(f - file_of(ksq[them])) <= 1) {
                    score[us].mg += 22;
                }
            }

            // Rook on 7th rank
            if (r == 6) {
                score[us].mg += 26;
                score[us].eg += 32;
            }

            Bitboard att_xray = bb::rook_attacks(s, occ ^ pos.pieces(us, QUEEN) ^ our_rooks);
            Bitboard kz_hits = att_xray & kzone[them];
            if (kz_hits) {
                ++attack_count[us];
                attack_units[us] += ATTACK_WEIGHT[ROOK] * popcount(kz_hits);
            }
        }

        // Connected rooks bonus
        if (num_rooks >= 2) {
            for (int i = 0; i < num_rooks; ++i) {
                for (int j = i + 1; j < num_rooks; ++j) {
                    if (bb::rook_attacks(rook_sq_arr[i], occ) & sq_bb(rook_sq_arr[j])) {
                        score[us].mg += 18;
                        score[us].eg += 10;
                    }
                }
            }
        }

        // Queens
        Bitboard q_bb = pos.pieces(us, QUEEN);
        while (q_bb) {
            Square s = pop_lsb(q_bb);
            phase += PHASE_VAL[QUEEN];
            int idx = pst_idx(us, s);
            score[us].mg += MG_MAT[QUEEN] + MG_QUEEN_PST[idx];
            score[us].eg += EG_MAT[QUEEN] + EG_QUEEN_PST[idx];

            Bitboard att = bb::queen_attacks(s, occ);
            int mob = popcount(att & safe_mob);
            score[us].mg += (mob - 14) * QUEEN_MOB_MG;
            score[us].eg += (mob - 14) * QUEEN_MOB_EG;

            Bitboard kz_hits = att & kzone[them];
            if (kz_hits) {
                ++attack_count[us];
                attack_units[us] += ATTACK_WEIGHT[QUEEN] * popcount(kz_hits);
            }
        }

        // King PST
        int kidx = pst_idx(us, ksq[us]);
        score[us].mg += MG_KING_PST[kidx];
        score[us].eg += EG_KING_PST[kidx];

        // King pawn shield
        int kf = file_of(ksq[us]);
        int shield_r = (us == WHITE) ? 1 : 6;
        int shield_r2 = (us == WHITE) ? 2 : 5;
        if (rank_of(ksq[us]) == ((us == WHITE) ? 0 : 7)) {
            int fmin = std::max(0, kf - 1);
            int fmax = std::min(7, kf + 1);
            for (int f = fmin; f <= fmax; ++f) {
                Bitboard f_bb = FILE_BB[f];
                if (f_bb & our_pawns & RANK_BB[shield_r]) score[us].mg += 16;
                else if (f_bb & our_pawns & RANK_BB[shield_r2]) score[us].mg += 8;
                else score[us].mg -= 18;
            }
        }
    }

    // Mikhail Tal king attack evaluation
    for (int ci = 0; ci < 2; ++ci) {
        Color us = static_cast<Color>(ci);
        Color them = ~us;
        if (attack_count[us] >= 2 && pos.pieces(us, QUEEN) != 0) {
            int danger_idx = std::min(15, attack_units[us] / 22);
            int bonus = (KING_DANGER_TABLE[danger_idx] * tal_aggression) / 100;
            score[us].mg += bonus;
        } else if (attack_count[us] >= 2) {
            int danger_idx = std::min(15, attack_units[us] / 30);
            int bonus = ((KING_DANGER_TABLE[danger_idx] / 2) * tal_aggression) / 100;
            score[us].mg += bonus;
        }

        // Enemy king stuck in the center
        int ek_f = file_of(ksq[them]);
        int ek_r = relative_rank(them, rank_of(ksq[them]));
        if (ek_r == 0 && ek_f >= 3 && ek_f <= 4 && phase >= 12) {
            score[us].mg += (attack_count[us] * 14 * tal_aggression) / 100;
        }
    }

    int mg = score[WHITE].mg - score[BLACK].mg;
    int eg = score[WHITE].eg - score[BLACK].eg;
    int clamped_phase = std::min(phase, 24);
    int blended = (mg * clamped_phase + eg * (24 - clamped_phase)) / 24;

    // Opposite-colored bishop endgame draw scaling
    if (clamped_phase <= 6 && popcount(pos.pieces(WHITE, BISHOP)) == 1 && popcount(pos.pieces(BLACK, BISHOP)) == 1) {
        Square wb = lsb(pos.pieces(WHITE, BISHOP));
        Square bb_sq = lsb(pos.pieces(BLACK, BISHOP));
        bool w_light = ((file_of(wb) + rank_of(wb)) & 1) != 0;
        bool b_light = ((file_of(bb_sq) + rank_of(bb_sq)) & 1) != 0;
        if (w_light != b_light) {
            blended = (blended * 55) / 100;
        }
    }

    // Endgame mop-up evaluation: push enemy king to edge & close king distance when winning big!
    if (clamped_phase <= 8 && std::abs(blended) >= 350) {
        if (blended > 0) {
            blended += center_distance(ksq[BLACK]) * 18 + (14 - manhattan(ksq[WHITE], ksq[BLACK])) * 6;
        } else {
            blended -= center_distance(ksq[WHITE]) * 18 + (14 - manhattan(ksq[WHITE], ksq[BLACK])) * 6;
        }
    }

    constexpr int TEMPO = 14;
    if (pos.side_to_move() == WHITE) return blended + TEMPO;
    return -blended + TEMPO;
}

bool tal_overlay_enabled = true;

// Lightweight Mikhail Tal king-attack overlay added on top of NNUE (zero retraining required).
// Returns 0 in queenless/endgame positions so NNUE endgame precision stays 100% intact.
// Capped cleanly so it seeks sharp attacking compensation WITHOUT blundering material.
Score tal_overlay(const Position& pos) {
    if (!tal_overlay_enabled || tal_aggression <= 100) return 0;

    // Only activate when at least one queen is on the board (middlegame attacking phase)
    if (pos.pieces(QUEEN) == 0) return 0;

    int phase = popcount(pos.pieces(KNIGHT) | pos.pieces(BISHOP))
              + popcount(pos.pieces(ROOK)) * 2
              + popcount(pos.pieces(QUEEN)) * 4;
    if (phase < 10) return 0;

    Bitboard occ = pos.occupied();
    Bitboard pawns[COLOR_NB] = { pos.pieces(WHITE, PAWN), pos.pieces(BLACK, PAWN) };
    Square ksq[COLOR_NB] = { pos.king_sq(WHITE), pos.king_sq(BLACK) };
    Bitboard kzone[COLOR_NB] = {
        bb::king_zone[WHITE][ksq[WHITE]],
        bb::king_zone[BLACK][ksq[BLACK]]
    };

    int att_score[COLOR_NB] = {0, 0};
    for (int ci = 0; ci < 2; ++ci) {
        Color us = static_cast<Color>(ci);
        Color them = ~us;
        int count = 0;
        int units = 0;

        Bitboard nb = pos.pieces(us, KNIGHT);
        while (nb) {
            Bitboard hits = bb::knight_attacks[pop_lsb(nb)] & kzone[them];
            if (hits) { ++count; units += 20 * popcount(hits); }
        }
        Bitboard bb_p = pos.pieces(us, BISHOP);
        while (bb_p) {
            Bitboard hits = bb::bishop_attacks(pop_lsb(bb_p), occ ^ pos.pieces(us, QUEEN)) & kzone[them];
            if (hits) { ++count; units += 20 * popcount(hits); }
        }
        Bitboard rb = pos.pieces(us, ROOK);
        int kf = file_of(ksq[them]);
        while (rb) {
            Square s = pop_lsb(rb);
            Bitboard hits = bb::rook_attacks(s, occ ^ pos.pieces(us, QUEEN) ^ pos.pieces(us, ROOK)) & kzone[them];
            if (hits) { ++count; units += 30 * popcount(hits); }
            int f = file_of(s);
            if (std::abs(f - kf) <= 1 && (FILE_BB[f] & pawns[us]) == 0) {
                att_score[us] += ((FILE_BB[f] & pawns[them]) == 0) ? 14 : 8;
            }
        }
        Bitboard qb = pos.pieces(us, QUEEN);
        while (qb) {
            Bitboard hits = bb::queen_attacks(pop_lsb(qb), occ) & kzone[them];
            if (hits) { ++count; units += 45 * popcount(hits); }
        }

        // Coordinated king attack (2+ pieces hitting the enemy king zone)
        if (count >= 2 && pos.pieces(us, QUEEN) != 0) {
            int idx = std::min(15, units / 24);
            att_score[us] += KING_DANGER_TABLE[idx] / 4;
        }

        // Enemy king stuck in the center under fire
        int ek_r = relative_rank(them, rank_of(ksq[them]));
        if (ek_r == 0 && kf >= 3 && kf <= 4 && count >= 1) {
            att_score[us] += count * 10;
        }
    }

    int raw = att_score[WHITE] - att_score[BLACK];
    if (raw == 0) return 0;

    // Scale strictly by extra Tal aggressiveness above 100 and taper by phase
    int scale = tal_aggression - 100; // e.g. 150 -> 50% overlay strength
    int bonus = (raw * scale * std::min(phase, 24)) / (100 * 24);

    // Safety cap: strong enough to love real Tal sacrifices & attacks, never blindsided into hanging pieces
    int max_cap = std::min(95, 25 + scale);
    bonus = std::clamp(bonus, -max_cap, max_cap);

    return (pos.side_to_move() == WHITE) ? bonus : -bonus;
}

} // namespace eval

} // namespace well
