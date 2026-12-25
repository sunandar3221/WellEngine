#pragma once

#include <cstdint>
#include <string>
#include <algorithm>
#include <cmath>
#include <array>

namespace well {

using Bitboard = uint64_t;
using Key = uint64_t;
using Score = int32_t;

enum Color : int {
    WHITE = 0,
    BLACK = 1,
    COLOR_NB = 2
};

inline constexpr Color operator~(Color c) {
    return static_cast<Color>(c ^ 1);
}

enum PieceType : int {
    NO_PIECE_TYPE = 0,
    PAWN = 1,
    KNIGHT = 2,
    BISHOP = 3,
    ROOK = 4,
    QUEEN = 5,
    KING = 6,
    PIECE_TYPE_NB = 7
};

enum Piece : int {
    NO_PIECE = 0,
    W_PAWN = 1, W_KNIGHT = 2, W_BISHOP = 3, W_ROOK = 4, W_QUEEN = 5, W_KING = 6,
    B_PAWN = 9, B_KNIGHT = 10, B_BISHOP = 11, B_ROOK = 12, B_QUEEN = 13, B_KING = 14,
    PIECE_NB = 16
};

inline constexpr Piece make_piece(Color c, PieceType pt) {
    return static_cast<Piece>((c << 3) | pt);
}

inline constexpr PieceType piece_type(Piece p) {
    return static_cast<PieceType>(p & 7);
}

inline constexpr Color piece_color(Piece p) {
    return static_cast<Color>((p >> 3) & 1);
}

using Square = int;

enum : Square {
    SQ_A1 = 0, SQ_B1, SQ_C1, SQ_D1, SQ_E1, SQ_F1, SQ_G1, SQ_H1,
    SQ_A2, SQ_B2, SQ_C2, SQ_D2, SQ_E2, SQ_F2, SQ_G2, SQ_H2,
    SQ_A3, SQ_B3, SQ_C3, SQ_D3, SQ_E3, SQ_F3, SQ_G3, SQ_H3,
    SQ_A4, SQ_B4, SQ_C4, SQ_D4, SQ_E4, SQ_F4, SQ_G4, SQ_H4,
    SQ_A5, SQ_B5, SQ_C5, SQ_D5, SQ_E5, SQ_F5, SQ_G5, SQ_H5,
    SQ_A6, SQ_B6, SQ_C6, SQ_D6, SQ_E6, SQ_F6, SQ_G6, SQ_H6,
    SQ_A7, SQ_B7, SQ_C7, SQ_D7, SQ_E7, SQ_F7, SQ_G7, SQ_H7,
    SQ_A8, SQ_B8, SQ_C8, SQ_D8, SQ_E8, SQ_F8, SQ_G8, SQ_H8,
    SQ_NONE = 64,
    SQ_NB = 64
};

inline constexpr int file_of(Square s) { return s & 7; }
inline constexpr int rank_of(Square s) { return s >> 3; }
inline constexpr Square make_square(int f, int r) { return (r << 3) | f; }
inline constexpr Square flip_rank(Square s) { return s ^ 56; }
inline constexpr int relative_rank(Color c, int r) { return c == WHITE ? r : (7 - r); }
inline constexpr Square relative_square(Color c, Square s) { return c == WHITE ? s : flip_rank(s); }

inline std::string square_to_string(Square s) {
    if (s < 0 || s >= 64) return "-";
    std::string str;
    str += static_cast<char>('a' + file_of(s));
    str += static_cast<char>('1' + rank_of(s));
    return str;
}

inline Square string_to_square(const std::string& str) {
    if (str.size() < 2) return SQ_NONE;
    int f = str[0] - 'a';
    int r = str[1] - '1';
    if (f < 0 || f > 7 || r < 0 || r > 7) return SQ_NONE;
    return make_square(f, r);
}

enum MoveFlags : uint32_t {
    MF_NONE = 0,
    MF_CAPTURE = 1 << 0,
    MF_EN_PASSANT = 1 << 1,
    MF_CASTLE = 1 << 2,
    MF_DOUBLE_PUSH = 1 << 3
};

// Move encoding (32-bit):
// bits 0-5:   from square (6 bits)
// bits 6-11:  to square (6 bits)
// bits 12-14: promo piece type (0 if none, 2..5)
// bits 15-18: flags (MoveFlags)
using Move = uint32_t;
constexpr Move MOVE_NONE = 0;

inline constexpr Move make_move(Square from, Square to, PieceType promo = NO_PIECE_TYPE, uint32_t flags = MF_NONE) {
    return static_cast<uint32_t>(from)
         | (static_cast<uint32_t>(to) << 6)
         | (static_cast<uint32_t>(promo) << 12)
         | (flags << 15);
}

inline constexpr Square move_from(Move m) { return static_cast<Square>(m & 0x3F); }
inline constexpr Square move_to(Move m) { return static_cast<Square>((m >> 6) & 0x3F); }
inline constexpr PieceType move_promo(Move m) { return static_cast<PieceType>((m >> 12) & 0x7); }
inline constexpr uint32_t move_flags(Move m) { return (m >> 15) & 0xF; }
inline constexpr bool move_is_capture(Move m) { return (move_flags(m) & MF_CAPTURE) != 0; }
inline constexpr bool move_is_ep(Move m) { return (move_flags(m) & MF_EN_PASSANT) != 0; }
inline constexpr bool move_is_castle(Move m) { return (move_flags(m) & MF_CASTLE) != 0; }
inline constexpr bool move_is_double_push(Move m) { return (move_flags(m) & MF_DOUBLE_PUSH) != 0; }

inline std::string move_to_uci(Move m) {
    if (m == MOVE_NONE) return "0000";
    std::string s = square_to_string(move_from(m)) + square_to_string(move_to(m));
    PieceType p = move_promo(m);
    if (p == KNIGHT) s += 'n';
    else if (p == BISHOP) s += 'b';
    else if (p == ROOK) s += 'r';
    else if (p == QUEEN) s += 'q';
    return s;
}

enum CastlingRights : uint8_t {
    NO_CASTLING = 0,
    WHITE_OO  = 1 << 0,
    WHITE_OOO = 1 << 1,
    BLACK_OO  = 1 << 2,
    BLACK_OOO = 1 << 3,
    ALL_CASTLING = 15
};

// Score constants
constexpr Score SCORE_INF  = 32000;
constexpr Score SCORE_MATE = 31000;
constexpr Score SCORE_MATE_IN_MAX = SCORE_MATE - 128;
constexpr Score SCORE_DRAW = 0;

constexpr int MAX_PLY = 128;
constexpr int MAX_MOVES = 256;

// Bitboard primitives
inline constexpr Bitboard sq_bb(Square s) { return Bitboard(1) << s; }

inline int popcount(Bitboard b) {
    return __builtin_popcountll(b);
}

inline Square lsb(Bitboard b) {
    return static_cast<Square>(__builtin_ctzll(b));
}

inline Square pop_lsb(Bitboard& b) {
    Square s = lsb(b);
    b &= b - 1;
    return s;
}

inline constexpr Bitboard FILE_A_BB = 0x0101010101010101ULL;
inline constexpr Bitboard FILE_B_BB = FILE_A_BB << 1;
inline constexpr Bitboard FILE_C_BB = FILE_A_BB << 2;
inline constexpr Bitboard FILE_D_BB = FILE_A_BB << 3;
inline constexpr Bitboard FILE_E_BB = FILE_A_BB << 4;
inline constexpr Bitboard FILE_F_BB = FILE_A_BB << 5;
inline constexpr Bitboard FILE_G_BB = FILE_A_BB << 6;
inline constexpr Bitboard FILE_H_BB = FILE_A_BB << 7;

inline constexpr Bitboard RANK_1_BB = 0x00000000000000FFULL;
inline constexpr Bitboard RANK_2_BB = RANK_1_BB << 8;
inline constexpr Bitboard RANK_3_BB = RANK_1_BB << 16;
inline constexpr Bitboard RANK_4_BB = RANK_1_BB << 24;
inline constexpr Bitboard RANK_5_BB = RANK_1_BB << 32;
inline constexpr Bitboard RANK_6_BB = RANK_1_BB << 40;
inline constexpr Bitboard RANK_7_BB = RANK_1_BB << 48;
inline constexpr Bitboard RANK_8_BB = RANK_1_BB << 56;

inline constexpr Bitboard FILE_BB[8] = {
    FILE_A_BB, FILE_B_BB, FILE_C_BB, FILE_D_BB,
    FILE_E_BB, FILE_F_BB, FILE_G_BB, FILE_H_BB
};

inline constexpr Bitboard RANK_BB[8] = {
    RANK_1_BB, RANK_2_BB, RANK_3_BB, RANK_4_BB,
    RANK_5_BB, RANK_6_BB, RANK_7_BB, RANK_8_BB
};

inline constexpr Bitboard shift_north(Bitboard b) { return b << 8; }
inline constexpr Bitboard shift_south(Bitboard b) { return b >> 8; }
inline constexpr Bitboard shift_east(Bitboard b)  { return (b & ~FILE_H_BB) << 1; }
inline constexpr Bitboard shift_west(Bitboard b)  { return (b & ~FILE_A_BB) >> 1; }
inline constexpr Bitboard shift_ne(Bitboard b)    { return (b & ~FILE_H_BB) << 9; }
inline constexpr Bitboard shift_nw(Bitboard b)    { return (b & ~FILE_A_BB) << 7; }
inline constexpr Bitboard shift_se(Bitboard b)    { return (b & ~FILE_H_BB) >> 7; }
inline constexpr Bitboard shift_sw(Bitboard b)    { return (b & ~FILE_A_BB) >> 9; }

struct MoveList {
    Move moves[MAX_MOVES];
    int count = 0;

    void push(Move m) { moves[count++] = m; }
    void clear() { count = 0; }
    Move* begin() { return moves; }
    Move* end() { return moves + count; }
    const Move* begin() const { return moves; }
    const Move* end() const { return moves + count; }
};

} // namespace well
