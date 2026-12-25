#include "zobrist.h"

namespace well {

namespace zobrist {

Key piece_keys[PIECE_NB][SQ_NB];
Key castling_keys[16];
Key ep_keys[9];
Key side_key;

static uint64_t splitmix64(uint64_t& x) {
    uint64_t z = (x += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

void init() {
    uint64_t seed = 0x57454C4C454E47ULL; // "WELLENG"
    for (int p = 0; p < PIECE_NB; ++p) {
        for (int s = 0; s < SQ_NB; ++s) {
            piece_keys[p][s] = splitmix64(seed);
        }
    }
    for (int c = 0; c < 16; ++c) {
        castling_keys[c] = splitmix64(seed);
    }
    for (int e = 0; e < 9; ++e) {
        ep_keys[e] = splitmix64(seed);
    }
    side_key = splitmix64(seed);
}

} // namespace zobrist

} // namespace well
