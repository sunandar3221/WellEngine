#pragma once

#include "position.h"
#include "tt.h"
#include "nnue.h"
#include <atomic>
#include <chrono>
#include <string>
#include <vector>

namespace well {

struct SearchLimits {
    int depth = 64;
    uint64_t nodes = 0;
    int64_t movetime_ms = 0;
    int64_t time_ms[COLOR_NB] = {0, 0};
    int64_t inc_ms[COLOR_NB] = {0, 0};
    int movestogo = 0;
    bool infinite = false;
};

struct SearchResult {
    Move best_move = MOVE_NONE;
    Score score = 0;
    int depth = 0;
    uint64_t nodes = 0;
};

class Searcher;

struct SearchWorker {
    Searcher* owner = nullptr;
    int thread_id = 0;
    Move killers[MAX_PLY][2];
    Move countermoves[COLOR_NB][SQ_NB][SQ_NB];
    Move move_stack[MAX_PLY + 2];
    Piece piece_stack[MAX_PLY + 2];
    Score eval_stack[MAX_PLY + 2];
    int history[COLOR_NB][SQ_NB][SQ_NB];
    int16_t conthist[PIECE_NB][SQ_NB][PIECE_NB][SQ_NB];
    int16_t caphist[PIECE_NB][SQ_NB][PIECE_TYPE_NB];
    nnue::Accumulator acc_stack[MAX_PLY + 2];
    Move root_best_move = MOVE_NONE;
    uint64_t nodes = 0;

    void clear_heuristics();
    Score eval_pos(const Position& pos, int ply) const;
    void apply_acc_move(const Position& pos, Move m, Piece moving, Piece captured, int ply);
    void score_moves(const Position& pos, const MoveList& list, Move tt_move, Move prev_move, Piece prev_piece, int ply, int* scores) const;
    int quiet_hist(Color us, Move m, Piece moving, Piece prev_piece, Move prev_move) const;
    void update_history(Color us, Move best, Piece best_piece, Piece prev_piece, Move prev_move,
                        const Move* quiets_tried, const Piece* quiet_pieces, int num_quiets, int depth);
    void update_caphist(Piece moving, Square to, PieceType victim, int bonus);
    Score qsearch(Position& pos, Score alpha, Score beta, int ply);
    Score alpha_beta(Position& pos, int depth, Score alpha, Score beta, int ply, bool allow_null, Move excluded = MOVE_NONE);
    void run_helper(Position pos, int max_depth);
};

class Searcher {
public:
    explicit Searcher(size_t tt_mb = 128);

    void set_tt_size(size_t mb) { tt_.resize(mb); }
    void clear_tt() { tt_.clear(); main_worker_.clear_heuristics(); }
    void set_threads(int t) { threads_ = std::max(1, std::min(16, t)); }
    int threads() const { return threads_; }
    void set_contempt(int c) { contempt_ = c; }
    void set_nnue_weight(int w) { nnue_weight_ = std::max(0, std::min(100, w)); }
    int nnue_weight() const { return nnue_weight_; }
    void stop() { stopped_.store(true, std::memory_order_relaxed); }

    SearchResult search(Position& pos, const SearchLimits& limits, bool print_uci = true);

    bool check_time(uint64_t worker_nodes);
    void add_nodes(uint64_t n) { total_nodes_.fetch_add(n, std::memory_order_relaxed); }
    bool is_stopped() const { return stopped_.load(std::memory_order_relaxed); }
    TranspositionTable& tt() { return tt_; }
    int contempt() const { return contempt_; }
    int lmr_value(int d, int m) const { return lmr_table_[d][m]; }

private:
    void init_lmr();
    void extract_pv(Position& pos, Move* pv, int& pv_len, int max_len);

    TranspositionTable tt_;
    SearchWorker main_worker_;
    std::vector<std::unique_ptr<SearchWorker>> helpers_;
    int lmr_table_[64][64];

    int threads_ = 1;
    int nnue_weight_ = 85;
    int contempt_ = 20;

    std::atomic<uint64_t> total_nodes_{0};
    uint64_t max_nodes_ = 0;
    std::atomic<bool> stopped_{false};
    std::chrono::steady_clock::time_point start_time_;
    int64_t soft_limit_ms_ = 0;
    int64_t hard_limit_ms_ = 0;
    bool use_time_ = false;
};

} // namespace well
