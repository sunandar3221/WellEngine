#!/usr/bin/env python3
import json
import math
import subprocess
import sys
import time

URL = "https://database.lichess.org/lichess_db_eval.jsonl.zst"

def has_queen_and_activity(fen_board):
    # Count queens and non-pawn pieces to favor sharp attacking Tal-style middlegames
    q = fen_board.count("Q") + fen_board.count("q")
    pieces = sum(fen_board.count(c) for c in "NBRQnbrq")
    return q >= 1 and pieces >= 6

def main():
    target = int(sys.argv[1]) if len(sys.argv) > 1 else 2000000
    out_path = sys.argv[2] if len(sys.argv) > 2 else "/home/antigravity/WellEngine/lichess_tal.txt"

    print(f"Streaming Lichess eval DB -> {out_path} (target={target:,} sharp positions)", flush=True)
    cmd = f"curl -sL --retry 3 '{URL}' | zstd -dc --quiet"
    proc = subprocess.Popen(cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1024*1024)

    kept = 0
    seen = 0
    t0 = time.time()

    with open(out_path, "w", buffering=1024*1024) as out:
        for line in proc.stdout:
            seen += 1
            try:
                obj = json.loads(line)
            except Exception:
                continue

            fen = obj.get("fen")
            evals = obj.get("evals")
            if not fen or not evals:
                continue

            best = evals[0]
            depth = best.get("depth", 0)
            pvs = best.get("pvs")
            if depth < 18 or not pvs:
                continue

            cp = pvs[0].get("cp")
            if cp is None:
                continue  # skip forced mate entries

            if abs(cp) > 1200:
                continue

            # Keep sharp middlegames (Tal style!) at 100%, and quiet endgames at ~35% for endgame accuracy
            board_part = fen.split(" ", 1)[0]
            sharp = has_queen_and_activity(board_part)
            if not sharp and (seen % 3 != 0):
                continue

            # Lichess JSONL cp is already from White's perspective!
            wdl = 1.0 / (1.0 + math.exp(-cp / 400.0))
            out.write(f"{fen}|{cp}|{wdl:.4f}\n")
            kept += 1

            if kept % 200000 == 0:
                dt = max(0.001, time.time() - t0)
                print(f"  [lichess] kept={kept:,} / {target:,} (seen={seen:,}, {kept/dt:,.0f} pos/s, {dt:.1f}s)", flush=True)

            if kept >= target:
                break

    proc.terminate()
    try:
        proc.wait(timeout=5)
    except Exception:
        proc.kill()

    dt = max(0.001, time.time() - t0)
    print(f"Done! Saved {kept:,} Lichess positions to {out_path} in {dt:.1f}s ({kept/dt:,.0f} pos/s)", flush=True)

if __name__ == "__main__":
    main()
