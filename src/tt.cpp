#include "tt.h"
#include <algorithm>

namespace well {

static inline uint64_t pack_data(Move best_move, Score score, int depth, TTFlag flag, uint8_t age) {
    uint64_t d = 0;
    d |= static_cast<uint64_t>(best_move & 0xFFFFF); // 20 bits
    d |= static_cast<uint64_t>(static_cast<uint16_t>(static_cast<int16_t>(score))) << 20; // 16 bits
    d |= static_cast<uint64_t>(static_cast<uint8_t>(static_cast<int8_t>(depth))) << 36;   // 8 bits
    d |= static_cast<uint64_t>(flag & 0x3) << 44;                                         // 2 bits
    d |= static_cast<uint64_t>(age) << 46;                                                // 8 bits
    return d;
}

static inline void unpack_data(uint64_t d, TTEntry& out) {
    out.best_move = static_cast<Move>(d & 0xFFFFF);
    out.score = static_cast<int16_t>((d >> 20) & 0xFFFF);
    out.depth = static_cast<int8_t>((d >> 36) & 0xFF);
    out.flag = static_cast<uint8_t>((d >> 44) & 0x3);
    out.age = static_cast<uint8_t>((d >> 46) & 0xFF);
}

TranspositionTable::TranspositionTable(size_t mb) {
    resize(mb);
}

void TranspositionTable::resize(size_t mb) {
    size_t bytes = mb * 1024ULL * 1024ULL;
    size_t count = 1;
    while ((count << 1) * sizeof(TTCluster) <= bytes) {
        count <<= 1;
    }
    table_ = std::make_unique<TTCluster[]>(count);
    count_ = count;
    mask_ = count - 1;
    age_.store(0, std::memory_order_relaxed);
}

void TranspositionTable::clear() {
    for (size_t i = 0; i < count_; ++i) {
        for (int j = 0; j < 4; ++j) {
            table_[i].entries[j].key_xor.store(0, std::memory_order_relaxed);
            table_[i].entries[j].data.store(0, std::memory_order_relaxed);
        }
    }
    age_.store(0, std::memory_order_relaxed);
}

bool TranspositionTable::probe(Key key, TTEntry& out) const {
    const TTCluster& cluster = table_[key & mask_];
    for (int i = 0; i < 4; ++i) {
        uint64_t d = cluster.entries[i].data.load(std::memory_order_relaxed);
        if (d == 0) continue;
        uint64_t kx = cluster.entries[i].key_xor.load(std::memory_order_relaxed);
        if ((kx ^ d) == key) {
            unpack_data(d, out);
            out.key = key;
            return out.flag != TT_NONE;
        }
    }
    return false;
}

void TranspositionTable::store(Key key, Move best_move, Score score, int depth, TTFlag flag) {
    TTCluster& cluster = table_[key & mask_];
    uint8_t cur_age = age_.load(std::memory_order_relaxed);

    int replace_idx = 0;
    int worst_value = 1000000;

    for (int i = 0; i < 4; ++i) {
        uint64_t old_d = cluster.entries[i].data.load(std::memory_order_relaxed);
        uint64_t old_kx = cluster.entries[i].key_xor.load(std::memory_order_relaxed);

        // Empty slot: use immediately
        if (old_d == 0) {
            replace_idx = i;
            worst_value = -1000000;
            break;
        }

        TTEntry old_e;
        unpack_data(old_d, old_e);

        // Same key: update if deeper, exact, or newer generation
        if ((old_kx ^ old_d) == key) {
            if (best_move == MOVE_NONE) {
                best_move = old_e.best_move;
            }
            bool do_update = (flag == TT_EXACT && old_e.flag != TT_EXACT)
                          || (old_e.age != cur_age)
                          || (depth >= old_e.depth - 2);
            if (do_update) {
                uint64_t new_d = pack_data(best_move, score, depth, flag, cur_age);
                cluster.entries[i].data.store(new_d, std::memory_order_relaxed);
                cluster.entries[i].key_xor.store(key ^ new_d, std::memory_order_relaxed);
            }
            return;
        }

        // Age-and-depth replacement heuristic
        int age_diff = static_cast<int>(static_cast<uint8_t>(cur_age - old_e.age));
        int val = old_e.depth - age_diff * 8 + (old_e.flag == TT_EXACT ? 2 : 0);
        if (val < worst_value) {
            worst_value = val;
            replace_idx = i;
        }
    }

    uint64_t new_d = pack_data(best_move, score, depth, flag, cur_age);
    cluster.entries[replace_idx].data.store(new_d, std::memory_order_relaxed);
    cluster.entries[replace_idx].key_xor.store(key ^ new_d, std::memory_order_relaxed);
}

Score TranspositionTable::score_to_tt(Score s, int ply) {
    if (s >= SCORE_MATE_IN_MAX) return s + ply;
    if (s <= -SCORE_MATE_IN_MAX) return s - ply;
    return s;
}

Score TranspositionTable::score_from_tt(Score s, int ply) {
    if (s >= SCORE_MATE_IN_MAX) return s - ply;
    if (s <= -SCORE_MATE_IN_MAX) return s + ply;
    return s;
}

} // namespace well
