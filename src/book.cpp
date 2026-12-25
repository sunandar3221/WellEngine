#include "book.h"
#include "movegen.h"
#include <vector>
#include <sstream>
#include <unordered_map>
#include <random>
#include <chrono>

namespace well {

namespace book {

struct BookEntry {
    std::vector<Move> moves;
};

static bool initialized = false;
static std::unordered_map<Key, BookEntry> table;
static std::mt19937_64 rng;

// Classic public GM & Mikhail Tal opening theory lines (UCI notation)
static const char* const OPENING_LINES[] = {
    // Sicilian Defense (Tal's signature sharp battleground!)
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 a7a6 f1e2 e7e5 d4b3 f8e7 e1g1 e8g8",
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 a7a6 c1g5 e7e6 f2f4 f8e7 d1f3 d8c7 e1c1",
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 g7g6 c1e3 f8g7 f2f3 e8g8 d1d2 b8c6",
    "e2e4 c7c5 g1f3 e7e6 d2d4 c5d4 f3d4 b8c6 b1c3 d8c7 c1e3 a7a6 f1d3 g8f6 e1g1",
    "e2e4 c7c5 g1f3 b8c6 d2d4 c5d4 f3d4 g8f6 b1c3 e7e5 d4b5 d7d6 c1g5 a7a6 b5a3 b7b5",
    // Ruy Lopez / Spanish Game (classic championship theory)
    "e2e4 e7e5 g1f3 b8c6 f1b5 a7a6 b5a4 g8f6 e1g1 f8e7 f1e1 b7b5 a4b3 d7d6 c2c3 e8g8",
    "e2e4 e7e5 g1f3 b8c6 f1b5 g8f6 e1g1 f6e4 d2d4 e4d6 b5c6 d7c6 d4e5 d6f5 d1d8 e8d8",
    // Italian Game
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 c2c3 g8f6 d2d3 d7d6 e1g1 a7a6",
    "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 d2d3 f8c5 c2c3 d7d6 e1g1 e8g8",
    // French Defense (Tal played sharp attacks against it!)
    "e2e4 e7e6 d2d4 d7d5 b1c3 g8f6 c1g5 f8e7 e4e5 f6d7 g5e7 d8e7 f2f4",
    "e2e4 e7e6 d2d4 d7d5 b1c3 f8b4 e4e5 c7c5 a2a3 b4c3 b2c3 g8e7",
    // Caro-Kann Defense (Tal vs Botvinnik 1960!)
    "e2e4 c7c6 d2d4 d7d5 b1c3 d5e4 c3e4 c8f5 e4g3 f5g6 h2h4 h7h6 g1f3 b8d7 h4h5 g6h7 f1d3",
    "e2e4 c7c6 d2d4 d7d5 b1c3 d5e4 c3e4 b8d7 g1f3 g8f6 e4f6 d7f6 c2c3",
    // King's Indian Defense (Tal's favorite hypermodern weapon!)
    "d2d4 g8f6 c2c4 g7g6 b1c3 f8g7 e2e4 d7d6 g1f3 e8g8 f1e2 e7e5 e1g1 b8c6 d4d5 c6e7",
    "d2d4 g8f6 c2c4 g7g6 b1c3 f8g7 e2e4 d7d6 f2f3 e8g8 c1e3 e7e5 d4d5",
    // Queen's Gambit Declined
    "d2d4 d7d5 c2c4 e7e6 b1c3 g8f6 c1g5 f8e7 e2e3 e8g8 g1f3 h7h6 g5h4",
    "d2d4 d7d5 c2c4 e7e6 b1c3 g8f6 c4d5 e6d5 c1g5 c7c6 e2e3 f8e7 f1d3",
    // Nimzo-Indian Defense
    "d2d4 g8f6 c2c4 e7e6 b1c3 f8b4 e2e3 e8g8 f1d3 d7d5 g1f3 c7c5 e1g1",
    // Slav Defense
    "d2d4 d7d5 c2c4 c7c6 g1f3 g8f6 b1c3 d5c4 a2a4 c8f5 e2e3 e7e6 f1c4 f8b4",
    // English Opening
    "c2c4 e7e5 b1c3 g8f6 g1f3 b8c6 g2g3 d7d5 c4d5 f6d5 f1g2 d5b6 e1g1 f8e7",
    // Modern Benoni (Tal's razor-sharp favorite!)
    "d2d4 g8f6 c2c4 c7c5 d4d5 e7e6 b1c3 e6d5 c4d5 d7d6 e2e4 g7g6 g1f3 f8g7"
};

static void add_move(Key k, Move m) {
    auto& vec = table[k].moves;
    for (Move existing : vec) {
        if (existing == m) return;
    }
    vec.push_back(m);
}

static void init() {
    initialized = true;
    rng.seed(std::chrono::steady_clock::now().time_since_epoch().count());

    for (const char* line : OPENING_LINES) {
        Position pos;
        pos.set_startpos();
        std::istringstream iss(line);
        std::string mv_str;
        UndoInfo u;
        while (iss >> mv_str) {
            Move m = movegen::parse_uci(pos, mv_str);
            if (m == MOVE_NONE) break;
            add_move(pos.hash(), m);
            pos.make_move(m, u);
        }
    }
}

Move probe(const Position& pos) {
    if (!initialized) init();
    auto it = table.find(pos.hash());
    if (it == table.end() || it->second.moves.empty()) return MOVE_NONE;
    const auto& vec = it->second.moves;
    return vec[rng() % vec.size()];
}

} // namespace book

} // namespace well
