#pragma once

#include "position.h"
#include <array>
#include <string>
#include <cstdint>

namespace well {

namespace nnue {

constexpr int INPUT_SIZE = 768;   // 2 * 6 * 64
constexpr int HIDDEN_SIZE = 256;  // per perspective (upgraded from 128 -> 256)
constexpr int QA = 255;           // accumulator quantization scale
constexpr int QB = 64;            // output weight quantization scale
constexpr int EVAL_SCALE = 400;   // centipawn scaling

extern bool enabled;
extern bool loaded;

// Feature index for perspective `persp` (WHITE or BLACK)
inline constexpr int feature_index(Color persp, Color piece_col, PieceType pt, Square sq) {
    int c = (persp == piece_col) ? 0 : 1;
    int s = (persp == WHITE) ? sq : (sq ^ 56);
    return c * 384 + (static_cast<int>(pt) - 1) * 64 + s;
}

struct alignas(32) Accumulator {
    int16_t vals[COLOR_NB][HIDDEN_SIZE];
};

struct Network {
    alignas(32) int16_t w1[INPUT_SIZE][HIDDEN_SIZE];
    alignas(32) int16_t b1[HIDDEN_SIZE];
    alignas(32) int16_t w2[COLOR_NB][HIDDEN_SIZE];
    int32_t b2;
};

extern Network net;

bool load(const std::string& path);
void refresh(const Position& pos, Accumulator& acc);
void update_feature_add(Accumulator& acc, Color piece_col, PieceType pt, Square sq);
void update_feature_sub(Accumulator& acc, Color piece_col, PieceType pt, Square sq);

// Evaluate using an already-updated accumulator
Score evaluate(const Accumulator& acc, Color stm);

// Convenience full refresh evaluation (for standalone eval / testing)
Score evaluate(const Position& pos);

} // namespace nnue

} // namespace well
