#!/usr/bin/env bash
set -euo pipefail

cd /home/antigravity/WellEngine
LOG="stage_10m.log"
TARGET=10000000

echo "[$(date -u '+%H:%M:%S')] Watcher started. Waiting for lichess_18m.txt >= $TARGET lines..." | tee -a "$LOG"

while true; do
    lines=$(wc -l < lichess_18m.txt 2>/dev/null || echo 0)
    echo "[$(date -u '+%H:%M:%S')] lichess_18m.txt lines=$lines / $TARGET" >> "$LOG"
    if (( lines >= TARGET )); then
        echo "[$(date -u '+%H:%M:%S')] Reached $lines lines! Taking clean 10M snapshot (leaving 18M download running)..." | tee -a "$LOG"
        head -n "$TARGET" lichess_18m.txt > lichess_10m_snap.txt
        snap_lines=$(wc -l < lichess_10m_snap.txt)
        echo "[$(date -u '+%H:%M:%S')] Snapshot saved: lichess_10m_snap.txt ($snap_lines lines)" | tee -a "$LOG"
        break
    fi
    sleep 30
done

echo "[$(date -u '+%H:%M:%S')] Starting Stage 1 (Pre-train on 10M Lichess)..." | tee -a "$LOG"
./train_nnue lichess_10m_snap.txt wellengine_pretrain_10m.nnue 10 0.003 0.72 4 none 8192 >> "$LOG" 2>&1

echo "[$(date -u '+%H:%M:%S')] Starting Stage 2 (Fine-tune on 2M WellEngine self-play, lr=0.0005)..." | tee -a "$LOG"
./train_nnue selfplay_2m.txt wellengine_v5_10m.nnue 12 0.0005 0.72 4 wellengine_pretrain_10m.nnue 4096 >> "$LOG" 2>&1

echo "[$(date -u '+%H:%M:%S')] DONE! Model ready at wellengine_v5_10m.nnue" | tee -a "$LOG"
ls -lh wellengine_pretrain_10m.nnue wellengine_v5_10m.nnue >> "$LOG"
