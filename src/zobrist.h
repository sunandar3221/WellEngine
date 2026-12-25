#pragma once

#include "types.h"

namespace well {

namespace zobrist {

extern Key piece_keys[PIECE_NB][SQ_NB];
extern Key castling_keys[16];
extern Key ep_keys[9]; // 0..7 file, 8 none
extern Key side_key;

void init();

} // namespace zobrist

} // namespace well
