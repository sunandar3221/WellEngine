#!/usr/bin/env python3
import sys
sys.path.insert(0, "/home/antigravity/WellEngine")
from bench_nnue_v3 import run_series

w = "/home/antigravity/WellEngine/wellengine"
sf = "/usr/games/stockfish"

# 1. NNUE v6 (18M+2M) vs NNUE v5 (10M+2M) - equal time, 4T, no book
run_series("WellEngine v6 (18M+2M) vs v5 (10M+2M) [Equal Time, 4T, NoBook]",
           w, {"Hash": 256, "Threads": 4, "UseNNUE": True, "NNUEWeight": 100, "NNUEFile": "wellengine_v6_18m.nnue", "OwnBook": False, "Contempt": 0},
           w, {"Hash": 256, "Threads": 4, "UseNNUE": True, "NNUEWeight": 100, "NNUEFile": "wellengine_v5_10m.nnue", "OwnBook": False, "Contempt": 0},
           games=4, t1=0.4, t2=0.4, pgn_out="games_v6_18m_vs_10m.pgn")

# 2. NNUE v6 (18M+2M) vs Stockfish 16 Elo 2850 & 3000
for elo in [2850, 3000]:
    run_series(f"WellEngine v6 (18M+2M, 4T, Book, 0.9s) vs Stockfish 16 (Elo {elo})",
               w, {"Hash": 256, "Threads": 4, "UseNNUE": True, "NNUEWeight": 100, "NNUEFile": "wellengine_v6_18m.nnue", "OwnBook": True, "Contempt": 0},
               sf, {"Threads": 1, "Hash": 64, "UCI_LimitStrength": True, "UCI_Elo": elo},
               games=4, t1=0.9, t2=0.15, pgn_out=f"games_v6_18m_sf{elo}.pgn")
