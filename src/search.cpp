#include "search.h"
#include "movegen.h"
#include "eval.h"
#include <cstring>
#include <iostream>
#include <algorithm>
#include <cmath>
#include <thread>

namespace well {

static inline Move pick_move(MoveList& list, int* scores, int idx) {
    int best = idx;
    for (int i = idx + 1; i < list.count; ++i) {
        if (scores[i] > scores[best]) best = i;
    }
    if (best != idx) {
        std::swap(list.moves[idx], list.moves[best]);
        std::swap(scores[idx], scores[best]);
    }
    return list.moves[idx];
}

void SearchWorker::clear_heuristics() {
    std::memset(killers, 0, sizeof(killers));
    std::memset(countermoves, 0, sizeof(countermoves));
    std::memset(move_stack, 0, sizeof(move_stack));
    std::memset(piece_stack, 0, sizeof(piece_stack));
    std::memset(eval_stack, 0, sizeof(eval_stack));
    std::memset(history, 0, sizeof(history));
    std::memset(conthist, 0, sizeof(conthist));
    std::memset(caphist, 0, sizeof(caphist));
    nodes = 0;
}

Score SearchWorker::eval_pos(const Position& pos, int ply) const {
    if (nnue::enabled && nnue::loaded) {
        Score ns = nnue::evaluate(acc_stack[ply], pos.side_to_move()) + eval::tal_overlay(pos);
        int w = owner->nnue_weight();
        if (w >= 100) return ns;
        Score hs = eval::evaluate(pos);
        return static_cast<Score>((ns * w + hs * (100 - w)) / 100);
    }
    return eval::evaluate(pos);
}

void SearchWorker::apply_acc_move(const Position& pos, Move m, Piece moving, Piece captured, int ply) {
    if (!(nnue::enabled && nnue::loaded)) return;

    acc_stack[ply + 1] = acc_stack[ply];
    nnue::Accumulator& acc = acc_stack[ply + 1];

    Square from = move_from(m);
    Square to = move_to(m);
    Color us = piece_color(moving);
    PieceType pt = piece_type(moving);
    PieceType promo = move_promo(m);

    nnue::update_feature_sub(acc, us, pt, from);

    if (captured != NO_PIECE) {
        Square cap_sq = move_is_ep(m) ? ((us == WHITE) ? (to - 8) : (to + 8)) : to;
        nnue::update_feature_sub(acc, piece_color(captured), piece_type(captured), cap_sq);
    }

    if (promo != NO_PIECE_TYPE) nnue::update_feature_add(acc, us, promo, to);
    else nnue::update_feature_add(acc, us, pt, to);

    if (move_is_castle(m)) {
        if (to == SQ_G1) {
            nnue::update_feature_sub(acc, WHITE, ROOK, SQ_H1);
            nnue::update_feature_add(acc, WHITE, ROOK, SQ_F1);
        } else if (to == SQ_C1) {
            nnue::update_feature_sub(acc, WHITE, ROOK, SQ_A1);
            nnue::update_feature_add(acc, WHITE, ROOK, SQ_D1);
        } else if (to == SQ_G8) {
            nnue::update_feature_sub(acc, BLACK, ROOK, SQ_H8);
            nnue::update_feature_add(acc, BLACK, ROOK, SQ_F8);
        } else if (to == SQ_C8) {
            nnue::update_feature_sub(acc, BLACK, ROOK, SQ_A8);
            nnue::update_feature_add(acc, BLACK, ROOK, SQ_D8);
        }
    }
}

int SearchWorker::quiet_hist(Color us, Move m, Piece moving, Piece prev_piece, Move prev_move) const {
    int h = history[us][move_from(m)][move_to(m)];
    if (prev_move != MOVE_NONE && prev_piece != NO_PIECE) {
        h += conthist[prev_piece][move_to(prev_move)][moving][move_to(m)];
    }
    return h;
}

void SearchWorker::score_moves(const Position& pos, const MoveList& list, Move tt_move, Move prev_move, Piece prev_piece, int ply, int* scores) const {
    Color us = pos.side_to_move();
    Move cm = (prev_move != MOVE_NONE) ? countermoves[~us][move_from(prev_move)][move_to(prev_move)] : MOVE_NONE;

    for (int i = 0; i < list.count; ++i) {
        Move m = list.moves[i];
        if (m == tt_move) {
            scores[i] = 10000000;
            continue;
        }
        Piece moving = pos.piece_on(move_from(m));
        PieceType promo = move_promo(m);
        if (move_is_capture(m)) {
            PieceType victim = move_is_ep(m) ? PAWN : piece_type(pos.piece_on(move_to(m)));
            PieceType attacker = piece_type(moving);
            int mvv_lva = eval::piece_value(victim) * 16 - eval::piece_value(attacker);
            if (promo != NO_PIECE_TYPE) mvv_lva += eval::piece_value(promo) * 16;
            int ch = caphist[moving][move_to(m)][victim];
            if (pos.see_ge(m, 0)) {
                scores[i] = 1000000 + mvv_lva + ch;
            } else {
                scores[i] = -1000000 + mvv_lva + ch;
            }
        } else if (promo != NO_PIECE_TYPE) {
            scores[i] = 900000 + eval::piece_value(promo) * 16;
        } else if (ply < MAX_PLY && m == killers[ply][0]) {
            scores[i] = 800000;
        } else if (ply < MAX_PLY && m == killers[ply][1]) {
            scores[i] = 750000;
        } else if (m == cm) {
            scores[i] = 700000;
        } else if (move_is_castle(m)) {
            scores[i] = 500000;
        } else {
            scores[i] = quiet_hist(us, m, moving, prev_piece, prev_move);
        }
    }
}

void SearchWorker::update_history(Color us, Move best, Piece best_piece, Piece prev_piece, Move prev_move,
                                  const Move* quiets_tried, const Piece* quiet_pieces, int num_quiets, int depth) {
    int bonus = std::min(2000, depth * depth * 16 + depth * 10);
    auto apply_main = [&](Move m, int delta) {
        int& h = history[us][move_from(m)][move_to(m)];
        h += delta - h * std::abs(delta) / 16384;
    };
    auto apply_cont = [&](Move m, Piece p, int delta) {
        if (prev_move != MOVE_NONE && prev_piece != NO_PIECE && p != NO_PIECE) {
            int16_t& ch = conthist[prev_piece][move_to(prev_move)][p][move_to(m)];
            int v = ch + delta - (ch * std::abs(delta)) / 16384;
            ch = static_cast<int16_t>(std::clamp(v, -16000, 16000));
        }
    };

    apply_main(best, bonus);
    apply_cont(best, best_piece, bonus);

    for (int i = 0; i < num_quiets; ++i) {
        if (quiets_tried[i] != best) {
            apply_main(quiets_tried[i], -bonus / 2);
            apply_cont(quiets_tried[i], quiet_pieces[i], -bonus / 2);
        }
    }
}

void SearchWorker::update_caphist(Piece moving, Square to, PieceType victim, int bonus) {
    int16_t& ch = caphist[moving][to][victim];
    int v = ch + bonus - (ch * std::abs(bonus)) / 16384;
    ch = static_cast<int16_t>(std::clamp(v, -16000, 16000));
}

Score SearchWorker::qsearch(Position& pos, Score alpha, Score beta, int ply) {
    if ((nodes & 2047) == 0 && owner->check_time(nodes)) return 0;
    ++nodes;

    if (ply >= MAX_PLY - 1) return eval_pos(pos, ply);
    if (pos.is_draw()) return SCORE_DRAW;

    bool in_chk = pos.in_check();
    bool is_pv = (beta - alpha > 1);
    Score orig_alpha = alpha;

    TTEntry tte;
    Move tt_move = MOVE_NONE;
    if (owner->tt().probe(pos.hash(), tte)) {
        tt_move = tte.best_move;
        if (!is_pv) {
            Score tt_score = TranspositionTable::score_from_tt(tte.score, ply);
            if (tte.flag == TT_EXACT) return tt_score;
            if (tte.flag == TT_LOWER && tt_score >= beta) return tt_score;
            if (tte.flag == TT_UPPER && tt_score <= alpha) return tt_score;
        }
    }

    Score stand_pat = -SCORE_INF;
    if (!in_chk) {
        stand_pat = eval_pos(pos, ply);
        if (stand_pat >= beta) return stand_pat;
        if (stand_pat > alpha) alpha = stand_pat;
    }

    MoveList list;
    if (in_chk) movegen::generate_all(pos, list);
    else movegen::generate_captures(pos, list);

    int scores[MAX_MOVES];
    score_moves(pos, list, tt_move, MOVE_NONE, NO_PIECE, ply, scores);

    int legal_moves = 0;
    Move best_move = MOVE_NONE;
    Score best_score = in_chk ? -SCORE_INF : stand_pat;
    UndoInfo u;

    for (int i = 0; i < list.count; ++i) {
        Move m = pick_move(list, scores, i);

        if (!in_chk && move_promo(m) == NO_PIECE_TYPE) {
            PieceType victim = move_is_ep(m) ? PAWN : piece_type(pos.piece_on(move_to(m)));
            if (stand_pat + eval::piece_value(victim) + 200 < alpha) continue;
            if (!pos.see_ge(m, 0)) continue;
        }

        Piece moving = pos.piece_on(move_from(m));
        if (!pos.make_move(m, u)) continue;
        apply_acc_move(pos, m, moving, u.captured, ply);
        ++legal_moves;
        Score score = -qsearch(pos, -beta, -alpha, ply + 1);
        pos.unmake_move(m, u);

        if (owner->is_stopped()) return 0;

        if (score > best_score) {
            best_score = score;
            best_move = m;
            if (score >= beta) {
                owner->tt().store(pos.hash(), m, TranspositionTable::score_to_tt(score, ply), 0, TT_LOWER);
                return score;
            }
            if (score > alpha) alpha = score;
        }
    }

    if (in_chk && legal_moves == 0) {
        return -SCORE_MATE + ply;
    }

    TTFlag flag = (best_score > orig_alpha) ? TT_EXACT : TT_UPPER;
    owner->tt().store(pos.hash(), best_move, TranspositionTable::score_to_tt(best_score, ply), 0, flag);
    return best_score;
}

Score SearchWorker::alpha_beta(Position& pos, int depth, Score alpha, Score beta, int ply, bool allow_null, Move excluded) {
    if ((nodes & 2047) == 0 && owner->check_time(nodes)) return 0;

    bool is_root = (ply == 0);
    bool is_pv = (beta - alpha > 1);

    if (!is_root) {
        if (pos.is_draw()) {
            int c = owner->contempt();
            return (ply & 1) ? c : -c;
        }
        if (ply >= MAX_PLY - 1) return eval_pos(pos, ply);

        alpha = std::max(alpha, -SCORE_MATE + ply);
        beta = std::min(beta, SCORE_MATE - ply - 1);
        if (alpha >= beta) return alpha;
    }

    bool in_chk = pos.in_check();
    if (in_chk) ++depth;

    if (depth <= 0) {
        return qsearch(pos, alpha, beta, ply);
    }

    ++nodes;

    TTEntry tte;
    Move tt_move = MOVE_NONE;
    bool tt_hit = false;
    Score tt_score = -SCORE_INF;
    if (excluded == MOVE_NONE) {
        tt_hit = owner->tt().probe(pos.hash(), tte);
        if (tt_hit) {
            tt_move = tte.best_move;
            tt_score = TranspositionTable::score_from_tt(tte.score, ply);
            if (!is_pv && !is_root && tte.depth >= depth) {
                if (tte.flag == TT_EXACT) return tt_score;
                if (tte.flag == TT_LOWER && tt_score >= beta) return tt_score;
                if (tte.flag == TT_UPPER && tt_score <= alpha) return tt_score;
            }
        }
    }

    // Internal Iterative Reduction (IIR)
    if (depth >= 4 && tt_move == MOVE_NONE && !in_chk && excluded == MOVE_NONE) {
        --depth;
    }

    Score static_eval = in_chk ? -SCORE_INF : eval_pos(pos, ply);
    if (!in_chk && tt_hit && std::abs(tt_score) < SCORE_MATE_IN_MAX) {
        if (tte.flag == TT_EXACT ||
            (tte.flag == TT_LOWER && tt_score > static_eval) ||
            (tte.flag == TT_UPPER && tt_score < static_eval)) {
            static_eval = tt_score;
        }
    }
    eval_stack[ply] = static_eval;
    bool improving = !in_chk && ply >= 2 && eval_stack[ply - 2] != -SCORE_INF && static_eval > eval_stack[ply - 2];
    bool tt_capture = (tt_move != MOVE_NONE && move_is_capture(tt_move));

    if (excluded == MOVE_NONE) {
        // Razoring
        if (!is_pv && !in_chk && depth <= 2 && std::abs(alpha) < SCORE_MATE_IN_MAX) {
            int razor_margin = 230 * depth + 120;
            if (static_eval + razor_margin <= alpha) {
                Score q = qsearch(pos, alpha, beta, ply);
                if (q <= alpha) return q;
            }
        }

        // Reverse futility pruning
        if (!is_pv && !in_chk && depth <= 6 && std::abs(beta) < SCORE_MATE_IN_MAX) {
            int margin = (improving ? 62 : 85) * depth;
            if (static_eval - margin >= beta) return static_eval;
        }

        // Null-move pruning (dynamic R + verification at high depth)
        if (allow_null && !is_pv && !in_chk && depth >= 3 && pos.has_non_pawn_material(pos.side_to_move())) {
            if (static_eval >= beta) {
                int R = 3 + depth / 6 + std::min(3, (static_eval - beta) / 200);
                UndoInfo nu;
                pos.make_null_move(nu);
                move_stack[ply] = MOVE_NONE;
                piece_stack[ply] = NO_PIECE;
                if (nnue::enabled && nnue::loaded) acc_stack[ply + 1] = acc_stack[ply];
                Score nscore = -alpha_beta(pos, depth - 1 - R, -beta, -beta + 1, ply + 1, false);
                pos.unmake_null_move(nu);
                if (owner->is_stopped()) return 0;
                if (nscore >= beta && nscore < SCORE_MATE_IN_MAX) {
                    if (depth >= 12) {
                        // Verification search to guard against zugzwang in deep endgames
                        Score vscore = alpha_beta(pos, depth - R, beta - 1, beta, ply, false);
                        if (owner->is_stopped()) return 0;
                        if (vscore >= beta) return vscore;
                    } else {
                        return nscore;
                    }
                }
            }
        }

        // ProbCut lite
        if (!is_pv && !in_chk && depth >= 5 && std::abs(beta) < SCORE_MATE_IN_MAX) {
            Score pc_beta = beta + 200;
            MoveList caps;
            movegen::generate_captures(pos, caps);
            int cscores[MAX_MOVES];
            score_moves(pos, caps, MOVE_NONE, MOVE_NONE, NO_PIECE, ply, cscores);
            UndoInfo cu;
            for (int i = 0; i < caps.count; ++i) {
                Move cm = pick_move(caps, cscores, i);
                if (!pos.see_ge(cm, pc_beta - static_eval)) continue;
                Piece mv = pos.piece_on(move_from(cm));
                if (!pos.make_move(cm, cu)) continue;
                apply_acc_move(pos, cm, mv, cu.captured, ply);
                move_stack[ply] = cm;
                piece_stack[ply] = mv;
                Score qsc = -qsearch(pos, -pc_beta, -pc_beta + 1, ply + 1);
                if (qsc >= pc_beta) {
                    qsc = -alpha_beta(pos, depth - 4, -pc_beta, -pc_beta + 1, ply + 1, true);
                }
                pos.unmake_move(cm, cu);
                if (owner->is_stopped()) return 0;
                if (qsc >= pc_beta) {
                    owner->tt().store(pos.hash(), cm, TranspositionTable::score_to_tt(qsc, ply), depth - 3, TT_LOWER);
                    return qsc;
                }
            }
        }
    }

    MoveList list;
    movegen::generate_all(pos, list);
    Move prev_move = (ply > 0) ? move_stack[ply - 1] : MOVE_NONE;
    Piece prev_piece = (ply > 0) ? piece_stack[ply - 1] : NO_PIECE;
    int scores[MAX_MOVES];
    score_moves(pos, list, tt_move, prev_move, prev_piece, ply, scores);

    Score orig_alpha = alpha;
    Move best_move = MOVE_NONE;
    Score best_score = -SCORE_INF;
    int legal_moves = 0;
    Move quiets_tried[MAX_MOVES];
    Piece quiet_pieces[MAX_MOVES];
    int num_quiets = 0;

    UndoInfo u;
    Color us = pos.side_to_move();

    for (int i = 0; i < list.count; ++i) {
        Move m = pick_move(list, scores, i);
        if (m == excluded) continue;

        bool is_capture = move_is_capture(m);
        bool is_promo = (move_promo(m) != NO_PIECE_TYPE);
        bool is_quiet = !is_capture && !is_promo;
        Piece moving = pos.piece_on(move_from(m));

        // Pruning at non-root non-PV nodes
        if (!is_root && !is_pv && !in_chk && best_score > -SCORE_MATE_IN_MAX) {
            if (is_quiet) {
                // Late Move Pruning (LMP)
                if (depth <= 4) {
                    int lmp_threshold = (improving ? 6 : 3) + depth * depth;
                    if (legal_moves >= lmp_threshold) continue;
                }
                // Futility pruning
                if (depth <= 3 && legal_moves > 0) {
                    int fmargin = 115 * depth + (improving ? 45 : 0);
                    if (static_eval + fmargin <= alpha) continue;
                }
                // Conservative history leaf pruning
                if (depth <= 2 && legal_moves >= 4) {
                    int h = quiet_hist(us, m, moving, prev_piece, prev_move);
                    if (h < -3500 * depth) continue;
                }
                // Conservative SEE pruning for quiet moves
                if (depth <= 3 && legal_moves >= 2 && !pos.see_ge(m, -45 * depth * depth)) {
                    continue;
                }
            }
        }

        // Singular Extensions for TT move (single extension only, safe threshold)
        int ext = 0;
        if (!is_root && m == tt_move && excluded == MOVE_NONE && depth >= 8 && tt_hit &&
            tte.depth >= depth - 3 && tte.flag != TT_UPPER && std::abs(tt_score) < SCORE_MATE_IN_MAX) {
            Score s_beta = tt_score - depth * 2;
            int s_depth = (depth - 1) / 2;
            Score s_score = alpha_beta(pos, s_depth, s_beta - 1, s_beta, ply, false, m);
            if (owner->is_stopped()) return 0;
            if (s_score < s_beta) {
                ext = 1;
            }
        }

        if (!pos.make_move(m, u)) continue;
        apply_acc_move(pos, m, moving, u.captured, ply);
        move_stack[ply] = m;
        piece_stack[ply] = moving;
        ++legal_moves;
        bool gives_check = pos.in_check();

        if (is_quiet && num_quiets < MAX_MOVES) {
            quiets_tried[num_quiets] = m;
            quiet_pieces[num_quiets] = moving;
            ++num_quiets;
        }

        int new_depth = depth - 1 + ext;
        Score score;
        if (legal_moves == 1) {
            score = -alpha_beta(pos, new_depth, -beta, -alpha, ply + 1, true);
        } else {
            int reduction = 0;
            if (depth >= 3 && legal_moves >= 4 && !in_chk && !gives_check) {
                if (is_quiet) {
                    reduction = owner->lmr_value(std::min(depth, 63), std::min(legal_moves, 63));
                    if (is_pv) --reduction;
                    if (!improving) ++reduction;
                    if (tt_capture) ++reduction;
                    if (ply < MAX_PLY && (m == killers[ply][0] || m == killers[ply][1])) --reduction;
                    // Mikhail Tal tactical sharpness (only when TalOverlay is explicitly enabled)
                    if (eval::tal_overlay_enabled && (bb::king_zone[~us][pos.king_sq(~us)] & sq_bb(move_to(m)))) {
                        --reduction;
                    }
                    int hist = quiet_hist(us, m, moving, prev_piece, prev_move);
                    reduction -= std::clamp(hist / 6000, -1, 2);
                    reduction = std::clamp(reduction, 0, std::max(0, new_depth - 1));
                } else if (depth >= 4 && is_capture && !is_promo && scores[i] < 0) {
                    // Modest LMR for losing captures (SEE < 0)
                    reduction = std::min(1, std::max(0, new_depth - 1));
                }
            }

            score = -alpha_beta(pos, new_depth - reduction, -alpha - 1, -alpha, ply + 1, true);
            if (score > alpha && reduction > 0) {
                score = -alpha_beta(pos, new_depth, -alpha - 1, -alpha, ply + 1, true);
            }
            if (score > alpha && score < beta) {
                score = -alpha_beta(pos, new_depth, -beta, -alpha, ply + 1, true);
            }
        }

        pos.unmake_move(m, u);

        if (owner->is_stopped()) return 0;

        if (score > best_score) {
            best_score = score;
            best_move = m;
            if (is_root && thread_id == 0) {
                root_best_move = m;
            }
            if (score > alpha) {
                alpha = score;
                if (alpha >= beta) {
                    if (is_quiet && ply < MAX_PLY) {
                        if (killers[ply][0] != m) {
                            killers[ply][1] = killers[ply][0];
                            killers[ply][0] = m;
                        }
                        if (prev_move != MOVE_NONE) {
                            countermoves[~us][move_from(prev_move)][move_to(prev_move)] = m;
                        }
                        update_history(us, m, moving, prev_piece, prev_move, quiets_tried, quiet_pieces, num_quiets, depth);
                    } else if (is_capture) {
                        PieceType victim = move_is_ep(m) ? PAWN : piece_type(u.captured);
                        update_caphist(moving, move_to(m), victim, std::min(1500, depth * depth * 12));
                    }
                    break;
                }
            }
        }
    }

    if (legal_moves == 0) {
        if (in_chk) return -SCORE_MATE + ply;
        return SCORE_DRAW;
    }

    if (excluded == MOVE_NONE) {
        TTFlag flag = TT_EXACT;
        if (best_score <= orig_alpha) flag = TT_UPPER;
        else if (best_score >= beta) flag = TT_LOWER;
        owner->tt().store(pos.hash(), best_move, TranspositionTable::score_to_tt(best_score, ply), depth, flag);
    }
    return best_score;
}

void SearchWorker::run_helper(Position pos, int max_depth) {
    nodes = 0;
    std::memset(killers, 0, sizeof(killers));
    std::memset(move_stack, 0, sizeof(move_stack));
    std::memset(piece_stack, 0, sizeof(piece_stack));
    std::memset(eval_stack, 0, sizeof(eval_stack));
    if (nnue::enabled && nnue::loaded) {
        nnue::refresh(pos, acc_stack[0]);
    }
    int start_d = 1 + (thread_id & 1);
    for (int d = start_d; d <= max_depth && !owner->is_stopped(); ++d) {
        if (thread_id >= 2 && (d % 2 == (thread_id % 2))) {
            alpha_beta(pos, std::min(d + 1, max_depth), -SCORE_INF, SCORE_INF, 0, true);
        } else {
            alpha_beta(pos, d, -SCORE_INF, SCORE_INF, 0, true);
        }
    }
    owner->add_nodes(nodes);
}

Searcher::Searcher(size_t tt_mb) : tt_(tt_mb) {
    main_worker_.owner = this;
    main_worker_.thread_id = 0;
    init_lmr();
    main_worker_.clear_heuristics();
}

void Searcher::init_lmr() {
    for (int d = 0; d < 64; ++d) {
        for (int m = 0; m < 64; ++m) {
            if (d == 0 || m == 0) lmr_table_[d][m] = 0;
            else lmr_table_[d][m] = static_cast<int>(0.75 + std::log(d) * std::log(m) / 2.00);
        }
    }
}

bool Searcher::check_time(uint64_t worker_nodes) {
    if (stopped_.load(std::memory_order_relaxed)) return true;
    if (max_nodes_ > 0 && (total_nodes_.load(std::memory_order_relaxed) + worker_nodes) >= max_nodes_) {
        stopped_.store(true, std::memory_order_relaxed);
        return true;
    }
    if (!use_time_) return false;
    auto now = std::chrono::steady_clock::now();
    int64_t elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time_).count();
    if (elapsed >= hard_limit_ms_) {
        stopped_.store(true, std::memory_order_relaxed);
        return true;
    }
    return false;
}

void Searcher::extract_pv(Position& pos, Move* pv, int& pv_len, int max_len) {
    pv_len = 0;
    UndoInfo undos[64];
    Key seen[64];
    int n = 0;

    while (n < max_len && n < 64) {
        TTEntry e;
        if (!tt_.probe(pos.hash(), e) || e.best_move == MOVE_NONE) break;
        bool dup = false;
        for (int i = 0; i < n; ++i) {
            if (seen[i] == pos.hash()) { dup = true; break; }
        }
        if (dup) break;
        seen[n] = pos.hash();

        MoveList legal;
        movegen::generate_legal(pos, legal);
        bool ok = false;
        for (Move m : legal) {
            if (m == e.best_move) { ok = true; break; }
        }
        if (!ok) break;

        if (!pos.make_move(e.best_move, undos[n])) break;
        pv[n++] = e.best_move;
    }
    pv_len = n;
    for (int i = n - 1; i >= 0; --i) {
        pos.unmake_move(pv[i], undos[i]);
    }
}

SearchResult Searcher::search(Position& pos, const SearchLimits& limits, bool print_uci) {
    stopped_.store(false, std::memory_order_relaxed);
    total_nodes_.store(0, std::memory_order_relaxed);
    main_worker_.nodes = 0;
    max_nodes_ = limits.nodes;
    start_time_ = std::chrono::steady_clock::now();
    tt_.new_search();

    if (nnue::enabled && nnue::loaded) {
        nnue::refresh(pos, main_worker_.acc_stack[0]);
    }

    use_time_ = false;
    soft_limit_ms_ = 0;
    hard_limit_ms_ = 0;

    Color us = pos.side_to_move();
    if (!limits.infinite) {
        if (limits.movetime_ms > 0) {
            use_time_ = true;
            hard_limit_ms_ = std::max<int64_t>(10, limits.movetime_ms - 15);
            soft_limit_ms_ = hard_limit_ms_;
        } else if (limits.time_ms[us] > 0) {
            use_time_ = true;
            int64_t t = limits.time_ms[us];
            int64_t inc = limits.inc_ms[us];
            int mtg = limits.movestogo > 0 ? limits.movestogo : 28;
            int64_t alloc = t / mtg + (inc * 3) / 4;
            alloc = std::max<int64_t>(15, alloc - 20);
            soft_limit_ms_ = std::min(alloc, t / 3);
            hard_limit_ms_ = std::min<int64_t>(std::max<int64_t>(25, alloc * 3), t / 2);
        }
    }

    SearchResult res;
    MoveList root_legal;
    movegen::generate_legal(pos, root_legal);
    if (root_legal.count == 0) return res;
    res.best_move = root_legal.moves[0];

    int max_depth = std::min(limits.depth, MAX_PLY - 2);

    // Lazily allocate persistent helper workers (eliminates 6MB alloc+memset per move!)
    int num_helpers = threads_ - 1;
    while (static_cast<int>(helpers_.size()) < num_helpers) {
        auto w = std::make_unique<SearchWorker>();
        w->owner = this;
        w->thread_id = static_cast<int>(helpers_.size()) + 1;
        w->clear_heuristics();
        helpers_.push_back(std::move(w));
    }

    std::vector<std::thread> pool;
    if (num_helpers > 0) {
        pool.reserve(num_helpers);
        for (int i = 0; i < num_helpers; ++i) {
            Position pcopy = pos;
            SearchWorker* wptr = helpers_[i].get();
            pool.emplace_back([wptr, pcopy, max_depth]() mutable {
                wptr->run_helper(pcopy, max_depth);
            });
        }
    }

    main_worker_.root_best_move = root_legal.moves[0];
    Score prev_score = 0;
    Move prev_best = MOVE_NONE;
    int stable_iters = 0;

    for (int d = 1; d <= max_depth; ++d) {
        Score score;
        if (d >= 5) {
            Score delta = 18;
            Score alpha = prev_score - delta;
            Score beta = prev_score + delta;
            while (true) {
                score = main_worker_.alpha_beta(pos, d, alpha, beta, 0, true);
                if (stopped_.load(std::memory_order_relaxed)) break;
                if (score <= alpha) {
                    beta = (alpha + beta) / 2;
                    alpha = std::max(-SCORE_INF, score - delta);
                    delta += delta / 2 + 5;
                } else if (score >= beta) {
                    beta = std::min(SCORE_INF, score + delta);
                    delta += delta / 2 + 5;
                } else {
                    break;
                }
                if (delta > 1000) {
                    score = main_worker_.alpha_beta(pos, d, -SCORE_INF, SCORE_INF, 0, true);
                    break;
                }
            }
        } else {
            score = main_worker_.alpha_beta(pos, d, -SCORE_INF, SCORE_INF, 0, true);
        }

        if (stopped_.load(std::memory_order_relaxed)) break;

        bool score_drop = (d >= 6 && score < prev_score - 35);
        prev_score = score;
        res.score = score;
        res.depth = d;

        Move pv[64];
        int pv_len = 0;
        extract_pv(pos, pv, pv_len, 24);
        Move chosen = (main_worker_.root_best_move != MOVE_NONE) ? main_worker_.root_best_move : (pv_len > 0 ? pv[0] : MOVE_NONE);
        if (chosen != MOVE_NONE) {
            if (chosen == prev_best) ++stable_iters;
            else { stable_iters = 0; prev_best = chosen; }
            res.best_move = chosen;
            if (pv_len == 0 || pv[0] != chosen) {
                pv[0] = chosen;
                pv_len = 1;
            }
        }

        if (print_uci) {
            auto now = std::chrono::steady_clock::now();
            int64_t elapsed = std::max<int64_t>(1, std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time_).count());
            uint64_t n = main_worker_.nodes;
            for (int i = 0; i < num_helpers; ++i) n += helpers_[i]->nodes;
            uint64_t nps = (n * 1000ULL) / static_cast<uint64_t>(elapsed);

            std::cout << "info depth " << d << " score ";
            if (std::abs(score) >= SCORE_MATE_IN_MAX) {
                int mate_ply = SCORE_MATE - std::abs(score);
                int mate_moves = (mate_ply + 1) / 2;
                std::cout << "mate " << (score > 0 ? mate_moves : -mate_moves);
            } else {
                std::cout << "cp " << score;
            }
            std::cout << " nodes " << n << " nps " << nps << " time " << elapsed << " pv";
            for (int i = 0; i < pv_len; ++i) {
                std::cout << " " << move_to_uci(pv[i]);
            }
            std::cout << std::endl;
        }

        if (use_time_) {
            auto now = std::chrono::steady_clock::now();
            int64_t elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time_).count();
            int64_t adj_soft = soft_limit_ms_;
            if (score_drop) adj_soft = (soft_limit_ms_ * 13) / 10;
            else if (stable_iters >= 3) adj_soft = (soft_limit_ms_ * 4) / 5;
            if (elapsed >= adj_soft) break;
        }
    }

    stopped_.store(true, std::memory_order_relaxed);
    for (auto& th : pool) {
        if (th.joinable()) th.join();
    }

    res.nodes = total_nodes_.load(std::memory_order_relaxed) + main_worker_.nodes;
    return res;
}

} // namespace well
