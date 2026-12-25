#!/usr/bin/env python3
import chess
import chess.engine
import chess.pgn
import datetime

def play_game(e1_path, e1_cfg, e2_path, e2_cfg, e1_is_white, t1=0.4, t2=0.4, max_plies=220):
    e1 = chess.engine.SimpleEngine.popen_uci(e1_path)
    e2 = chess.engine.SimpleEngine.popen_uci(e2_path)
    e1.configure(e1_cfg)
    e2.configure(e2_cfg)

    board = chess.Board()
    game = chess.pgn.Game()
    game.headers["Date"] = datetime.date.today().strftime("%Y.%m.%d")
    game.headers["White"] = "NNUE_v3" if e1_is_white else "Opponent"
    game.headers["Black"] = "Opponent" if e1_is_white else "NNUE_v3"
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

def run_series(title, e1_path, e1_cfg, e2_path, e2_cfg, games=4, t1=0.4, t2=0.4, pgn_out=None):
    print(f"=== {title} ===", flush=True)
    w = d = l = 0
    f = open(pgn_out, "w") if pgn_out else None
    for i in range(games):
        is_white = (i % 2 == 0)
        wres, r, term, plies, g = play_game(e1_path, e1_cfg, e2_path, e2_cfg, is_white, t1, t2)
        if wres == "WIN": w += 1
        elif wres == "DRAW": d += 1
        else: l += 1
        print(f"  Game {i+1:2d} (NNUE={'W' if is_white else 'B'}): {wres:4s} [{r}] ({term}, {plies} plies)", flush=True)
        if f:
            f.write(str(g) + "\n\n")
            f.flush()
    if f: f.close()
    print(f"Summary: +{w} ={d} -{l}", flush=True)

if __name__ == "__main__":
    w = "/home/antigravity/WellEngine/wellengine"
    sf = "/usr/games/stockfish"

    # 1. NNUE v3 (256x2 AVX2) vs HCE (equal time, 4T, no book)
    run_series("WellEngine NNUE v3 (256x2, 4T) vs HCE (4T) [Equal Time]",
               w, {"Hash": 256, "Threads": 4, "UseNNUE": True, "NNUEWeight": 100, "OwnBook": False},
               w, {"Hash": 256, "Threads": 4, "UseNNUE": False, "OwnBook": False},
               games=4, t1=0.35, t2=0.35, pgn_out="games_nnuev3_vs_hce.pgn")

    # 2. NNUE v3 vs Stockfish 16 Elo 2850 & 3000
    for elo in [2850, 3000]:
        run_series(f"WellEngine NNUE v3 (256x2, 4T, Book, 0.8s) vs Stockfish 16 (Elo {elo})",
                   w, {"Hash": 256, "Threads": 4, "UseNNUE": True, "NNUEWeight": 100, "OwnBook": True, "Contempt": 0},
                   sf, {"Threads": 1, "Hash": 64, "UCI_LimitStrength": True, "UCI_Elo": elo},
                   games=4, t1=0.8, t2=0.15, pgn_out=f"games_nnuev3_sf{elo}.pgn")
