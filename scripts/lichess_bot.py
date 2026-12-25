#!/usr/bin/env python3
"""Interactive Lichess Bot runner for WellEngine 4.3 (Linux, PC, and Android Termux).

Requirements:
    pip install chess requests

Usage:
    python3 scripts/lichess_bot.py
    (or pass --no-interactive with LICHESS_TOKEN set for headless mode)
"""

import argparse
import getpass
import json
import os
import sys
import threading
import time
from typing import Optional

import chess
import chess.engine
import requests

LICHESS_API = "https://lichess.org"


def detect_default_engine(root: str) -> str:
    candidates = [
        os.path.join(root, "wellengine"),
        os.path.join(root, "wellengine-android-arm64-v8a"),
        os.path.join(root, "wellengine-android-armeabi-v7a"),
    ]
    for path in candidates:
        if os.path.isfile(path) and os.access(path, os.X_OK):
            return path
    return candidates[0]


def list_nnue_weights(root: str) -> list[str]:
    found: list[str] = []
    weights_dir = os.path.join(root, "weights")
    if os.path.isdir(weights_dir):
        for name in sorted(os.listdir(weights_dir)):
            if name.endswith(".nnue"):
                found.append(os.path.join(weights_dir, name))
    root_nnue = os.path.join(root, "wellengine.nnue")
    if os.path.isfile(root_nnue):
        found.append(root_nnue)
    # Put wellengine_v6_18m.nnue first as default if present
    found.sort(key=lambda p: (0 if "v6_18m" in p else 1, p))
    return found


def prompt_str(label: str, default: str = "") -> str:
    suffix = f" [{default}]" if default else ""
    try:
        val = input(f"{label}{suffix}: ").strip()
    except EOFError:
        return default
    return val if val else default


def prompt_int(label: str, default: int, lo: int, hi: int) -> int:
    while True:
        raw = prompt_str(label, str(default))
        try:
            v = int(raw)
            if lo <= v <= hi:
                return v
        except ValueError:
            pass
        print(f"  Masukkan angka antara {lo} dan {hi}.")


def prompt_bool(label: str, default: bool = True) -> bool:
    d_str = "Y/n" if default else "y/N"
    raw = prompt_str(f"{label} ({d_str})", "").lower()
    if not raw:
        return default
    return raw in ("y", "yes", "ya", "1", "true")


def parse_args() -> argparse.Namespace:
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    default_engine = detect_default_engine(root)
    weights = list_nnue_weights(root)
    default_nnue = weights[0] if weights else os.path.join(root, "weights", "wellengine_v6_18m.nnue")

    p = argparse.ArgumentParser(description="Interactive Lichess Bot runner for WellEngine 4.3")
    p.add_argument("--token", default=os.environ.get("LICHESS_TOKEN"), help="Lichess BOT API token (or env LICHESS_TOKEN)")
    p.add_argument("--engine", default=default_engine, help="Path to WellEngine binary")
    p.add_argument("--nnue", default=default_nnue, help="Path to NNUE weights file")
    p.add_argument("--threads", type=int, default=2, help="UCI Threads (1-16)")
    p.add_argument("--hash", type=int, default=128, help="UCI Hash in MB (1-1024)")
    p.add_argument("--tal-aggression", type=int, default=150, help="TalAggression (50-250)")
    p.add_argument("--no-tal", action="store_true", help="Disable TalOverlay")
    p.add_argument("--contempt", type=int, default=20, help="UCI Contempt (-200..200)")
    p.add_argument("--no-book", action="store_true", help="Disable OwnBook")
    p.add_argument("--move-overhead", type=float, default=0.35, help="Seconds reserved for network latency")
    p.add_argument("--max-games", type=int, default=2, help="Max concurrent games")
    p.add_argument("--mode", choices=["both", "casual", "rated"], default="both", help="Challenge mode to accept")
    p.add_argument("--allow-correspondence", action="store_true", help="Accept correspondence games")
    p.add_argument("--no-interactive", action="store_true", help="Skip interactive setup & console")
    return p.parse_args()


def interactive_setup(args: argparse.Namespace) -> argparse.Namespace:
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    print("=" * 56)
    print("  WellEngine 4.3 — Interactive Lichess Bot Setup")
    print("=" * 56)

    if not args.token:
        while not args.token:
            args.token = getpass.getpass("Lichess BOT API Token (hidden): ").strip()
            if not args.token:
                print("  Token tidak boleh kosong. Buat di https://lichess.org/account/oauth/token")
    else:
        print("Token terdeteksi dari environment/argumen.")

    args.engine = prompt_str("Path binary engine", args.engine)

    weights = list_nnue_weights(root)
    if weights:
        print("\nPilih file NNUE weights:")
        for idx, path in enumerate(weights, 1):
            rel = os.path.relpath(path, root)
            print(f"  {idx}) {rel}")
        print(f"  {len(weights) + 1}) Tanpa NNUE (HCE only)")
        choice = prompt_int("Nomor pilihan", 1, 1, len(weights) + 1)
        args.nnue = "" if choice == len(weights) + 1 else weights[choice - 1]
    else:
        args.nnue = prompt_str("Path file NNUE (kosongkan untuk HCE)", args.nnue)

    args.threads = prompt_int("Threads CPU", args.threads, 1, 16)
    args.hash = prompt_int("Hash (MB)", args.hash, 1, 1024)

    use_tal = prompt_bool("Aktifkan Mikhail Tal Overlay?", not args.no_tal)
    args.no_tal = not use_tal
    if use_tal:
        args.tal_aggression = prompt_int("TalAggression (50-250)", args.tal_aggression, 50, 250)

    args.no_book = not prompt_bool("Aktifkan OwnBook (opening book)?", not args.no_book)
    args.max_games = prompt_int("Maksimal game bersamaan", args.max_games, 1, 10)

    print("\nMode tantangan yang diterima:")
    print("  1) Casual & Rated")
    print("  2) Casual saja")
    print("  3) Rated saja")
    m_choice = prompt_int("Pilih mode", 1, 1, 3)
    args.mode = {1: "both", 2: "casual", 3: "rated"}[m_choice]
    args.allow_correspondence = prompt_bool("Terima game correspondence?", args.allow_correspondence)
    print("")
    return args


class BotState:
    def __init__(self, args: argparse.Namespace, bot_id: str, bot_name: str):
        self.args = args
        self.bot_id = bot_id
        self.bot_name = bot_name
        self.lock = threading.Lock()
        self.active_games: set[str] = set()
        self.paused = False
        self.stop_event = threading.Event()
        self.wins = 0
        self.draws = 0
        self.losses = 0

    def record_result(self, winner: Optional[str], is_white: bool):
        with self.lock:
            if not winner:
                self.draws += 1
            elif (winner == "white" and is_white) or (winner == "black" and not is_white):
                self.wins += 1
            else:
                self.losses += 1


def open_engine(args: argparse.Namespace) -> chess.engine.SimpleEngine:
    engine = chess.engine.SimpleEngine.popen_uci(args.engine)
    if args.nnue and os.path.exists(args.nnue):
        # IMPORTANT: set NNUEFile BEFORE UseNNUE so nnue::loaded is true.
        engine.configure({"NNUEFile": args.nnue})
        engine.configure({"UseNNUE": True, "NNUEWeight": 100})
    engine.configure({
        "Hash": max(1, min(1024, args.hash)),
        "Threads": max(1, min(16, args.threads)),
        "TalOverlay": not args.no_tal,
        "TalAggression": max(50, min(250, args.tal_aggression)),
        "Contempt": max(-200, min(200, args.contempt)),
        "OwnBook": not args.no_book,
    })
    return engine


def should_accept(challenge: dict, bstate: BotState) -> tuple[bool, str]:
    args = bstate.args
    with bstate.lock:
        if bstate.paused:
            return False, "later"
        if len(bstate.active_games) >= args.max_games:
            return False, "later"
    variant = challenge.get("variant", {}).get("key", "")
    if variant != "standard":
        return False, "variant"
    rated = challenge.get("rated", False)
    if args.mode == "casual" and rated:
        return False, "casual"
    if args.mode == "rated" and not rated:
        return False, "rated"
    speed = challenge.get("speed", "")
    if speed == "correspondence" and not args.allow_correspondence:
        return False, "timeControl"
    if speed == "unlimited":
        return False, "timeControl"
    return True, ""


def compute_time_limit(state: dict, is_white: bool, overhead: float) -> chess.engine.Limit:
    wtime_ms = state.get("wtime")
    btime_ms = state.get("btime")
    winc_ms = state.get("winc", 0) or 0
    binc_ms = state.get("binc", 0) or 0

    if wtime_ms is None or btime_ms is None:
        return chess.engine.Limit(time=1.0)

    my_time = max(0.05, (wtime_ms if is_white else btime_ms) / 1000.0 - overhead)
    my_inc = (winc_ms if is_white else binc_ms) / 1000.0

    think = my_time / 28.0 + my_inc * 0.75
    think = max(0.05, min(think, my_time * 0.5, 10.0))
    return chess.engine.Limit(time=think)


def play_game(game_id: str, session: requests.Session, bstate: BotState):
    args = bstate.args
    engine: Optional[chess.engine.SimpleEngine] = None
    url = f"{LICHESS_API}/api/bot/game/stream/{game_id}"
    print(f"[GAME {game_id}] Connecting to stream...", flush=True)

    try:
        engine = open_engine(args)
        is_white: Optional[bool] = None
        initial_board = chess.Board()
        board = initial_board.copy()

        with session.get(url, stream=True, timeout=60) as resp:
            resp.raise_for_status()
            for raw in resp.iter_lines():
                if bstate.stop_event.is_set():
                    break
                if not raw:
                    continue
                event = json.loads(raw.decode("utf-8"))
                etype = event.get("type")

                if etype == "gameFull":
                    white_id = (event.get("white") or {}).get("id", "")
                    is_white = (white_id.lower() == bstate.bot_id.lower())
                    state = event.get("state", {})
                    init_fen = event.get("initialFen", "startpos")
                    initial_board = chess.Board() if init_fen == "startpos" else chess.Board(init_fen)
                    board = initial_board.copy()
                    print(f"[GAME {game_id}] Started as {'WHITE' if is_white else 'BLACK'}", flush=True)
                elif etype == "gameState":
                    state = event
                    board = initial_board.copy()
                else:
                    continue

                if state.get("status") not in ("created", "started"):
                    status = state.get("status")
                    winner = state.get("winner")
                    if is_white is not None:
                        bstate.record_result(winner, is_white)
                    print(f"[GAME {game_id}] Finished: {status} (winner={winner or 'draw'})", flush=True)
                    break

                moves_str = state.get("moves", "").strip()
                if moves_str:
                    for uci_m in moves_str.split():
                        m = chess.Move.from_uci(uci_m)
                        if m in board.legal_moves:
                            board.push(m)

                if is_white is not None and not board.is_game_over():
                    my_turn = (board.turn == chess.WHITE) == is_white
                    if my_turn:
                        limit = compute_time_limit(state, is_white, args.move_overhead)
                        res = engine.play(board, limit)
                        if res.move is None:
                            print(f"[GAME {game_id}] Engine returned no move.", flush=True)
                            continue
                        move_uci = res.move.uci()
                        mv_url = f"{LICHESS_API}/api/bot/game/{game_id}/move/{move_uci}"
                        r = session.post(mv_url, timeout=15)
                        if r.status_code != 200:
                            print(f"[GAME {game_id}] Move {move_uci} error {r.status_code}: {r.text}", flush=True)
                        else:
                            print(f"[GAME {game_id}] Played {move_uci} ({limit.time:.2f}s)", flush=True)
    except Exception as exc:
        print(f"[GAME {game_id}] Error: {exc}", flush=True)
    finally:
        if engine is not None:
            try:
                engine.quit()
            except Exception:
                pass
        with bstate.lock:
            bstate.active_games.discard(game_id)
        print(f"[GAME {game_id}] Stream closed.", flush=True)


def print_help():
    print(
        "\nPerintah interaktif:\n"
        "  status            - Lihat status bot, skor, dan game aktif\n"
        "  challenge         - Kirim tantangan ke user/bot Lichess lain\n"
        "  pause / resume    - Jeda / lanjutkan menerima tantangan baru\n"
        "  tal <50-250|on|off> - Ubah Mikhail Tal overlay untuk game baru\n"
        "  help              - Tampilkan daftar perintah\n"
        "  quit              - Hentikan bot dengan rapi\n",
        flush=True,
    )


def send_challenge(session: requests.Session):
    target = prompt_str("Username/bot tujuan")
    if not target:
        print("Dibatalkan.", flush=True)
        return
    base_min = prompt_int("Waktu dasar (menit)", 3, 1, 180)
    inc_sec = prompt_int("Increment (detik)", 2, 0, 180)
    rated = prompt_bool("Rated?", False)
    color = prompt_str("Warna (random/white/black)", "random").lower()
    if color not in ("random", "white", "black"):
        color = "random"

    payload = {
        "rated": rated,
        "clock.limit": base_min * 60,
        "clock.increment": inc_sec,
        "color": color,
        "variant": "standard",
    }
    try:
        r = session.post(f"{LICHESS_API}/api/challenge/{target}", data=payload, timeout=15)
        if r.status_code == 200:
            cid = r.json().get("challenge", {}).get("id", "?")
            print(f"[CHALLENGE] Terkirim ke {target} (id={cid}, {base_min}+{inc_sec}, {'rated' if rated else 'casual'})", flush=True)
        else:
            print(f"[CHALLENGE] Gagal ({r.status_code}): {r.text}", flush=True)
    except Exception as exc:
        print(f"[CHALLENGE] Error: {exc}", flush=True)


def interactive_console(session: requests.Session, bstate: BotState):
    print_help()
    while not bstate.stop_event.is_set():
        try:
            line = input("wellbot> ").strip()
        except (EOFError, KeyboardInterrupt):
            bstate.stop_event.set()
            break
        if not line:
            continue
        parts = line.split()
        cmd = parts[0].lower()

        if cmd == "help":
            print_help()
        elif cmd == "status":
            with bstate.lock:
                games = list(bstate.active_games)
                w, d, l = bstate.wins, bstate.draws, bstate.losses
                paused = bstate.paused
            tal_str = "OFF" if bstate.args.no_tal else f"ON ({bstate.args.tal_aggression})"
            nnue_str = os.path.basename(bstate.args.nnue) if bstate.args.nnue else "HCE only"
            print(
                f"Bot: {bstate.bot_name} | Paused: {paused} | Active games: {len(games)} {games}\n"
                f"Score: +{w} ={d} -{l} | NNUE: {nnue_str} | Tal: {tal_str} | Mode: {bstate.args.mode}",
                flush=True,
            )
        elif cmd == "pause":
            with bstate.lock:
                bstate.paused = True
            print("Bot dijeda (tidak menerima tantangan baru).", flush=True)
        elif cmd == "resume":
            with bstate.lock:
                bstate.paused = False
            print("Bot dilanjutkan (siap menerima tantangan).", flush=True)
        elif cmd == "tal":
            if len(parts) < 2:
                print("Gunakan: tal <50-250|on|off>", flush=True)
            elif parts[1].lower() == "off":
                bstate.args.no_tal = True
                print("TalOverlay dimatikan untuk game baru.", flush=True)
            elif parts[1].lower() == "on":
                bstate.args.no_tal = False
                print(f"TalOverlay diaktifkan ({bstate.args.tal_aggression}) untuk game baru.", flush=True)
            else:
                try:
                    val = max(50, min(250, int(parts[1])))
                    bstate.args.no_tal = False
                    bstate.args.tal_aggression = val
                    print(f"TalAggression diubah ke {val} untuk game baru.", flush=True)
                except ValueError:
                    print("Nilai tidak valid. Gunakan angka 50-250, 'on', atau 'off'.", flush=True)
        elif cmd == "challenge":
            send_challenge(session)
        elif cmd in ("quit", "exit"):
            print("Menghentikan bot...", flush=True)
            bstate.stop_event.set()
            break
        else:
            print(f"Perintah tidak dikenal: {cmd}. Ketik 'help'.", flush=True)


def main() -> int:
    args = parse_args()
    if not args.no_interactive and sys.stdin.isatty():
        args = interactive_setup(args)

    if not args.token:
        print("ERROR: Missing Lichess API token.", file=sys.stderr)
        print("Set LICHESS_TOKEN env var or pass --token lip_xxx", file=sys.stderr)
        return 1
    if not os.path.isfile(args.engine):
        print(f"ERROR: Engine binary not found: {args.engine}", file=sys.stderr)
        print("Build it first with: make -j4  (atau ./scripts/build_android.sh)", file=sys.stderr)
        return 1

    session = requests.Session()
    session.headers.update({"Authorization": f"Bearer {args.token}"})

    acct = session.get(f"{LICHESS_API}/api/account", timeout=15)
    if acct.status_code != 200:
        print(f"ERROR: Auth failed ({acct.status_code}): {acct.text}", file=sys.stderr)
        return 1
    account = acct.json()
    bot_id = account.get("id", "")
    bot_name = account.get("username", bot_id)
    title = account.get("title", "")
    print(f"Logged in as: {bot_name} (title={title or 'NONE'})", flush=True)
    if title != "BOT":
        print("WARNING: Akun belum di-upgrade ke BOT account.", file=sys.stderr)
        print("Upgrade di: https://lichess.org/api#tag/Bot/operation/botAccountUpgrade", file=sys.stderr)

    bstate = BotState(args, bot_id, bot_name)

    if not args.no_interactive and sys.stdin.isatty():
        console_thread = threading.Thread(target=interactive_console, args=(session, bstate), daemon=True)
        console_thread.start()

    print("Listening for Lichess challenges and games... (Ctrl+C to stop)", flush=True)
    while not bstate.stop_event.is_set():
        try:
            with session.get(f"{LICHESS_API}/api/stream/event", stream=True, timeout=60) as resp:
                resp.raise_for_status()
                for raw in resp.iter_lines():
                    if bstate.stop_event.is_set():
                        break
                    if not raw:
                        continue
                    event = json.loads(raw.decode("utf-8"))
                    etype = event.get("type")

                    if etype == "challenge":
                        ch = event.get("challenge", {})
                        cid = ch.get("id", "")
                        challenger = (ch.get("challenger") or {}).get("name", "?")
                        ok, reason = should_accept(ch, bstate)
                        if ok:
                            session.post(f"{LICHESS_API}/api/challenge/{cid}/accept", timeout=15)
                            print(f"[CHALLENGE] Accepted {cid} from {challenger}", flush=True)
                        else:
                            session.post(
                                f"{LICHESS_API}/api/challenge/{cid}/decline",
                                json={"reason": reason},
                                timeout=15,
                            )
                            print(f"[CHALLENGE] Declined {cid} from {challenger} ({reason})", flush=True)

                    elif etype == "gameStart":
                        game_id = (event.get("game") or {}).get("id", "")
                        if not game_id:
                            continue
                        with bstate.lock:
                            if game_id in bstate.active_games:
                                continue
                            bstate.active_games.add(game_id)
                        t = threading.Thread(
                            target=play_game,
                            args=(game_id, session, bstate),
                            daemon=True,
                        )
                        t.start()
        except KeyboardInterrupt:
            print("\nStopping Lichess bot.", flush=True)
            bstate.stop_event.set()
            break
        except Exception as exc:
            if bstate.stop_event.is_set():
                break
            print(f"[STREAM] Reconnecting in 5s after error: {exc}", flush=True)
            time.sleep(5)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
