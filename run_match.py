#!/usr/bin/env python3
import argparse
import chess
import chess.engine
import chess.pgn
import datetime
import sys

def play_game(well_path, sf_path, well_is_white, well_time=0.25, sf_time=0.25,
              sf_elo=None, sf_depth=None, tal_aggression=135, contempt=20, max_plies=200):
    well = chess.engine.SimpleEngine.popen_uci(well_path)
    sf = chess.engine.SimpleEngine.popen_uci(sf_path)

    well.configure({"Hash": 64, "TalAggression": tal_aggression, "Contempt": contempt})
    sf_cfg = {"Threads": 1, "Hash": 64}
    if sf_elo is not None:
        sf_cfg["UCI_LimitStrength"] = True
        sf_cfg["UCI_Elo"] = sf_elo
    sf.configure(sf_cfg)

    board = chess.Board()
    game = chess.pgn.Game()
    game.headers["Date"] = datetime.date.today().strftime("%Y.%m.%d")
    game.headers["White"] = "WellEngine 1.0 (Tal)" if well_is_white else f"Stockfish 16{f' ({sf_elo})' if sf_elo else ' (Full)'}"
    game.headers["Black"] = f"Stockfish 16{f' ({sf_elo})' if sf_elo else ' (Full)'}" if well_is_white else "WellEngine 1.0 (Tal)"
    node = game

    while not board.is_game_over(claim_draw=True) and board.ply() < max_plies:
        is_well_turn = (board.turn == chess.WHITE) == well_is_white
        if is_well_turn:
            result = well.play(board, chess.engine.Limit(time=well_time))
        else:
            if sf_depth is not None:
                result = sf.play(board, chess.engine.Limit(depth=sf_depth))
            else:
                result = sf.play(board, chess.engine.Limit(time=sf_time))
        if result.move is None:
            break
        board.push(result.move)
        node = node.add_variation(result.move)

    well.quit()
    sf.quit()

    res = board.result(claim_draw=True)
    if res == "*":
        res = "1/2-1/2"
    game.headers["Result"] = res
    outcome = board.outcome(claim_draw=True)
    term = outcome.termination.name if outcome else "MAX_PLIES"

    # Perspective of WellEngine
    if res == "1/2-1/2":
        well_res = "DRAW"
    elif (res == "1-0" and well_is_white) or (res == "0-1" and not well_is_white):
        well_res = "WIN"
    else:
        well_res = "LOSS"

    return well_res, res, term, board.ply(), game

def main():
    p = argparse.ArgumentParser()
    p.add_argument("--well", default="/home/antigravity/WellEngine/wellengine")
    p.add_argument("--sf", default="/usr/games/stockfish")
    p.add_argument("--games", type=int, default=4)
    p.add_argument("--well-time", type=float, default=0.2)
    p.add_argument("--sf-time", type=float, default=0.1)
    p.add_argument("--sf-elo", type=int, default=None)
    p.add_argument("--sf-depth", type=int, default=None)
    p.add_argument("--tal", type=int, default=135)
    p.add_argument("--pgn-out", default=None)
    args = p.parse_args()

    wins = draws = losses = 0
    pgns = []
    label = f"Elo {args.sf_elo}" if args.sf_elo else (f"Depth {args.sf_depth}" if args.sf_depth else "FULL STRENGTH")
    print(f"=== WellEngine (Tal={args.tal}, {args.well_time}s/move) vs Stockfish 16 ({label}) ===", flush=True)
    for i in range(args.games):
        well_is_white = (i % 2 == 0)
        color_str = "WHITE" if well_is_white else "BLACK"
        wres, res, term, plies, game = play_game(
            args.well, args.sf, well_is_white,
            well_time=args.well_time, sf_time=args.sf_time,
            sf_elo=args.sf_elo, sf_depth=args.sf_depth,
            tal_aggression=args.tal
        )
        if wres == "WIN": wins += 1
        elif wres == "DRAW": draws += 1
        else: losses += 1
        print(f"  Game {i+1:2d} (Well={color_str:5s}): {wres:4s} [{res}] ({term}, {plies} plies)", flush=True)
        pgns.append(str(game))

    print(f"Summary vs Stockfish 16 ({label}): +{wins} ={draws} -{losses}", flush=True)
    if args.pgn_out:
        with open(args.pgn_out, "w") as f:
            f.write("\n\n".join(pgns) + "\n")

if __name__ == "__main__":
    main()
