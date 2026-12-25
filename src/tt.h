#pragma once

#include "types.h"
#include <memory>
#include <atomic>

namespace well {

enum TTFlag : uint8_t {
    TT_NONE = 0,
    TT_EXACT = 1,
    TT_LOWER = 2, // beta cutoff (fail-high)
    TT_UPPER = 3  // fail-low
};

struct TTEntry {
    Key key = 0;
    Move best_move = MOVE_NONE;
    int16_t score = 0;
    int8_t depth = -1;
    uint8_t flag = TT_NONE;
    uint8_t age = 0;
};

// Lockless thread-safe entry using XOR checksum (safe for Lazy SMP!)
struct AtomicTTEntry {
    std::atomic<uint64_t> key_xor{0};
    std::atomic<uint64_t> data{0};
};

// 4-slot cache-line-aligned cluster (64 bytes = 1 CPU cache line)
struct alignas(64) TTCluster {
    AtomicTTEntry entries[4];
};

class TranspositionTable {
public:
    explicit TranspositionTable(size_t mb = 128);

    void resize(size_t mb);
    void clear();
    void new_search() { age_.fetch_add(1, std::memory_order_relaxed); }

    bool probe(Key key, TTEntry& out) const;
    void store(Key key, Move best_move, Score score, int depth, TTFlag flag);

    static Score score_to_tt(Score s, int ply);
    static Score score_from_tt(Score s, int ply);

private:
    std::unique_ptr<TTCluster[]> table_;
    size_t count_ = 0;
    size_t mask_ = 0;
    std::atomic<uint8_t> age_{0};
};

} // namespace well
