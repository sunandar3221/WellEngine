#include "nnue.h"
#include <fstream>
#include <cstring>
#include <algorithm>
#include <iostream>

#ifdef __AVX2__
#include <immintrin.h>
#endif

namespace well {

namespace nnue {

bool enabled = false;
bool loaded = false;
Network net;

static constexpr char MAGIC[8] = {'W','E','N','N','U','E','0','1'};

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

    // SCReLU: clamp(x, 0, QA)^2 * w2
    for (int i = 0; i < HIDDEN_SIZE; ++i) {
        int32_t u = std::clamp<int32_t>(us[i], 0, QA);
        int32_t t = std::clamp<int32_t>(them[i], 0, QA);
        sum += static_cast<int64_t>(u * u) * net.w2[0][i];
        sum += static_cast<int64_t>(t * t) * net.w2[1][i];
    }

    // Divide by QA to account for one factor of QA in u*u, then scale to centipawns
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
