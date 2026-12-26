#pragma once

#include "position.h"
#include <array>
#include <string>
#include <cstdint>

namespace well {

namespace nnue {

// Legacy WENNUE02 constants (768 -> 256x2 -> 1)
constexpr int V2_INPUT_SIZE = 768;
constexpr int V2_HIDDEN_SIZE = 256;

// New WENNUE03 constants (4 king buckets x 768 -> 512x2 -> 8 output buckets)
constexpr int KING_BUCKETS = 4;
constexpr int V3_INPUT_SIZE = KING_BUCKETS * 768; // 3072
constexpr int V3_HIDDEN_SIZE = 512;
constexpr int OUTPUT_BUCKETS = 8;

// Keep max sizes for Accumulator storage
constexpr int INPUT_SIZE = V2_INPUT_SIZE;
constexpr int HIDDEN_SIZE = V3_HIDDEN_SIZE;

constexpr int QA = 255;           // accumulator quantization scale
constexpr int QB = 64;            // output weight quantization scale
constexpr int EVAL_SCALE = 400;   // centipawn scaling

extern bool enabled;
extern bool loaded;
extern int version;               // 2 = WENNUE02, 3 = WENNUE03

// Relative king bucket from a rank-flipped square (0..63, perspective's own side at rank 0)
inline constexpr int king_bucket_rel(Square rksq) {
    int rank = rksq >> 3;
    int file = rksq & 7;
    int mf = (file >= 4) ? (file ^ 7) : file; // mirror horizontally into 0..3
    if (rank == 0) return (mf <= 1) ? 0 : 1;  // 0: castled corner, 1: uncastled center
    if (rank <= 2) return 2;                  // 2: lifted / safe ranks 2-3
    return 3;                                 // 3: active / endgame ranks 4-8
}

inline constexpr int output_bucket(int piece_count) {
    int b = (piece_count - 2) / 4;
    return (b < 0) ? 0 : ((b >= OUTPUT_BUCKETS) ? (OUTPUT_BUCKETS - 1) : b);
}

// WENNUE02 feature index
inline constexpr int feature_index_v2(Color persp, Color piece_col, PieceType pt, Square sq) {
    int c = (persp == piece_col) ? 0 : 1;
    int s = (persp == WHITE) ? sq : (sq ^ 56);
    return c * 384 + (static_cast<int>(pt) - 1) * 64 + s;
}

// WENNUE03 feature index (4 king buckets + horizontal mirroring)
inline constexpr int feature_index_v3(Color persp, Square king_sq, Color piece_col, PieceType pt, Square sq) {
    Square rksq = (persp == WHITE) ? king_sq : (king_sq ^ 56);
    int hm = ((rksq & 7) >= 4) ? 7 : 0;
    int kb = king_bucket_rel(rksq);
    int c = (persp == piece_col) ? 0 : 1;
    int s = ((persp == WHITE) ? sq : (sq ^ 56)) ^ hm;
    return kb * 768 + c * 384 + (static_cast<int>(pt) - 1) * 64 + s;
}

// Backwards-compatible alias
inline constexpr int feature_index(Color persp, Color piece_col, PieceType pt, Square sq) {
    return feature_index_v2(persp, piece_col, pt, sq);
}

struct alignas(32) Accumulator {
    int16_t vals[COLOR_NB][V3_HIDDEN_SIZE];
};

// WENNUE02 network
struct NetworkV2 {
    alignas(32) int16_t w1[V2_INPUT_SIZE][V2_HIDDEN_SIZE];
    alignas(32) int16_t b1[V2_HIDDEN_SIZE];
    alignas(32) int16_t w2[COLOR_NB][V2_HIDDEN_SIZE];
    int32_t b2;
};

// WENNUE03 network
struct NetworkV3 {
    alignas(32) int16_t w1[V3_INPUT_SIZE][V3_HIDDEN_SIZE];
    alignas(32) int16_t b1[V3_HIDDEN_SIZE];
    alignas(32) int16_t w2[OUTPUT_BUCKETS][COLOR_NB][V3_HIDDEN_SIZE];
    int32_t b2[OUTPUT_BUCKETS];
};

extern NetworkV2 net_v2;
extern NetworkV3 net_v3;

bool load(const std::string& path);
void refresh(const Position& pos, Accumulator& acc);
void refresh_perspective(const Position& pos, Accumulator& acc, Color persp);
void apply_move(const Position& pos, Accumulator& acc, Move m, Piece moving, Piece captured);

// Evaluate using an already-updated accumulator
Score evaluate(const Accumulator& acc, const Position& pos);

// Convenience full refresh evaluation (for standalone eval / testing)
Score evaluate(const Position& pos);

} // namespace nnue

} // namespace well
