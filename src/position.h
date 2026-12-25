#pragma once

#include "types.h"
#include "bitboard.h"
#include "zobrist.h"
#include <string>

namespace well {

struct UndoInfo {
    Piece captured;
    uint8_t castling;
    Square ep_sq;
    int halfmove;
    Key hash;
};

class Position {
public:
    Position();

    void set_startpos();
    bool set_fen(const std::string& fen);
    std::string get_fen() const;
    void print() const;

    Piece piece_on(Square s) const { return board_[s]; }
    Bitboard pieces(Color c) const { return color_bb_[c]; }
    Bitboard pieces(PieceType pt) const { return type_bb_[pt]; }
    Bitboard pieces(Color c, PieceType pt) const { return color_bb_[c] & type_bb_[pt]; }
    Bitboard occupied() const { return color_bb_[WHITE] | color_bb_[BLACK]; }

    Square king_sq(Color c) const { return king_sq_[c]; }
    Color side_to_move() const { return side_; }
    uint8_t castling_rights() const { return castling_; }
    Square ep_square() const { return ep_sq_; }
    int halfmove_clock() const { return halfmove_; }
    int fullmove_number() const { return fullmove_; }
    Key hash() const { return hash_; }

    bool is_attacked(Square s, Color by) const;
    Bitboard attackers_to(Square s, Bitboard occ) const;
    bool see_ge(Move m, int threshold) const;
    bool in_check(Color c) const { return is_attacked(king_sq_[c], ~c); }
    bool in_check() const { return in_check(side_); }

    bool make_move(Move m, UndoInfo& undo);
    void unmake_move(Move m, const UndoInfo& undo);
    void make_null_move(UndoInfo& undo);
    void unmake_null_move(const UndoInfo& undo);

    bool is_repetition() const;
    bool is_draw() const;
    bool has_non_pawn_material(Color c) const {
        return (pieces(c, KNIGHT) | pieces(c, BISHOP) | pieces(c, ROOK) | pieces(c, QUEEN)) != 0;
    }

    int game_ply() const { return hist_len_; }

private:
    void clear();
    void put_piece(Piece p, Square s);
    void remove_piece(Square s);
    void move_piece(Square from, Square to);
    Key compute_hash() const;

    Piece board_[SQ_NB];
    Bitboard color_bb_[COLOR_NB];
    Bitboard type_bb_[PIECE_TYPE_NB];
    Square king_sq_[COLOR_NB];

    Color side_;
    uint8_t castling_;
    Square ep_sq_;
    int halfmove_;
    int fullmove_;
    Key hash_;

    Key hash_history_[1024];
    int hist_len_;
};

} // namespace well
