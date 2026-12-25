#!/usr/bin/env bash
set -euo pipefail

cd /home/antigravity/WellEngine
LOG="stage_18m.log"

echo "[$(date -u '+%H:%M:%S')] === Starting Stage 1: Pre-train on FULL 18M Lichess ===" | tee "$LOG"
./train_nnue lichess_18m.txt wellengine_pretrain_18m.nnue 10 0.003 0.72 4 none 8192 >> "$LOG" 2>&1

echo "[$(date -u '+%H:%M:%S')] === Starting Stage 2: Fine-tune on 2M WellEngine self-play (lr=0.0005) ===" | tee -a "$LOG"
./train_nnue selfplay_2m.txt wellengine_v6_18m.nnue 12 0.0005 0.72 4 wellengine_pretrain_18m.nnue 4096 >> "$LOG" 2>&1

cp wellengine_v6_18m.nnue wellengine.nnue
echo "[$(date -u '+%H:%M:%S')] === Activated wellengine_v6_18m.nnue as wellengine.nnue ===" | tee -a "$LOG"

echo "[$(date -u '+%H:%M:%S')] === Starting Benchmarks: v6 (18M) vs v5 (10M) & SF16 2850/3000 ===" | tee -a "$LOG"
python3 bench_v6_18m.py >> "$LOG" 2>&1

echo "[$(date -u '+%H:%M:%S')] === ALL DONE! ===" | tee -a "$LOG"
