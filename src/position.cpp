#include "position.h"
#include <iostream>
#include <sstream>
#include <cctype>
#include <cstring>

namespace well {

static const uint8_t castling_mask[SQ_NB] = {
    13, 15, 15, 15, 12, 15, 15, 14, // rank 1
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
     7, 15, 15, 15,  3, 15, 15, 11  // rank 8
};

Position::Position() {
    clear();
}

void Position::clear() {
    std::memset(board_, 0, sizeof(board_));
    std::memset(color_bb_, 0, sizeof(color_bb_));
    std::memset(type_bb_, 0, sizeof(type_bb_));
    king_sq_[WHITE] = SQ_NONE;
    king_sq_[BLACK] = SQ_NONE;
    side_ = WHITE;
    castling_ = NO_CASTLING;
    ep_sq_ = SQ_NONE;
    halfmove_ = 0;
    fullmove_ = 1;
    hash_ = 0;
    hist_len_ = 0;
}

void Position::put_piece(Piece p, Square s) {
    board_[s] = p;
    Bitboard b = sq_bb(s);
    Color c = piece_color(p);
    PieceType pt = piece_type(p);
    color_bb_[c] |= b;
    type_bb_[pt] |= b;
    if (pt == KING) king_sq_[c] = s;
    hash_ ^= zobrist::piece_keys[p][s];
}

void Position::remove_piece(Square s) {
    Piece p = board_[s];
    if (p == NO_PIECE) return;
    Bitboard b = sq_bb(s);
    Color c = piece_color(p);
    PieceType pt = piece_type(p);
    color_bb_[c] ^= b;
    type_bb_[pt] ^= b;
    board_[s] = NO_PIECE;
    hash_ ^= zobrist::piece_keys[p][s];
}

void Position::move_piece(Square from, Square to) {
    Piece p = board_[from];
    Bitboard ft = sq_bb(from) | sq_bb(to);
    Color c = piece_color(p);
    PieceType pt = piece_type(p);
    color_bb_[c] ^= ft;
    type_bb_[pt] ^= ft;
    board_[from] = NO_PIECE;
    board_[to] = p;
    if (pt == KING) king_sq_[c] = to;
    hash_ ^= zobrist::piece_keys[p][from] ^ zobrist::piece_keys[p][to];
}

Key Position::compute_hash() const {
    Key k = 0;
    for (Square s = 0; s < SQ_NB; ++s) {
        if (board_[s] != NO_PIECE) k ^= zobrist::piece_keys[board_[s]][s];
    }
    k ^= zobrist::castling_keys[castling_];
    k ^= zobrist::ep_keys[ep_sq_ == SQ_NONE ? 8 : file_of(ep_sq_)];
    if (side_ == BLACK) k ^= zobrist::side_key;
    return k;
}

void Position::set_startpos() {
    set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

bool Position::set_fen(const std::string& fen) {
    clear();
    std::istringstream iss(fen);
    std::string board_str, side_str, castle_str, ep_str;
    if (!(iss >> board_str >> side_str)) return false;
    iss >> castle_str >> ep_str >> halfmove_ >> fullmove_;

    int r = 7, f = 0;
    for (char ch : board_str) {
        if (ch == '/') {
            --r;
            f = 0;
        } else if (std::isdigit(static_cast<unsigned char>(ch))) {
            f += ch - '0';
        } else {
            Color c = std::isupper(static_cast<unsigned char>(ch)) ? WHITE : BLACK;
            char lc = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            PieceType pt = NO_PIECE_TYPE;
            switch (lc) {
                case 'p': pt = PAWN; break;
                case 'n': pt = KNIGHT; break;
                case 'b': pt = BISHOP; break;
                case 'r': pt = ROOK; break;
                case 'q': pt = QUEEN; break;
                case 'k': pt = KING; break;
                default: return false;
            }
            if (r < 0 || r > 7 || f < 0 || f > 7) return false;
            put_piece(make_piece(c, pt), make_square(f, r));
            ++f;
        }
    }

    side_ = (side_str == "b") ? BLACK : WHITE;
    castling_ = NO_CASTLING;
    for (char ch : castle_str) {
        if (ch == 'K') castling_ |= WHITE_OO;
        else if (ch == 'Q') castling_ |= WHITE_OOO;
        else if (ch == 'k') castling_ |= BLACK_OO;
        else if (ch == 'q') castling_ |= BLACK_OOO;
    }

    ep_sq_ = (ep_str.size() >= 2 && ep_str != "-") ? string_to_square(ep_str) : SQ_NONE;
    if (fullmove_ < 1) fullmove_ = 1;

    hash_ = compute_hash();
    hist_len_ = 0;
    hash_history_[hist_len_++] = hash_;
    return true;
}

std::string Position::get_fen() const {
    std::string s;
    for (int r = 7; r >= 0; --r) {
        int empty = 0;
        for (int f = 0; f < 8; ++f) {
            Piece p = board_[make_square(f, r)];
            if (p == NO_PIECE) {
                ++empty;
            } else {
                if (empty) { s += static_cast<char>('0' + empty); empty = 0; }
                static constexpr char chars[] = " PNBRQK  pnbrqk ";
                s += chars[p];
            }
        }
        if (empty) s += static_cast<char>('0' + empty);
        if (r > 0) s += '/';
    }
    s += (side_ == WHITE) ? " w " : " b ";
    if (castling_ == NO_CASTLING) s += '-';
    else {
        if (castling_ & WHITE_OO)  s += 'K';
        if (castling_ & WHITE_OOO) s += 'Q';
        if (castling_ & BLACK_OO)  s += 'k';
        if (castling_ & BLACK_OOO) s += 'q';
    }
    s += ' ';
    s += (ep_sq_ == SQ_NONE) ? "-" : square_to_string(ep_sq_);
    s += ' ' + std::to_string(halfmove_) + ' ' + std::to_string(fullmove_);
    return s;
}

void Position::print() const {
    static constexpr char chars[] = ".PNBRQK..pnbrqk.";
    for (int r = 7; r >= 0; --r) {
        std::cout << (r + 1) << " ";
        for (int f = 0; f < 8; ++f) {
            std::cout << chars[board_[make_square(f, r)]] << " ";
        }
        std::cout << "\n";
    }
    std::cout << "  a b c d e f g h\n";
    std::cout << "FEN: " << get_fen() << "\n";
}

bool Position::is_attacked(Square s, Color by) const {
    if (bb::pawn_attacks[~by][s] & pieces(by, PAWN)) return true;
    if (bb::knight_attacks[s] & pieces(by, KNIGHT)) return true;
    if (bb::king_attacks[s] & pieces(by, KING)) return true;

    Bitboard occ = occupied();
    Bitboard diag = pieces(by, BISHOP) | pieces(by, QUEEN);
    if (diag && (bb::bishop_attacks(s, occ) & diag)) return true;
    Bitboard orth = pieces(by, ROOK) | pieces(by, QUEEN);
    if (orth && (bb::rook_attacks(s, occ) & orth)) return true;
    return false;
}

Bitboard Position::attackers_to(Square s, Bitboard occ) const {
    return (bb::pawn_attacks[BLACK][s] & pieces(WHITE, PAWN))
         | (bb::pawn_attacks[WHITE][s] & pieces(BLACK, PAWN))
         | (bb::knight_attacks[s] & type_bb_[KNIGHT])
         | (bb::king_attacks[s] & type_bb_[KING])
         | (bb::bishop_attacks(s, occ) & (type_bb_[BISHOP] | type_bb_[QUEEN]))
         | (bb::rook_attacks(s, occ) & (type_bb_[ROOK] | type_bb_[QUEEN]));
}

bool Position::see_ge(Move m, int threshold) const {
    static constexpr int SEE_VAL[PIECE_TYPE_NB] = { 0, 100, 325, 345, 500, 975, 20000 };
    if (move_is_castle(m)) return threshold <= 0;

    Square from = move_from(m);
    Square to = move_to(m);
    PieceType promo = move_promo(m);
    PieceType victim = move_is_ep(m) ? PAWN : piece_type(board_[to]);
    PieceType attacker = piece_type(board_[from]);

    int swap = SEE_VAL[victim] - threshold;
    if (promo != NO_PIECE_TYPE) swap += SEE_VAL[promo] - SEE_VAL[PAWN];
    if (swap < 0) return false;

    swap = (promo != NO_PIECE_TYPE ? SEE_VAL[promo] : SEE_VAL[attacker]) - swap;
    if (swap <= 0) return true;

    Bitboard occ = occupied() ^ sq_bb(from) ^ sq_bb(to);
    if (move_is_ep(m)) {
        Square cap_sq = (side_ == WHITE) ? (to - 8) : (to + 8);
        occ ^= sq_bb(cap_sq);
    }

    Bitboard attackers = attackers_to(to, occ);
    Bitboard bishops = type_bb_[BISHOP] | type_bb_[QUEEN];
    Bitboard rooks = type_bb_[ROOK] | type_bb_[QUEEN];
    Color stm = ~side_;
    int res = 1;

    while (true) {
        attackers &= occ;
        Bitboard stm_att = attackers & color_bb_[stm];
        if (!stm_att) break;

        res ^= 1;
        Bitboard subset;
        PieceType pt = NO_PIECE_TYPE;
        if ((subset = stm_att & type_bb_[PAWN])) pt = PAWN;
        else if ((subset = stm_att & type_bb_[KNIGHT])) pt = KNIGHT;
        else if ((subset = stm_att & type_bb_[BISHOP])) pt = BISHOP;
        else if ((subset = stm_att & type_bb_[ROOK])) pt = ROOK;
        else if ((subset = stm_att & type_bb_[QUEEN])) pt = QUEEN;
        else if ((subset = stm_att & type_bb_[KING])) {
            if (attackers & color_bb_[~stm]) break;
            return res != 0;
        }

        if ((swap = SEE_VAL[pt] - swap) < res) {
            if (pt == KING) return (attackers & color_bb_[~stm]) ? (res ^ 1) != 0 : res != 0;
            break;
        }

        Square lva_sq = lsb(subset);
        occ ^= sq_bb(lva_sq);
        if (pt == PAWN || pt == BISHOP || pt == QUEEN)
            attackers |= bb::bishop_attacks(to, occ) & bishops;
        if (pt == ROOK || pt == QUEEN)
            attackers |= bb::rook_attacks(to, occ) & rooks;

        stm = ~stm;
    }

    return res != 0;
}

bool Position::make_move(Move m, UndoInfo& undo) {
    undo.captured = NO_PIECE;
    undo.castling = castling_;
    undo.ep_sq = ep_sq_;
    undo.halfmove = halfmove_;
    undo.hash = hash_;

    Square from = move_from(m);
    Square to = move_to(m);
    Piece moving = board_[from];
    PieceType pt = piece_type(moving);
    Color us = side_;
    Color them = ~us;

    hash_ ^= zobrist::castling_keys[castling_];
    hash_ ^= zobrist::ep_keys[ep_sq_ == SQ_NONE ? 8 : file_of(ep_sq_)];

    ep_sq_ = SQ_NONE;
    ++halfmove_;

    if (move_is_ep(m)) {
        Square cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        undo.captured = board_[cap_sq];
        remove_piece(cap_sq);
        halfmove_ = 0;
    } else if (board_[to] != NO_PIECE) {
        undo.captured = board_[to];
        remove_piece(to);
        halfmove_ = 0;
    }

    if (pt == PAWN) halfmove_ = 0;

    move_piece(from, to);

    if (move_is_double_push(m)) {
        ep_sq_ = (us == WHITE) ? (from + 8) : (from - 8);
    } else if (move_is_castle(m)) {
        if (to == SQ_G1) move_piece(SQ_H1, SQ_F1);
        else if (to == SQ_C1) move_piece(SQ_A1, SQ_D1);
        else if (to == SQ_G8) move_piece(SQ_H8, SQ_F8);
        else if (to == SQ_C8) move_piece(SQ_A8, SQ_D8);
    }

    PieceType promo = move_promo(m);
    if (promo != NO_PIECE_TYPE) {
        remove_piece(to);
        put_piece(make_piece(us, promo), to);
    }

    castling_ &= castling_mask[from] & castling_mask[to];
    hash_ ^= zobrist::castling_keys[castling_];
    hash_ ^= zobrist::ep_keys[ep_sq_ == SQ_NONE ? 8 : file_of(ep_sq_)];

    side_ = them;
    hash_ ^= zobrist::side_key;
    if (us == BLACK) ++fullmove_;

    if (hist_len_ < 1024) hash_history_[hist_len_++] = hash_;

    if (in_check(us)) {
        unmake_move(m, undo);
        return false;
    }
    return true;
}

void Position::unmake_move(Move m, const UndoInfo& undo) {
    --hist_len_;
    side_ = ~side_;
    Color us = side_;
    if (us == BLACK) --fullmove_;

    Square from = move_from(m);
    Square to = move_to(m);
    PieceType promo = move_promo(m);

    if (promo != NO_PIECE_TYPE) {
        remove_piece(to);
        put_piece(make_piece(us, PAWN), from);
    } else {
        move_piece(to, from);
    }

    if (move_is_castle(m)) {
        if (to == SQ_G1) move_piece(SQ_F1, SQ_H1);
        else if (to == SQ_C1) move_piece(SQ_D1, SQ_A1);
        else if (to == SQ_G8) move_piece(SQ_F8, SQ_H8);
        else if (to == SQ_C8) move_piece(SQ_D8, SQ_A8);
    }

    if (move_is_ep(m)) {
        Square cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        put_piece(undo.captured, cap_sq);
    } else if (undo.captured != NO_PIECE) {
        put_piece(undo.captured, to);
    }

    castling_ = undo.castling;
    ep_sq_ = undo.ep_sq;
    halfmove_ = undo.halfmove;
    hash_ = undo.hash;
}

void Position::make_null_move(UndoInfo& undo) {
    undo.captured = NO_PIECE;
    undo.castling = castling_;
    undo.ep_sq = ep_sq_;
    undo.halfmove = halfmove_;
    undo.hash = hash_;

    hash_ ^= zobrist::ep_keys[ep_sq_ == SQ_NONE ? 8 : file_of(ep_sq_)];
    ep_sq_ = SQ_NONE;
    hash_ ^= zobrist::ep_keys[8];
    side_ = ~side_;
    hash_ ^= zobrist::side_key;
    ++halfmove_;

    if (hist_len_ < 1024) hash_history_[hist_len_++] = hash_;
}

void Position::unmake_null_move(const UndoInfo& undo) {
    --hist_len_;
    side_ = ~side_;
    ep_sq_ = undo.ep_sq;
    halfmove_ = undo.halfmove;
    hash_ = undo.hash;
}

bool Position::is_repetition() const {
    int start = std::max(0, hist_len_ - 1 - halfmove_);
    for (int i = hist_len_ - 3; i >= start; i -= 2) {
        if (hash_history_[i] == hash_) return true;
    }
    return false;
}

bool Position::is_draw() const {
    if (halfmove_ >= 100) return true;
    if (is_repetition()) return true;
    // Insufficient material
    if ((type_bb_[PAWN] | type_bb_[ROOK] | type_bb_[QUEEN]) == 0) {
        int minors = popcount(type_bb_[KNIGHT] | type_bb_[BISHOP]);
        if (minors <= 1) return true;
    }
    return false;
}

} // namespace well
