#!/usr/bin/env python3
import sys
sys.path.insert(0, "/home/antigravity/WellEngine")
from bench_nnue_v3 import run_series

w = "/home/antigravity/WellEngine/wellengine"
sf = "/usr/games/stockfish"

# 1. NNUE v4 vs NNUE v3 (equal time, 4T, no book)
run_series("WellEngine NNUE v4 (614k) vs NNUE v3 (381k) [Equal Time, 4T]",
           w, {"Hash": 256, "Threads": 4, "UseNNUE": True, "NNUEWeight": 100, "NNUEFile": "wellengine.nnue", "OwnBook": False},
           w, {"Hash": 256, "Threads": 4, "UseNNUE": True, "NNUEWeight": 100, "NNUEFile": "wellengine_nnue_v3.nnue", "OwnBook": False},
           games=4, t1=0.35, t2=0.35, pgn_out="games_nnuev4_vs_v3.pgn")

# 2. NNUE v4 vs Stockfish 16 Elo 2850 & 3000
for elo in [2850, 3000]:
    run_series(f"WellEngine NNUE v4 (614k, 4T, Book, 0.9s) vs Stockfish 16 (Elo {elo})",
               w, {"Hash": 256, "Threads": 4, "UseNNUE": True, "NNUEWeight": 100, "NNUEFile": "wellengine.nnue", "OwnBook": True, "Contempt": 0},
               sf, {"Threads": 1, "Hash": 64, "UCI_LimitStrength": True, "UCI_Elo": elo},
               games=4, t1=0.9, t2=0.15, pgn_out=f"games_nnuev4_sf{elo}.pgn")
