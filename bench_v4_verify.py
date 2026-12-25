#!/usr/bin/env python3
import sys
sys.path.insert(0, "/home/antigravity/WellEngine")
from bench_v4 import run_series

v4 = "/home/antigravity/WellEngine/wellengine"
v3 = "/home/antigravity/WellEngine/wellengine_v3"
sf = "/usr/games/stockfish"

# 1. Pure engine vs engine (equal conditions, OwnBook=false)
run_series("WellEngine 4.0 (4T, NoBook) vs WellEngine 3.0 (4T) [Equal Time]",
           v4, {"Hash": 128, "Threads": 4, "OwnBook": False, "UseNNUE": False, "TalAggression": 135},
           v3, {"Hash": 128, "Threads": 4, "UseNNUE": False, "TalAggression": 135},
           games=6, t1=0.25, t2=0.25)

# 2. Stockfish 16 Elo 2850, 3000, 3100 with OwnBook=true
for elo, g in [(2850, 6), (3000, 6), (3100, 4)]:
    run_series(f"WellEngine 4.0 (4T, Book) vs Stockfish 16 (Elo {elo})",
               v4, {"Hash": 128, "Threads": 4, "OwnBook": True, "UseNNUE": False, "TalAggression": 135},
               sf, {"Threads": 1, "Hash": 64, "UCI_LimitStrength": True, "UCI_Elo": elo},
               games=g, t1=0.35, t2=0.15, pgn_out=f"games_v4_sf{elo}.pgn")

# 3. Stockfish 16 FULL STRENGTH
run_series("WellEngine 4.0 (4T, Book) vs Stockfish 16 (FULL STRENGTH)",
           v4, {"Hash": 128, "Threads": 4, "OwnBook": True, "UseNNUE": False, "TalAggression": 135},
           sf, {"Threads": 1, "Hash": 64},
           games=2, t1=0.4, t2=0.1, pgn_out="games_v4_full.pgn")
