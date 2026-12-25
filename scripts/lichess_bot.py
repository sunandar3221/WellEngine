#!/usr/bin/env python3
"""Interactive Lichess Bot runner for WellEngine 4.3 (Linux, PC, and Android Termux).

Requirements:
    pip install chess requests

Features:
    - Remembers your Lichess API token and settings in ~/.wellengine_bot.json (0600)
    - Smart auto-detection for both repo layout (scripts/lichess_bot.py) and zip layout
    - Auto-picks the right Android ABI (arm64-v8a / armeabi-v7a) and auto-chmod +x
    - Automatically copies binary from /sdcard (noexec) to ~/wellengine_bin on Termux
    - Interactive setup wizard & live console commands while running
"""

import argparse
import getpass
import json
import os
import platform
import shutil
import stat
import sys
import threading
import time
from typing import Optional

import chess
import chess.engine
import requests

LICHESS_API = "https://lichess.org"
CONFIG_PATH = os.path.join(os.path.expanduser("~"), ".wellengine_bot.json")


def get_search_dirs() -> list[str]:
    script_dir = os.path.dirname(os.path.abspath(__file__))
    parent_dir = os.path.dirname(script_dir)
    cwd = os.getcwd()
    dirs: list[str] = []
    for d in (script_dir, cwd, parent_dir):
        if d and d not in dirs and os.path.isdir(d):
            dirs.append(d)
    return dirs


def preferred_engine_names() -> list[str]:
    mach = platform.machine().lower()
    if any(k in mach for k in ("aarch64", "arm64")):
        return [
            "wellengine-android-arm64-v8a",
            "wellengine",
            "wellengine-android-armeabi-v7a",
        ]
    if mach.startswith("arm"):
        return [
            "wellengine-android-armeabi-v7a",
            "wellengine",
            "wellengine-android-arm64-v8a",
        ]
    return [
        "wellengine",
        "wellengine-android-arm64-v8a",
        "wellengine-android-armeabi-v7a",
    ]


def find_all_engines() -> list[str]:
    names = preferred_engine_names()
    found: list[str] = []
    for d in get_search_dirs():
        for name in names:
            p = os.path.join(d, name)
            if os.path.isfile(p) and p not in found:
                found.append(p)
    return found


def detect_default_engine() -> str:
    found = find_all_engines()
    if found:
        return found[0]
    script_dir = os.path.dirname(os.path.abspath(__file__))
    return os.path.join(script_dir, preferred_engine_names()[0])


def list_nnue_weights() -> list[str]:
    found: list[str] = []
    seen_real: set[str] = set()
    for base in get_search_dirs():
        for sub in (base, os.path.join(base, "weights")):
            if not os.path.isdir(sub):
                continue
            for name in sorted(os.listdir(sub)):
                if name.endswith(".nnue"):
                    p = os.path.join(sub, name)
                    rp = os.path.realpath(p)
                    if os.path.isfile(p) and rp not in seen_real:
                        seen_real.add(rp)
                        found.append(p)
    found.sort(key=lambda p: (0 if "pretrain_18m" in p else (1 if "v6_18m" in p else 2), p))
    return found


def ensure_executable(engine_path: str) -> str:
    """Ensure engine binary is executable; on Android /sdcard (noexec), copy to ~/wellengine_bin."""
    engine_path = os.path.expanduser(engine_path)
    if not os.path.isfile(engine_path):
        return engine_path

    # If on Android shared storage, Android mounts it noexec -> copy into Termux home
    lower = os.path.abspath(engine_path).lower()
    on_shared_storage = any(
        lower.startswith(prefix)
        for prefix in ("/storage/", "/sdcard/", "/mnt/sdcard/")
    )
    if on_shared_storage:
        home_bin_dir = os.path.join(os.path.expanduser("~"), "wellengine_bin")
        os.makedirs(home_bin_dir, exist_ok=True)
        dest = os.path.join(home_bin_dir, os.path.basename(engine_path))
        if not os.path.isfile(dest) or os.path.getsize(dest) != os.path.getsize(engine_path):
            shutil.copy2(engine_path, dest)
            print(f"[INFO] Binary disalin dari shared storage ke {dest} (agar bisa dieksekusi di Termux).", flush=True)
        engine_path = dest

    try:
        mode = os.stat(engine_path).st_mode
        if not (mode & stat.S_IXUSR):
            os.chmod(engine_path, mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    except OSError:
        pass
    return engine_path


def load_saved_config() -> dict:
    if not os.path.isfile(CONFIG_PATH):
        return {}
    try:
        with open(CONFIG_PATH, "r", encoding="utf-8") as f:
            data = json.load(f)
            return data if isinstance(data, dict) else {}
    except Exception:
        return {}


def save_config(args: argparse.Namespace) -> None:
    data = {
        "token": args.token,
        "engine": args.engine,
        "nnue": args.nnue,
        "threads": args.threads,
        "hash": args.hash,
        "no_tal": args.no_tal,
        "tal_aggression": args.tal_aggression,
        "contempt": args.contempt,
        "no_book": args.no_book,
        "max_games": args.max_games,
        "mode": args.mode,
        "allow_correspondence": args.allow_correspondence,
        "move_overhead": args.move_overhead,
    }
    try:
        with open(CONFIG_PATH, "w", encoding="utf-8") as f:
            json.dump(data, f, indent=2)
        os.chmod(CONFIG_PATH, 0o600)
    except OSError as exc:
        print(f"[WARN] Gagal menyimpan konfigurasi ke {CONFIG_PATH}: {exc}", flush=True)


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
    saved = load_saved_config()
    weights = list_nnue_weights()
    saved_engine = saved.get("engine", "")
    default_engine = saved_engine if (saved_engine and os.path.isfile(saved_engine)) else detect_default_engine()
    saved_nnue = saved.get("nnue", "")
    default_nnue = saved_nnue if (saved_nnue and os.path.isfile(saved_nnue)) else (weights[0] if weights else "")

    p = argparse.ArgumentParser(description="Interactive Lichess Bot runner for WellEngine 4.3")
    p.add_argument("--token", default=os.environ.get("LICHESS_TOKEN") or saved.get("token"), help="Lichess BOT API token (or env LICHESS_TOKEN)")
    p.add_argument("--engine", default=default_engine, help="Path to WellEngine binary")
    p.add_argument("--nnue", default=default_nnue, help="Path to NNUE weights file")
    p.add_argument("--threads", type=int, default=int(saved.get("threads", 2)), help="UCI Threads (1-16)")
    p.add_argument("--hash", type=int, default=int(saved.get("hash", 128)), help="UCI Hash in MB (1-1024)")
    p.add_argument("--tal-aggression", type=int, default=int(saved.get("tal_aggression", 100)), help="TalAggression (50-250)")
    p.add_argument("--no-tal", action="store_true", default=bool(saved.get("no_tal", True)), help="Disable TalOverlay (default: off for max Elo)")
    p.add_argument("--contempt", type=int, default=int(saved.get("contempt", 0)), help="UCI Contempt (-200..200)")
    p.add_argument("--no-book", action="store_true", default=bool(saved.get("no_book", False)), help="Disable OwnBook")
    p.add_argument("--move-overhead", type=float, default=float(saved.get("move_overhead", 0.35)), help="Seconds reserved for network latency")
    p.add_argument("--max-games", type=int, default=int(saved.get("max_games", 2)), help="Max concurrent games")
    p.add_argument("--mode", choices=["both", "casual", "rated"], default=saved.get("mode", "both"), help="Challenge mode to accept")
    p.add_argument("--allow-correspondence", action="store_true", default=bool(saved.get("allow_correspondence", False)), help="Accept correspondence games")
    p.add_argument("--setup", "--reset", action="store_true", help="Force re-run setup wizard and overwrite saved config")
    p.add_argument("--no-interactive", action="store_true", help="Skip interactive setup & console")
    return p.parse_args()


def print_summary(args: argparse.Namespace) -> None:
    tal_str = "OFF" if args.no_tal else f"ON ({args.tal_aggression})"
    nnue_str = os.path.basename(args.nnue) if args.nnue else "HCE only"
    tok_preview = f"{args.token[:7]}...{args.token[-4:]}" if args.token and len(args.token) > 12 else ("SET" if args.token else "MISSING")
    print("=" * 56)
    print("  WellEngine 4.3 — Lichess Bot")
    print("=" * 56)
    print(f"  Token  : {tok_preview} (tersimpan di ~/.wellengine_bot.json)")
    print(f"  Engine : {args.engine}")
    print(f"  NNUE   : {nnue_str}")
    print(f"  Config : Threads={args.threads}, Hash={args.hash}MB, Tal={tal_str}, Mode={args.mode}, MaxGames={args.max_games}")
    print("=" * 56)


def interactive_setup(args: argparse.Namespace) -> argparse.Namespace:
    # Fast start if already configured and user didn't pass --setup
    has_valid_engine = bool(args.engine and os.path.isfile(args.engine))
    if args.token and has_valid_engine and not args.setup:
        print_summary(args)
        ans = prompt_str("Tekan Enter untuk langsung jalan, atau ketik 'e' untuk edit", "").lower()
        if ans not in ("e", "edit", "u", "ubah", "s", "setup"):
            return args

    print("=" * 56)
    print("  WellEngine 4.3 — Interactive Lichess Bot Setup")
    print("=" * 56)

    if not args.token or args.setup:
        keep_msg = " (kosongkan untuk pakai token tersimpan)" if args.token else ""
        while True:
            entered = getpass.getpass(f"Lichess BOT API Token{keep_msg} (hidden): ").strip()
            if entered:
                args.token = entered
                break
            if args.token:
                break
            print("  Token tidak boleh kosong. Buat di https://lichess.org/account/oauth/token")
    else:
        print("Token terdeteksi & siap dipakai (tidak perlu input ulang).")

    engines = find_all_engines()
    if engines:
        print("\nPilih binary engine:")
        for idx, path in enumerate(engines, 1):
            print(f"  {idx}) {path}")
        print(f"  {len(engines) + 1}) Input path manual")
        default_idx = engines.index(args.engine) + 1 if args.engine in engines else 1
        choice = prompt_int("Nomor pilihan", default_idx, 1, len(engines) + 1)
        if choice == len(engines) + 1:
            args.engine = prompt_str("Path binary engine", args.engine)
        else:
            args.engine = engines[choice - 1]
    else:
        print("\n[WARN] Binary engine tidak ditemukan otomatis di folder saat ini.")
        args.engine = prompt_str("Path binary engine", args.engine)

    weights = list_nnue_weights()
    if weights:
        print("\nPilih file NNUE weights:")
        for idx, path in enumerate(weights, 1):
            print(f"  {idx}) {os.path.basename(path)}  ({path})")
        print(f"  {len(weights) + 1}) Tanpa NNUE (HCE only)")
        default_w = weights.index(args.nnue) + 1 if args.nnue in weights else 1
        choice = prompt_int("Nomor pilihan", default_w, 1, len(weights) + 1)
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
    m_def = {"both": 1, "casual": 2, "rated": 3}.get(args.mode, 1)
    m_choice = prompt_int("Pilih mode", m_def, 1, 3)
    args.mode = {1: "both", 2: "casual", 3: "rated"}[m_choice]
    args.allow_correspondence = prompt_bool("Terima game correspondence?", args.allow_correspondence)

    save_config(args)
    print(f"\n[SAVED] Pengaturan & token disimpan ke {CONFIG_PATH} (tidak akan ditanya lagi).\n")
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
    engine_path = ensure_executable(args.engine)
    engine = chess.engine.SimpleEngine.popen_uci(engine_path)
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


def make_session(token: str) -> requests.Session:
    s = requests.Session()
    s.headers.update({"Authorization": f"Bearer {token}"})
    return s


def start_game(game_id: str, bstate: BotState, source: str = "event") -> None:
    if not game_id:
        return
    with bstate.lock:
        if game_id in bstate.active_games:
            return
        bstate.active_games.add(game_id)
    print(f"[GAME {game_id}] Terdeteksi ({source}), memulai engine...", flush=True)
    t = threading.Thread(
        target=play_game,
        args=(game_id, bstate),
        daemon=True,
    )
    t.start()


def check_ongoing_games(session: requests.Session, bstate: BotState) -> int:
    """Poll GET /api/account/playing so pre-existing or missed games are always detected."""
    try:
        r = session.get(f"{LICHESS_API}/api/account/playing", timeout=(10, 20))
        if r.status_code != 200:
            print(f"[POLL] /api/account/playing status {r.status_code}: {r.text[:120]}", flush=True)
            return 0
        now_playing = r.json().get("nowPlaying", [])
        for g in now_playing:
            gid = g.get("gameId") or g.get("fullId", "")[:8]
            if gid:
                start_game(gid, bstate, source="nowPlaying")
        return len(now_playing)
    except requests.RequestException as exc:
        print(f"[NET] Gagal cek game aktif: {exc}", flush=True)
        return 0


def ongoing_poller(token: str, bstate: BotState) -> None:
    poller_session = make_session(token)
    while not bstate.stop_event.wait(10.0):
        check_ongoing_games(poller_session, bstate)


def play_game(game_id: str, bstate: BotState):
    args = bstate.args
    game_session = make_session(args.token)
    engine: Optional[chess.engine.SimpleEngine] = None
    url = f"{LICHESS_API}/api/bot/game/stream/{game_id}"
    print(f"[GAME {game_id}] Connecting to stream...", flush=True)

    try:
        engine = open_engine(args)
        is_white: Optional[bool] = None
        initial_board = chess.Board()
        board = initial_board.copy()
        game_over = False

        while not bstate.stop_event.is_set() and not game_over:
            try:
                with game_session.get(url, stream=True, timeout=(15, 90)) as resp:
                    if resp.status_code in (401, 403, 404):
                        print(f"[GAME {game_id}] HTTP {resp.status_code}: {resp.text[:160]}", flush=True)
                        break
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
                            black_id = (event.get("black") or {}).get("id", "")
                            if white_id and white_id.lower() == bstate.bot_id.lower():
                                is_white = True
                            elif black_id and black_id.lower() == bstate.bot_id.lower():
                                is_white = False
                            else:
                                is_white = ((event.get("white") or {}).get("name", "").lower() == bstate.bot_name.lower())
                            state = event.get("state", {})
                            init_fen = event.get("initialFen", "startpos")
                            initial_board = chess.Board() if init_fen == "startpos" else chess.Board(init_fen)
                            board = initial_board.copy()
                            print(f"[GAME {game_id}] Started as {'WHITE' if is_white else 'BLACK'} (status={state.get('status')})", flush=True)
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
                            game_over = True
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
                                r = game_session.post(mv_url, timeout=(10, 15))
                                if r.status_code != 200:
                                    print(f"[GAME {game_id}] Move {move_uci} error {r.status_code}: {r.text}", flush=True)
                                else:
                                    print(f"[GAME {game_id}] Played {move_uci} ({limit.time:.2f}s)", flush=True)
            except requests.RequestException as exc:
                if bstate.stop_event.is_set() or game_over:
                    break
                print(f"[GAME {game_id}] Koneksi terputus ({exc}). Reconnect dalam 5s...", flush=True)
                bstate.stop_event.wait(5.0)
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
        "  status              - Lihat status bot, skor, dan game aktif\n"
        "  challenge           - Kirim tantangan ke user/bot Lichess lain\n"
        "  pause / resume      - Jeda / lanjutkan menerima tantangan baru\n"
        "  tal <50-250|on|off> - Ubah Mikhail Tal overlay untuk game baru\n"
        "  help                - Tampilkan daftar perintah\n"
        "  quit                - Hentikan bot dengan rapi\n",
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
                save_config(bstate.args)
                print("TalOverlay dimatikan (dan disimpan).", flush=True)
            elif parts[1].lower() == "on":
                bstate.args.no_tal = False
                save_config(bstate.args)
                print(f"TalOverlay diaktifkan ({bstate.args.tal_aggression}).", flush=True)
            else:
                try:
                    val = max(50, min(250, int(parts[1])))
                    bstate.args.no_tal = False
                    bstate.args.tal_aggression = val
                    save_config(bstate.args)
                    print(f"TalAggression diubah ke {val} (dan disimpan).", flush=True)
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

    args.engine = ensure_executable(args.engine)
    if not os.path.isfile(args.engine):
        print(f"ERROR: Binary engine tidak ditemukan: {args.engine}", file=sys.stderr)
        print(f"Folder yang dicek: {get_search_dirs()}", file=sys.stderr)
        print("Pastikan 'wellengine-android-arm64-v8a' (atau 'wellengine') ada di folder yang sama dengan lichess_bot.py.", file=sys.stderr)
        return 1

    # Save valid token/engine immediately so future runs don't re-prompt
    if not args.no_interactive:
        save_config(args)

    # Quick engine self-test before connecting to Lichess
    try:
        test_eng = open_engine(args)
        test_eng.quit()
    except Exception as exc:
        print(f"ERROR: Gagal menjalankan engine '{args.engine}': {exc}", file=sys.stderr)
        print("Di Termux Android, pastikan file diekstrak ke dalam folder home (~), bukan /sdcard/.", file=sys.stderr)
        return 1

    session = make_session(args.token)

    acct = None
    while True:
        try:
            acct = session.get(f"{LICHESS_API}/api/account", timeout=(10, 20))
            break
        except requests.RequestException as exc:
            print(f"[NET] Tidak bisa terhubung ke lichess.org ({exc.__class__.__name__}). Cek koneksi internet / DNS Termux. Coba lagi dalam 5s...", flush=True)
            try:
                time.sleep(5)
            except KeyboardInterrupt:
                print("\nDibatalkan.", flush=True)
                return 0

    if acct.status_code != 200:
        print(f"ERROR: Auth failed ({acct.status_code}): {acct.text}", file=sys.stderr)
        print("Jalankan ulang dengan --setup untuk mengganti token.", file=sys.stderr)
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

    # Immediately catch any ongoing games that started before the bot connected
    found_now = check_ongoing_games(session, bstate)
    if found_now:
        print(f"[INIT] Ditemukan {found_now} game aktif di akun.", flush=True)

    poller_thread = threading.Thread(target=ongoing_poller, args=(args.token, bstate), daemon=True)
    poller_thread.start()

    if not args.no_interactive and sys.stdin.isatty():
        console_thread = threading.Thread(target=interactive_console, args=(session, bstate), daemon=True)
        console_thread.start()

    print("Listening for Lichess challenges and games... (Ctrl+C to stop)", flush=True)
    while not bstate.stop_event.is_set():
        try:
            check_ongoing_games(session, bstate)
            with session.get(f"{LICHESS_API}/api/stream/event", stream=True, timeout=(15, 90)) as resp:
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
                            session.post(f"{LICHESS_API}/api/challenge/{cid}/accept", timeout=(10, 15))
                            print(f"[CHALLENGE] Accepted {cid} from {challenger}", flush=True)
                        else:
                            session.post(
                                f"{LICHESS_API}/api/challenge/{cid}/decline",
                                json={"reason": reason},
                                timeout=(10, 15),
                            )
                            print(f"[CHALLENGE] Declined {cid} from {challenger} ({reason})", flush=True)

                    elif etype == "gameStart":
                        game_id = (event.get("game") or {}).get("id", "")
                        start_game(game_id, bstate, source="event")
        except KeyboardInterrupt:
            print("\nStopping Lichess bot.", flush=True)
            bstate.stop_event.set()
            break
        except Exception as exc:
            if bstate.stop_event.is_set():
                break
            print(f"[STREAM] Reconnecting in 5s after error: {exc}", flush=True)
            bstate.stop_event.wait(5.0)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
