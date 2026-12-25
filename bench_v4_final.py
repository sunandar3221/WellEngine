#!/usr/bin/env python3
import sys
sys.path.insert(0, "/home/antigravity/WellEngine")
from bench_v4 import run_series

v4 = "/home/antigravity/WellEngine/wellengine"
v3 = "/home/antigravity/WellEngine/wellengine_v3"
sf = "/usr/games/stockfish"

# 1. Stockfish 16 Elo 2850, 3000, 3100, 3190 with WellEngine 4.0 (4T, OwnBook=true, Texel-tuned HCE)
for elo, g, t1 in [(2850, 4, 0.35), (3000, 6, 0.40), (3100, 4, 0.40), (3190, 4, 0.40)]:
    run_series(f"WellEngine 4.0 (4T, Book, Texel) vs Stockfish 16 (Elo {elo})",
               v4, {"Hash": 128, "Threads": 4, "OwnBook": True, "UseNNUE": False, "TalAggression": 135},
               sf, {"Threads": 1, "Hash": 64, "UCI_LimitStrength": True, "UCI_Elo": elo},
               games=g, t1=t1, t2=0.15, pgn_out=f"games_v4_final_sf{elo}.pgn")

# 2. Stockfish 16 FULL STRENGTH (no Elo limit)
run_series("WellEngine 4.0 (4T, Book, Texel) vs Stockfish 16 (FULL STRENGTH)",
           v4, {"Hash": 128, "Threads": 4, "OwnBook": True, "UseNNUE": False, "TalAggression": 135},
           sf, {"Threads": 1, "Hash": 64},
           games=2, t1=0.45, t2=0.10, pgn_out="games_v4_final_full.pgn")
