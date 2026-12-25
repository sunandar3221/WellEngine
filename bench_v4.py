#!/usr/bin/env python3
import chess
import chess.engine
import chess.pgn
import datetime

def play_game(e1_path, e1_cfg, e2_path, e2_cfg, e1_is_white, t1=0.25, t2=0.15, max_plies=220):
    e1 = chess.engine.SimpleEngine.popen_uci(e1_path)
    e2 = chess.engine.SimpleEngine.popen_uci(e2_path)
    if e1_cfg: e1.configure(e1_cfg)
    if e2_cfg: e2.configure(e2_cfg)

    board = chess.Board()
    game = chess.pgn.Game()
    game.headers["Date"] = datetime.date.today().strftime("%Y.%m.%d")
    game.headers["White"] = "Engine1" if e1_is_white else "Engine2"
    game.headers["Black"] = "Engine2" if e1_is_white else "Engine1"
    node = game

    while not board.is_game_over(claim_draw=True) and board.ply() < max_plies:
        if (board.turn == chess.WHITE) == e1_is_white:
            res = e1.play(board, chess.engine.Limit(time=t1))
        else:
            res = e2.play(board, chess.engine.Limit(time=t2))
        if res.move is None:
            break
        board.push(res.move)
        node = node.add_variation(res.move)

    e1.quit()
    e2.quit()

    r = board.result(claim_draw=True)
    if r == "*": r = "1/2-1/2"
    game.headers["Result"] = r
    outcome = board.outcome(claim_draw=True)
    term = outcome.termination.name if outcome else "MAX_PLIES"

    if r == "1/2-1/2": wres = "DRAW"
    elif (r == "1-0" and e1_is_white) or (r == "0-1" and not e1_is_white): wres = "WIN"
    else: wres = "LOSS"
    return wres, r, term, board.ply(), game

def run_series(title, e1_path, e1_cfg, e2_path, e2_cfg, games=4, t1=0.25, t2=0.15, pgn_out=None):
    print(f"=== {title} ===", flush=True)
    w = d = l = 0
    pgns = []
    for i in range(games):
        is_white = (i % 2 == 0)
        wres, r, term, plies, g = play_game(e1_path, e1_cfg, e2_path, e2_cfg, is_white, t1, t2)
        if wres == "WIN": w += 1
        elif wres == "DRAW": d += 1
        else: l += 1
        print(f"  Game {i+1:2d} (E1={'W' if is_white else 'B'}): {wres:4s} [{r}] ({term}, {plies} plies)", flush=True)
        pgns.append(str(g))
    print(f"Summary: +{w} ={d} -{l}", flush=True)
    if pgn_out:
        with open(pgn_out, "w") as f:
            f.write("\n\n".join(pgns) + "\n")
    return w, d, l

if __name__ == "__main__":
    v4 = "/home/antigravity/WellEngine/wellengine"
    v3 = "/home/antigravity/WellEngine/wellengine_v3"
    sf = "/usr/games/stockfish"

    # 1. WellEngine 4.0 (4T) vs WellEngine 3.0 (4T) - equal conditions!
    run_series("WellEngine 4.0 (4T) vs WellEngine 3.0 (4T)",
               v4, {"Hash": 128, "Threads": 4, "UseNNUE": False, "TalAggression": 135},
               v3, {"Hash": 128, "Threads": 4, "UseNNUE": False, "TalAggression": 135},
               games=4, t1=0.2, t2=0.2)

    # 2. WellEngine 4.0 (4T) vs Stockfish 16 Elo 2850, 3000, 3100
    for elo in [2850, 3000, 3100]:
        run_series(f"WellEngine 4.0 (4T) vs Stockfish 16 (Elo {elo})",
                   v4, {"Hash": 128, "Threads": 4, "UseNNUE": False, "TalAggression": 135},
                   sf, {"Threads": 1, "Hash": 64, "UCI_LimitStrength": True, "UCI_Elo": elo},
                   games=6, t1=0.25, t2=0.15, pgn_out=f"games_v4_sf{elo}.pgn")

    # 3. WellEngine 4.0 (4T) vs Stockfish 16 FULL STRENGTH
    run_series("WellEngine 4.0 (4T) vs Stockfish 16 (FULL STRENGTH)",
               v4, {"Hash": 128, "Threads": 4, "UseNNUE": False, "TalAggression": 135},
               sf, {"Threads": 1, "Hash": 64},
               games=2, t1=0.35, t2=0.1, pgn_out="games_v4_full.pgn")
