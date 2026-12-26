#include "nnue.h"
#include <fstream>
#include <cstring>
#include <algorithm>
#include <iostream>

#ifdef __AVX2__
#include <immintrin.h>
#elif defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace well {

namespace nnue {

bool enabled = false;
bool loaded = false;
int version = 0;

NetworkV2 net_v2;
NetworkV3 net_v3;

static constexpr char MAGIC_V2[8] = {'W','E','N','N','U','E','0','2'};
static constexpr char MAGIC_V3[8] = {'W','E','N','N','U','E','0','3'};

bool load(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;

    char magic[8];
    if (!ifs.read(magic, 8)) return false;

    if (std::memcmp(magic, MAGIC_V3, 8) == 0) {
        int32_t kb = 0, in_sz = 0, h_sz = 0, ob = 0;
        ifs.read(reinterpret_cast<char*>(&kb), sizeof(kb));
        ifs.read(reinterpret_cast<char*>(&in_sz), sizeof(in_sz));
        ifs.read(reinterpret_cast<char*>(&h_sz), sizeof(h_sz));
        ifs.read(reinterpret_cast<char*>(&ob), sizeof(ob));
        if (kb != KING_BUCKETS || in_sz != V2_INPUT_SIZE || h_sz != V3_HIDDEN_SIZE || ob != OUTPUT_BUCKETS)
            return false;

        ifs.read(reinterpret_cast<char*>(net_v3.w1), sizeof(net_v3.w1));
        ifs.read(reinterpret_cast<char*>(net_v3.b1), sizeof(net_v3.b1));
        ifs.read(reinterpret_cast<char*>(net_v3.w2), sizeof(net_v3.w2));
        ifs.read(reinterpret_cast<char*>(net_v3.b2), sizeof(net_v3.b2));
        if (!ifs) return false;

        version = 3;
        loaded = true;
        enabled = true;
        return true;
    }

    if (std::memcmp(magic, MAGIC_V2, 8) == 0) {
        int32_t in_sz = 0, h_sz = 0;
        ifs.read(reinterpret_cast<char*>(&in_sz), sizeof(in_sz));
        ifs.read(reinterpret_cast<char*>(&h_sz), sizeof(h_sz));
        if (in_sz != V2_INPUT_SIZE || h_sz != V2_HIDDEN_SIZE) return false;

        ifs.read(reinterpret_cast<char*>(net_v2.w1), sizeof(net_v2.w1));
        ifs.read(reinterpret_cast<char*>(net_v2.b1), sizeof(net_v2.b1));
        ifs.read(reinterpret_cast<char*>(net_v2.w2), sizeof(net_v2.w2));
        ifs.read(reinterpret_cast<char*>(&net_v2.b2), sizeof(net_v2.b2));
        if (!ifs) return false;

        version = 2;
        loaded = true;
        enabled = true;
        return true;
    }

    return false;
}

template <int H>
static inline void vec_add(int16_t* dst, const int16_t* src) {
#ifdef __AVX2__
    for (int i = 0; i < H; i += 16) {
        __m256i d = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst + i));
        __m256i s = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i));
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_add_epi16(d, s));
    }
#elif defined(__ARM_NEON)
    for (int i = 0; i < H; i += 8) {
        int16x8_t d = vld1q_s16(dst + i);
        int16x8_t s = vld1q_s16(src + i);
        vst1q_s16(dst + i, vaddq_s16(d, s));
    }
#else
    for (int i = 0; i < H; ++i) dst[i] += src[i];
#endif
}

template <int H>
static inline void vec_sub(int16_t* dst, const int16_t* src) {
#ifdef __AVX2__
    for (int i = 0; i < H; i += 16) {
        __m256i d = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst + i));
        __m256i s = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i));
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_sub_epi16(d, s));
    }
#elif defined(__ARM_NEON)
    for (int i = 0; i < H; i += 8) {
        int16x8_t d = vld1q_s16(dst + i);
        int16x8_t s = vld1q_s16(src + i);
        vst1q_s16(dst + i, vsubq_s16(d, s));
    }
#else
    for (int i = 0; i < H; ++i) dst[i] -= src[i];
#endif
}

static inline void add_feat_v2(Accumulator& acc, Color piece_col, PieceType pt, Square sq) {
    vec_add<V2_HIDDEN_SIZE>(acc.vals[WHITE], net_v2.w1[feature_index_v2(WHITE, piece_col, pt, sq)]);
    vec_add<V2_HIDDEN_SIZE>(acc.vals[BLACK], net_v2.w1[feature_index_v2(BLACK, piece_col, pt, sq)]);
}

static inline void sub_feat_v2(Accumulator& acc, Color piece_col, PieceType pt, Square sq) {
    vec_sub<V2_HIDDEN_SIZE>(acc.vals[WHITE], net_v2.w1[feature_index_v2(WHITE, piece_col, pt, sq)]);
    vec_sub<V2_HIDDEN_SIZE>(acc.vals[BLACK], net_v2.w1[feature_index_v2(BLACK, piece_col, pt, sq)]);
}

static inline void add_feat_v3_persp(Accumulator& acc, Color persp, Square ksq, Color piece_col, PieceType pt, Square sq) {
    vec_add<V3_HIDDEN_SIZE>(acc.vals[persp], net_v3.w1[feature_index_v3(persp, ksq, piece_col, pt, sq)]);
}

static inline void sub_feat_v3_persp(Accumulator& acc, Color persp, Square ksq, Color piece_col, PieceType pt, Square sq) {
    vec_sub<V3_HIDDEN_SIZE>(acc.vals[persp], net_v3.w1[feature_index_v3(persp, ksq, piece_col, pt, sq)]);
}

void refresh_perspective(const Position& pos, Accumulator& acc, Color persp) {
    if (version == 3) {
        std::memcpy(acc.vals[persp], net_v3.b1, sizeof(net_v3.b1));
        Square ksq = pos.king_sq(persp);
        Bitboard occ = pos.occupied();
        while (occ) {
            Square s = pop_lsb(occ);
            Piece p = pos.piece_on(s);
            add_feat_v3_persp(acc, persp, ksq, piece_color(p), piece_type(p), s);
        }
    } else {
        std::memcpy(acc.vals[persp], net_v2.b1, sizeof(net_v2.b1));
        Bitboard occ = pos.occupied();
        while (occ) {
            Square s = pop_lsb(occ);
            Piece p = pos.piece_on(s);
            vec_add<V2_HIDDEN_SIZE>(acc.vals[persp], net_v2.w1[feature_index_v2(persp, piece_color(p), piece_type(p), s)]);
        }
    }
}

void refresh(const Position& pos, Accumulator& acc) {
    if (version == 3) {
        refresh_perspective(pos, acc, WHITE);
        refresh_perspective(pos, acc, BLACK);
    } else {
        std::memcpy(acc.vals[WHITE], net_v2.b1, sizeof(net_v2.b1));
        std::memcpy(acc.vals[BLACK], net_v2.b1, sizeof(net_v2.b1));
        Bitboard occ = pos.occupied();
        while (occ) {
            Square s = pop_lsb(occ);
            Piece p = pos.piece_on(s);
            add_feat_v2(acc, piece_color(p), piece_type(p), s);
        }
    }
}

static inline bool king_bucket_changed(Color persp, Square from, Square to) {
    Square rfrom = (persp == WHITE) ? from : (from ^ 56);
    Square rto = (persp == WHITE) ? to : (to ^ 56);
    bool hm_from = (rfrom & 7) >= 4;
    bool hm_to = (rto & 7) >= 4;
    return hm_from != hm_to || king_bucket_rel(rfrom) != king_bucket_rel(rto);
}

void apply_move(const Position& pos, Accumulator& acc, Move m, Piece moving, Piece captured) {
    Square from = move_from(m);
    Square to = move_to(m);
    Color us = piece_color(moving);
    PieceType pt = piece_type(moving);
    PieceType promo = move_promo(m);

    if (version == 3) {
        bool refresh_us = (pt == KING && king_bucket_changed(us, from, to));
        if (refresh_us) {
            refresh_perspective(pos, acc, us);
            // Still incrementally update opponent perspective
            Color them = ~us;
            Square ksq_t = pos.king_sq(them);
            sub_feat_v3_persp(acc, them, ksq_t, us, pt, from);
            if (captured != NO_PIECE) {
                Square cap_sq = move_is_ep(m) ? ((us == WHITE) ? (to - 8) : (to + 8)) : to;
                sub_feat_v3_persp(acc, them, ksq_t, piece_color(captured), piece_type(captured), cap_sq);
            }
            add_feat_v3_persp(acc, them, ksq_t, us, (promo != NO_PIECE_TYPE) ? promo : pt, to);
            if (move_is_castle(m)) {
                if (to == SQ_G1) { sub_feat_v3_persp(acc, them, ksq_t, WHITE, ROOK, SQ_H1); add_feat_v3_persp(acc, them, ksq_t, WHITE, ROOK, SQ_F1); }
                else if (to == SQ_C1) { sub_feat_v3_persp(acc, them, ksq_t, WHITE, ROOK, SQ_A1); add_feat_v3_persp(acc, them, ksq_t, WHITE, ROOK, SQ_D1); }
                else if (to == SQ_G8) { sub_feat_v3_persp(acc, them, ksq_t, BLACK, ROOK, SQ_H8); add_feat_v3_persp(acc, them, ksq_t, BLACK, ROOK, SQ_F8); }
                else if (to == SQ_C8) { sub_feat_v3_persp(acc, them, ksq_t, BLACK, ROOK, SQ_A8); add_feat_v3_persp(acc, them, ksq_t, BLACK, ROOK, SQ_D8); }
            }
            return;
        }

        Square ksq_w = pos.king_sq(WHITE);
        Square ksq_b = pos.king_sq(BLACK);
        sub_feat_v3_persp(acc, WHITE, ksq_w, us, pt, from);
        sub_feat_v3_persp(acc, BLACK, ksq_b, us, pt, from);
        if (captured != NO_PIECE) {
            Square cap_sq = move_is_ep(m) ? ((us == WHITE) ? (to - 8) : (to + 8)) : to;
            sub_feat_v3_persp(acc, WHITE, ksq_w, piece_color(captured), piece_type(captured), cap_sq);
            sub_feat_v3_persp(acc, BLACK, ksq_b, piece_color(captured), piece_type(captured), cap_sq);
        }
        PieceType placed = (promo != NO_PIECE_TYPE) ? promo : pt;
        add_feat_v3_persp(acc, WHITE, ksq_w, us, placed, to);
        add_feat_v3_persp(acc, BLACK, ksq_b, us, placed, to);
        if (move_is_castle(m)) {
            if (to == SQ_G1) { sub_feat_v3_persp(acc, WHITE, ksq_w, WHITE, ROOK, SQ_H1); add_feat_v3_persp(acc, WHITE, ksq_w, WHITE, ROOK, SQ_F1); sub_feat_v3_persp(acc, BLACK, ksq_b, WHITE, ROOK, SQ_H1); add_feat_v3_persp(acc, BLACK, ksq_b, WHITE, ROOK, SQ_F1); }
            else if (to == SQ_C1) { sub_feat_v3_persp(acc, WHITE, ksq_w, WHITE, ROOK, SQ_A1); add_feat_v3_persp(acc, WHITE, ksq_w, WHITE, ROOK, SQ_D1); sub_feat_v3_persp(acc, BLACK, ksq_b, WHITE, ROOK, SQ_A1); add_feat_v3_persp(acc, BLACK, ksq_b, WHITE, ROOK, SQ_D1); }
            else if (to == SQ_G8) { sub_feat_v3_persp(acc, WHITE, ksq_w, BLACK, ROOK, SQ_H8); add_feat_v3_persp(acc, WHITE, ksq_w, BLACK, ROOK, SQ_F8); sub_feat_v3_persp(acc, BLACK, ksq_b, BLACK, ROOK, SQ_H8); add_feat_v3_persp(acc, BLACK, ksq_b, BLACK, ROOK, SQ_F8); }
            else if (to == SQ_C8) { sub_feat_v3_persp(acc, WHITE, ksq_w, BLACK, ROOK, SQ_A8); add_feat_v3_persp(acc, WHITE, ksq_w, BLACK, ROOK, SQ_D8); sub_feat_v3_persp(acc, BLACK, ksq_b, BLACK, ROOK, SQ_A8); add_feat_v3_persp(acc, BLACK, ksq_b, BLACK, ROOK, SQ_D8); }
        }
        return;
    }

    // WENNUE02 incremental update
    sub_feat_v2(acc, us, pt, from);
    if (captured != NO_PIECE) {
        Square cap_sq = move_is_ep(m) ? ((us == WHITE) ? (to - 8) : (to + 8)) : to;
        sub_feat_v2(acc, piece_color(captured), piece_type(captured), cap_sq);
    }
    add_feat_v2(acc, us, (promo != NO_PIECE_TYPE) ? promo : pt, to);
    if (move_is_castle(m)) {
        if (to == SQ_G1) { sub_feat_v2(acc, WHITE, ROOK, SQ_H1); add_feat_v2(acc, WHITE, ROOK, SQ_F1); }
        else if (to == SQ_C1) { sub_feat_v2(acc, WHITE, ROOK, SQ_A1); add_feat_v2(acc, WHITE, ROOK, SQ_D1); }
        else if (to == SQ_G8) { sub_feat_v2(acc, BLACK, ROOK, SQ_H8); add_feat_v2(acc, BLACK, ROOK, SQ_F8); }
        else if (to == SQ_C8) { sub_feat_v2(acc, BLACK, ROOK, SQ_A8); add_feat_v2(acc, BLACK, ROOK, SQ_D8); }
    }
}

template <int H>
static inline int64_t screlu_dot(const int16_t* us, const int16_t* them, const int16_t* wu_ptr, const int16_t* wt_ptr) {
    int64_t sum = 0;

#ifdef __AVX2__
    const __m256i zero = _mm256_setzero_si256();
    const __m256i qa_v = _mm256_set1_epi16(static_cast<int16_t>(QA));
    __m256i vsum0 = _mm256_setzero_si256();
    __m256i vsum1 = _mm256_setzero_si256();

    for (int i = 0; i < H; i += 16) {
        __m256i u = _mm256_load_si256(reinterpret_cast<const __m256i*>(us + i));
        u = _mm256_max_epi16(zero, _mm256_min_epi16(qa_v, u));
        __m256i wu = _mm256_load_si256(reinterpret_cast<const __m256i*>(wu_ptr + i));
        __m256i uw = _mm256_mullo_epi16(u, wu);
        vsum0 = _mm256_add_epi32(vsum0, _mm256_madd_epi16(u, uw));

        __m256i t = _mm256_load_si256(reinterpret_cast<const __m256i*>(them + i));
        t = _mm256_max_epi16(zero, _mm256_min_epi16(qa_v, t));
        __m256i wt = _mm256_load_si256(reinterpret_cast<const __m256i*>(wt_ptr + i));
        __m256i tw = _mm256_mullo_epi16(t, wt);
        vsum1 = _mm256_add_epi32(vsum1, _mm256_madd_epi16(t, tw));
    }

    __m256i total = _mm256_add_epi32(vsum0, vsum1);
    alignas(32) int32_t lane[8];
    _mm256_store_si256(reinterpret_cast<__m256i*>(lane), total);
    sum = static_cast<int64_t>(lane[0]) + lane[1] + lane[2] + lane[3]
        + static_cast<int64_t>(lane[4]) + lane[5] + lane[6] + lane[7];
#elif defined(__ARM_NEON)
    const int16x8_t zero = vdupq_n_s16(0);
    const int16x8_t qa_v = vdupq_n_s16(static_cast<int16_t>(QA));
    int32x4_t vsum0 = vdupq_n_s32(0);
    int32x4_t vsum1 = vdupq_n_s32(0);

    for (int i = 0; i < H; i += 8) {
        int16x8_t u = vmaxq_s16(zero, vminq_s16(qa_v, vld1q_s16(us + i)));
        int16x8_t wu = vld1q_s16(wu_ptr + i);
        int16x8_t uw = vmulq_s16(u, wu);
        vsum0 = vmlal_s16(vsum0, vget_low_s16(u), vget_low_s16(uw));
        vsum0 = vmlal_s16(vsum0, vget_high_s16(u), vget_high_s16(uw));

        int16x8_t t = vmaxq_s16(zero, vminq_s16(qa_v, vld1q_s16(them + i)));
        int16x8_t wt = vld1q_s16(wt_ptr + i);
        int16x8_t tw = vmulq_s16(t, wt);
        vsum1 = vmlal_s16(vsum1, vget_low_s16(t), vget_low_s16(tw));
        vsum1 = vmlal_s16(vsum1, vget_high_s16(t), vget_high_s16(tw));
    }

    int32x4_t total = vaddq_s32(vsum0, vsum1);
#if defined(__aarch64__)
    sum = static_cast<int64_t>(vaddvq_s32(total));
#else
    int32x2_t pair = vadd_s32(vget_low_s32(total), vget_high_s32(total));
    pair = vpadd_s32(pair, pair);
    sum = static_cast<int64_t>(vget_lane_s32(pair, 0));
#endif
#else
    for (int i = 0; i < H; ++i) {
        int32_t u = std::clamp<int32_t>(us[i], 0, QA);
        int32_t t = std::clamp<int32_t>(them[i], 0, QA);
        sum += static_cast<int64_t>(u * u) * wu_ptr[i];
        sum += static_cast<int64_t>(t * t) * wt_ptr[i];
    }
#endif
    return sum;
}

Score evaluate(const Accumulator& acc, const Position& pos) {
    Color stm = pos.side_to_move();
    const int16_t* us = acc.vals[stm];
    const int16_t* them = acc.vals[~stm];

    int64_t out = 0;
    if (version == 3) {
        int ob = output_bucket(popcount(pos.occupied()));
        int64_t sum = screlu_dot<V3_HIDDEN_SIZE>(us, them, net_v3.w2[ob][0], net_v3.w2[ob][1]);
        out = (sum / QA) + net_v3.b2[ob];
    } else {
        int64_t sum = screlu_dot<V2_HIDDEN_SIZE>(us, them, net_v2.w2[0], net_v2.w2[1]);
        out = (sum / QA) + net_v2.b2;
    }

    int64_t cp = (out * EVAL_SCALE) / (static_cast<int64_t>(QA) * QB);
    return static_cast<Score>(std::clamp<int64_t>(cp, -SCORE_MATE_IN_MAX + 100, SCORE_MATE_IN_MAX - 100));
}

Score evaluate(const Position& pos) {
    Accumulator acc;
    refresh(pos, acc);
    return evaluate(acc, pos);
}

} // namespace nnue

} // namespace well
