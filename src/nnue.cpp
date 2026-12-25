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
Network net;

static constexpr char MAGIC[8] = {'W','E','N','N','U','E','0','2'};

bool load(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;

    char magic[8];
    if (!ifs.read(magic, 8)) return false;
    if (std::memcmp(magic, MAGIC, 8) != 0) return false;

    int32_t in_sz = 0, h_sz = 0;
    ifs.read(reinterpret_cast<char*>(&in_sz), sizeof(in_sz));
    ifs.read(reinterpret_cast<char*>(&h_sz), sizeof(h_sz));
    if (in_sz != INPUT_SIZE || h_sz != HIDDEN_SIZE) return false;

    ifs.read(reinterpret_cast<char*>(net.w1), sizeof(net.w1));
    ifs.read(reinterpret_cast<char*>(net.b1), sizeof(net.b1));
    ifs.read(reinterpret_cast<char*>(net.w2), sizeof(net.w2));
    ifs.read(reinterpret_cast<char*>(&net.b2), sizeof(net.b2));

    if (!ifs) return false;
    loaded = true;
    enabled = true;
    return true;
}

static inline void vec_add(int16_t* dst, const int16_t* src) {
#ifdef __AVX2__
    for (int i = 0; i < HIDDEN_SIZE; i += 16) {
        __m256i d = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst + i));
        __m256i s = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i));
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_add_epi16(d, s));
    }
#elif defined(__ARM_NEON)
    for (int i = 0; i < HIDDEN_SIZE; i += 8) {
        int16x8_t d = vld1q_s16(dst + i);
        int16x8_t s = vld1q_s16(src + i);
        vst1q_s16(dst + i, vaddq_s16(d, s));
    }
#else
    for (int i = 0; i < HIDDEN_SIZE; ++i) dst[i] += src[i];
#endif
}

static inline void vec_sub(int16_t* dst, const int16_t* src) {
#ifdef __AVX2__
    for (int i = 0; i < HIDDEN_SIZE; i += 16) {
        __m256i d = _mm256_load_si256(reinterpret_cast<const __m256i*>(dst + i));
        __m256i s = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + i));
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_sub_epi16(d, s));
    }
#elif defined(__ARM_NEON)
    for (int i = 0; i < HIDDEN_SIZE; i += 8) {
        int16x8_t d = vld1q_s16(dst + i);
        int16x8_t s = vld1q_s16(src + i);
        vst1q_s16(dst + i, vsubq_s16(d, s));
    }
#else
    for (int i = 0; i < HIDDEN_SIZE; ++i) dst[i] -= src[i];
#endif
}

void update_feature_add(Accumulator& acc, Color piece_col, PieceType pt, Square sq) {
    int wi = feature_index(WHITE, piece_col, pt, sq);
    int bi = feature_index(BLACK, piece_col, pt, sq);
    vec_add(acc.vals[WHITE], net.w1[wi]);
    vec_add(acc.vals[BLACK], net.w1[bi]);
}

void update_feature_sub(Accumulator& acc, Color piece_col, PieceType pt, Square sq) {
    int wi = feature_index(WHITE, piece_col, pt, sq);
    int bi = feature_index(BLACK, piece_col, pt, sq);
    vec_sub(acc.vals[WHITE], net.w1[wi]);
    vec_sub(acc.vals[BLACK], net.w1[bi]);
}

void refresh(const Position& pos, Accumulator& acc) {
    std::memcpy(acc.vals[WHITE], net.b1, sizeof(net.b1));
    std::memcpy(acc.vals[BLACK], net.b1, sizeof(net.b1));

    Bitboard occ = pos.occupied();
    while (occ) {
        Square s = pop_lsb(occ);
        Piece p = pos.piece_on(s);
        update_feature_add(acc, piece_color(p), piece_type(p), s);
    }
}

Score evaluate(const Accumulator& acc, Color stm) {
    const int16_t* us = acc.vals[stm];
    const int16_t* them = acc.vals[~stm];

    int64_t sum = 0;

#ifdef __AVX2__
    const __m256i zero = _mm256_setzero_si256();
    const __m256i qa_v = _mm256_set1_epi16(static_cast<int16_t>(QA));
    __m256i vsum0 = _mm256_setzero_si256();
    __m256i vsum1 = _mm256_setzero_si256();

    for (int i = 0; i < HIDDEN_SIZE; i += 16) {
        // Side to move
        __m256i u = _mm256_load_si256(reinterpret_cast<const __m256i*>(us + i));
        u = _mm256_max_epi16(zero, _mm256_min_epi16(qa_v, u));
        __m256i wu = _mm256_load_si256(reinterpret_cast<const __m256i*>(net.w2[0] + i));
        __m256i uw = _mm256_mullo_epi16(u, wu);
        vsum0 = _mm256_add_epi32(vsum0, _mm256_madd_epi16(u, uw));

        // Opponent
        __m256i t = _mm256_load_si256(reinterpret_cast<const __m256i*>(them + i));
        t = _mm256_max_epi16(zero, _mm256_min_epi16(qa_v, t));
        __m256i wt = _mm256_load_si256(reinterpret_cast<const __m256i*>(net.w2[1] + i));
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
    int64x2_t vsum0 = vdupq_n_s64(0);
    int64x2_t vsum1 = vdupq_n_s64(0);

    for (int i = 0; i < HIDDEN_SIZE; i += 8) {
        // Side to move
        int16x8_t u = vmaxq_s16(zero, vminq_s16(qa_v, vld1q_s16(us + i)));
        int16x8_t wu = vld1q_s16(net.w2[0] + i);
        int32x4_t u2_lo = vmull_s16(vget_low_s16(u), vget_low_s16(u));
        int32x4_t u2_hi = vmull_s16(vget_high_s16(u), vget_high_s16(u));
        int32x4_t wu_lo = vmovl_s16(vget_low_s16(wu));
        int32x4_t wu_hi = vmovl_s16(vget_high_s16(wu));
        vsum0 = vmlal_s32(vsum0, vget_low_s32(u2_lo), vget_low_s32(wu_lo));
        vsum0 = vmlal_s32(vsum0, vget_high_s32(u2_lo), vget_high_s32(wu_lo));
        vsum0 = vmlal_s32(vsum0, vget_low_s32(u2_hi), vget_low_s32(wu_hi));
        vsum0 = vmlal_s32(vsum0, vget_high_s32(u2_hi), vget_high_s32(wu_hi));

        // Opponent
        int16x8_t t = vmaxq_s16(zero, vminq_s16(qa_v, vld1q_s16(them + i)));
        int16x8_t wt = vld1q_s16(net.w2[1] + i);
        int32x4_t t2_lo = vmull_s16(vget_low_s16(t), vget_low_s16(t));
        int32x4_t t2_hi = vmull_s16(vget_high_s16(t), vget_high_s16(t));
        int32x4_t wt_lo = vmovl_s16(vget_low_s16(wt));
        int32x4_t wt_hi = vmovl_s16(vget_high_s16(wt));
        vsum1 = vmlal_s32(vsum1, vget_low_s32(t2_lo), vget_low_s32(wt_lo));
        vsum1 = vmlal_s32(vsum1, vget_high_s32(t2_lo), vget_high_s32(wt_lo));
        vsum1 = vmlal_s32(vsum1, vget_low_s32(t2_hi), vget_low_s32(wt_hi));
        vsum1 = vmlal_s32(vsum1, vget_high_s32(t2_hi), vget_high_s32(wt_hi));
    }

    int64x2_t total = vaddq_s64(vsum0, vsum1);
    sum = vgetq_lane_s64(total, 0) + vgetq_lane_s64(total, 1);
#else
    for (int i = 0; i < HIDDEN_SIZE; ++i) {
        int32_t u = std::clamp<int32_t>(us[i], 0, QA);
        int32_t t = std::clamp<int32_t>(them[i], 0, QA);
        sum += static_cast<int64_t>(u * u) * net.w2[0][i];
        sum += static_cast<int64_t>(t * t) * net.w2[1][i];
    }
#endif

    int64_t out = (sum / QA) + net.b2;
    int64_t cp = (out * EVAL_SCALE) / (static_cast<int64_t>(QA) * QB);
    return static_cast<Score>(std::clamp<int64_t>(cp, -SCORE_MATE_IN_MAX + 100, SCORE_MATE_IN_MAX - 100));
}

Score evaluate(const Position& pos) {
    Accumulator acc;
    refresh(pos, acc);
    return evaluate(acc, pos.side_to_move());
}

} // namespace nnue

} // namespace well
