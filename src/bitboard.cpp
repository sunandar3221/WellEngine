#include "bitboard.h"

#ifdef __BMI2__
#include <immintrin.h>
#endif

namespace well {

namespace bb {

Bitboard pawn_attacks[COLOR_NB][SQ_NB];
Bitboard knight_attacks[SQ_NB];
Bitboard king_attacks[SQ_NB];
Bitboard king_zone[COLOR_NB][SQ_NB];
Bitboard passed_pawn_mask[COLOR_NB][SQ_NB];
Bitboard isolated_pawn_mask[8];
Bitboard forward_file_mask[COLOR_NB][SQ_NB];
Bitboard line_between[SQ_NB][SQ_NB];

static Bitboard bishop_masks[SQ_NB];
static Bitboard rook_masks[SQ_NB];

#ifdef __BMI2__
static Bitboard bishop_table[SQ_NB][512];
static Bitboard rook_table[SQ_NB][4096];
#endif

static Bitboard sliding_attacks_slow(Square s, Bitboard occ, const int df[4], const int dr[4]) {
    Bitboard attacks = 0;
    int sf = file_of(s), sr = rank_of(s);
    for (int d = 0; d < 4; ++d) {
        int f = sf + df[d];
        int r = sr + dr[d];
        while (f >= 0 && f < 8 && r >= 0 && r < 8) {
            Square sq = make_square(f, r);
            attacks |= sq_bb(sq);
            if (occ & sq_bb(sq)) break;
            f += df[d];
            r += dr[d];
        }
    }
    return attacks;
}

static Bitboard rook_attacks_slow(Square s, Bitboard occ) {
    static constexpr int df[4] = {1, -1, 0, 0};
    static constexpr int dr[4] = {0, 0, 1, -1};
    return sliding_attacks_slow(s, occ, df, dr);
}

static Bitboard bishop_attacks_slow(Square s, Bitboard occ) {
    static constexpr int df[4] = {1, 1, -1, -1};
    static constexpr int dr[4] = {1, -1, 1, -1};
    return sliding_attacks_slow(s, occ, df, dr);
}

static Bitboard make_bishop_mask(Square s) {
    Bitboard m = 0;
    int sf = file_of(s), sr = rank_of(s);
    static constexpr int df[4] = {1, 1, -1, -1};
    static constexpr int dr[4] = {1, -1, 1, -1};
    for (int d = 0; d < 4; ++d) {
        int f = sf + df[d], r = sr + dr[d];
        while (f >= 1 && f <= 6 && r >= 1 && r <= 6) {
            m |= sq_bb(make_square(f, r));
            f += df[d];
            r += dr[d];
        }
    }
    return m;
}

static Bitboard make_rook_mask(Square s) {
    Bitboard m = 0;
    int sf = file_of(s), sr = rank_of(s);
    for (int f = sf + 1; f <= 6; ++f) m |= sq_bb(make_square(f, sr));
    for (int f = sf - 1; f >= 1; --f) m |= sq_bb(make_square(f, sr));
    for (int r = sr + 1; r <= 6; ++r) m |= sq_bb(make_square(sf, r));
    for (int r = sr - 1; r >= 1; --r) m |= sq_bb(make_square(sf, r));
    return m;
}

void init() {
    for (Square s = 0; s < SQ_NB; ++s) {
        Bitboard b = sq_bb(s);

        // Pawn attacks
        pawn_attacks[WHITE][s] = shift_ne(b) | shift_nw(b);
        pawn_attacks[BLACK][s] = shift_se(b) | shift_sw(b);

        // Knight attacks
        Bitboard k = 0;
        int f = file_of(s), r = rank_of(s);
        static constexpr int kdf[8] = {1, 2, 2, 1, -1, -2, -2, -1};
        static constexpr int kdr[8] = {2, 1, -1, -2, -2, -1, 1, 2};
        for (int i = 0; i < 8; ++i) {
            int nf = f + kdf[i], nr = r + kdr[i];
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
                k |= sq_bb(make_square(nf, nr));
        }
        knight_attacks[s] = k;

        // King attacks
        Bitboard kg = 0;
        for (int df = -1; df <= 1; ++df) {
            for (int dr = -1; dr <= 1; ++dr) {
                if (df == 0 && dr == 0) continue;
                int nf = f + df, nr = r + dr;
                if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
                    kg |= sq_bb(make_square(nf, nr));
            }
        }
        king_attacks[s] = kg;

        // Expanded king zone (for Mikhail Tal king attack scoring)
        king_zone[WHITE][s] = kg | shift_north(kg) | b;
        king_zone[BLACK][s] = kg | shift_south(kg) | b;

        // Passed pawn & forward file masks
        Bitboard wf = 0, bf = 0, wp = 0, bp = 0;
        for (int rr = r + 1; rr < 8; ++rr) {
            wf |= sq_bb(make_square(f, rr));
            for (int df = -1; df <= 1; ++df) {
                if (f + df >= 0 && f + df < 8)
                    wp |= sq_bb(make_square(f + df, rr));
            }
        }
        for (int rr = r - 1; rr >= 0; --rr) {
            bf |= sq_bb(make_square(f, rr));
            for (int df = -1; df <= 1; ++df) {
                if (f + df >= 0 && f + df < 8)
                    bp |= sq_bb(make_square(f + df, rr));
            }
        }
        forward_file_mask[WHITE][s] = wf;
        forward_file_mask[BLACK][s] = bf;
        passed_pawn_mask[WHITE][s] = wp;
        passed_pawn_mask[BLACK][s] = bp;

        // Sliding masks & BMI2 PEXT tables
        bishop_masks[s] = make_bishop_mask(s);
        rook_masks[s] = make_rook_mask(s);

#ifdef __BMI2__
        {
            Bitboard mask = bishop_masks[s];
            Bitboard subset = 0;
            do {
                uint64_t idx = _pext_u64(subset, mask);
                bishop_table[s][idx] = bishop_attacks_slow(s, subset);
                subset = (subset - mask) & mask;
            } while (subset);
        }
        {
            Bitboard mask = rook_masks[s];
            Bitboard subset = 0;
            do {
                uint64_t idx = _pext_u64(subset, mask);
                rook_table[s][idx] = rook_attacks_slow(s, subset);
                subset = (subset - mask) & mask;
            } while (subset);
        }
#endif
    }

    for (int f = 0; f < 8; ++f) {
        Bitboard m = 0;
        if (f > 0) m |= FILE_BB[f - 1];
        if (f < 7) m |= FILE_BB[f + 1];
        isolated_pawn_mask[f] = m;
    }

    for (Square a = 0; a < SQ_NB; ++a) {
        for (Square b = 0; b < SQ_NB; ++b) {
            line_between[a][b] = 0;
            if (a == b) continue;
            int df = file_of(b) - file_of(a);
            int dr = rank_of(b) - rank_of(a);
            if (df == 0 || dr == 0 || std::abs(df) == std::abs(dr)) {
                int sf = (df == 0) ? 0 : (df > 0 ? 1 : -1);
                int sr = (dr == 0) ? 0 : (dr > 0 ? 1 : -1);
                int f = file_of(a) + sf;
                int r = rank_of(a) + sr;
                while (f != file_of(b) || r != rank_of(b)) {
                    line_between[a][b] |= sq_bb(make_square(f, r));
                    f += sf;
                    r += sr;
                }
            }
        }
    }
}

Bitboard bishop_attacks(Square s, Bitboard occ) {
#ifdef __BMI2__
    return bishop_table[s][_pext_u64(occ, bishop_masks[s])];
#else
    return bishop_attacks_slow(s, occ);
#endif
}

Bitboard rook_attacks(Square s, Bitboard occ) {
#ifdef __BMI2__
    return rook_table[s][_pext_u64(occ, rook_masks[s])];
#else
    return rook_attacks_slow(s, occ);
#endif
}

} // namespace bb

} // namespace well
