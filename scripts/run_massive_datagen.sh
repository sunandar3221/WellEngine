#!/usr/bin/env bash
set -euo pipefail

# Usage: ./scripts/run_massive_datagen.sh [TARGET_POSITIONS] [DEPTH] [WORKERS] [OUT_DIR]
# Example for 20 million positions on 4 cores at depth 5:
#   ./scripts/run_massive_datagen.sh 20000000 5 4 data/massive
# Example for 20 million positions on 32 cores at depth 6:
#   ./scripts/run_massive_datagen.sh 20000000 6 32 data/massive

TARGET_POS="${1:-20000000}"
DEPTH="${2:-5}"
WORKERS="${3:-$(nproc)}"
OUT_DIR="${4:-/home/antigravity/WellEngine/data_massive}"
ENGINE="/home/antigravity/WellEngine/wellengine"
GAMES_PER_CHUNK=250

mkdir -p "$OUT_DIR"

echo "=== WellEngine Massive High-Quality Datagen ==="
echo "Target positions : $TARGET_POS"
echo "Search depth     : $DEPTH"
echo "Parallel workers : $WORKERS"
echo "Output dir       : $OUT_DIR"
echo "Games per chunk  : $GAMES_PER_CHUNK"
echo ""

worker_loop() {
    local wid="$1"
    local out_file="$OUT_DIR/shard_w${wid}_d${DEPTH}.txt"
    local log_file="$OUT_DIR/worker_${wid}.log"
    while true; do
        local cur_total
        cur_total=$(cat "$OUT_DIR"/shard_w*.txt 2>/dev/null | wc -l || echo 0)
        if (( cur_total >= TARGET_POS )); then
            echo "[worker $wid] Target reached ($cur_total >= $TARGET_POS). Stopping." >> "$log_file"
            break
        fi
        printf "setoption name UseNNUE value true\nsetoption name NNUEWeight value 100\nsetoption name OwnBook value false\ndatagen %d %d %s\nquit\n" \
            "$GAMES_PER_CHUNK" "$DEPTH" "$out_file" | "$ENGINE" >> "$log_file" 2>&1
    done
}

pids=()
for (( i=1; i<=WORKERS; i++ )); do
    worker_loop "$i" &
    pids+=($!)
done

trap 'echo "Stopping workers..."; kill "${pids[@]}" 2>/dev/null || true; wait; exit 0' INT TERM

start_ts=$(date +%s)
start_pos=$(cat "$OUT_DIR"/shard_w*.txt 2>/dev/null | wc -l || echo 0)

while true; do
    sleep 15
    alive=0
    for pid in "${pids[@]}"; do
        if kill -0 "$pid" 2>/dev/null; then
            alive=$((alive + 1))
        fi
    done
    cur_pos=$(cat "$OUT_DIR"/shard_w*.txt 2>/dev/null | wc -l || echo 0)
    now_ts=$(date +%s)
    elapsed=$(( now_ts - start_ts ))
    (( elapsed == 0 )) && elapsed=1
    new_pos=$(( cur_pos - start_pos ))
    rate=$(( new_pos / elapsed ))
    if (( rate > 0 && cur_pos < TARGET_POS )); then
        rem_sec=$(( (TARGET_POS - cur_pos) / rate ))
        eta=$(printf "%dh %dm" $((rem_sec/3600)) $(((rem_sec%3600)/60)))
    else
        eta="done"
    fi
    printf "[progress] %d / %d pos | rate=%d pos/s | active_workers=%d | ETA=%s\n" \
        "$cur_pos" "$TARGET_POS" "$rate" "$alive" "$eta"
    if (( alive == 0 || cur_pos >= TARGET_POS )); then
        break
    fi
done

wait
echo "=== Datagen complete! Files in $OUT_DIR ==="
ls -lh "$OUT_DIR"/shard_w*.txt
