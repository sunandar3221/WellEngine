#!/usr/bin/env bash
set -euo pipefail

# Train WellEngine v7 WENNUE03 (4 King Buckets x 768 -> 512x2 -> 8 Output Buckets)
# Uses WDL Binary Cross-Entropy (BCE), calibrated K=300, and cosine annealing LR.
#
# Usage:
#   ./scripts/train_v7_wennue03.sh <dataset.txt> [out.nnue] [epochs=16] [threads=4]
#
# Tip: Use a large Stockfish/Lichess eval dataset (FEN|white_cp|wdl) directly.
# Avoid overfitting with many epochs on a small self-play file.

DATA="${1:-lichess_18m.txt}"
OUT="${2:-weights/wellengine_v7_wennue03.nnue}"
EPOCHS="${3:-16}"
THREADS="${4:-$(nproc 2>/dev/null || echo 4)}"
LR="${LR:-0.002}"
LAMBDA="${LAMBDA:-0.80}"
LOSS="${LOSS:-bce}"
K_SCALE="${K_SCALE:-300}"
BATCH="${BATCH:-4096}"

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

if [[ ! -x "./train_nnue" ]]; then
    echo "Building train_nnue..."
    make trainer
fi

if [[ ! -f "$DATA" ]]; then
    echo "ERROR: Dataset not found: $DATA"
    echo "Provide a dataset formatted as: FEN|white_cp|wdl"
    exit 1
fi

mkdir -p "$(dirname "$OUT")"
echo "=== Training WENNUE03: data=$DATA -> out=$OUT (epochs=$EPOCHS, lr=$LR, lambda=$LAMBDA, loss=$LOSS, K=$K_SCALE, threads=$THREADS) ==="
./train_nnue "$DATA" "$OUT" "$EPOCHS" "$LR" "$LAMBDA" "$THREADS" "$LOSS" "$K_SCALE" "$BATCH"
echo "Done! Load in WellEngine with: setoption name NNUEFile value $OUT"
