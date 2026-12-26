#include "uci.h"
#include "position.h"
#include "movegen.h"
#include "search.h"
#include "eval.h"
#include "nnue.h"
#include "book.h"
#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <random>
#include <chrono>

namespace well {

namespace uci {

static uint64_t perft(Position& pos, int depth) {
    if (depth == 0) return 1;
    MoveList list;
    movegen::generate_all(pos, list);
    if (depth == 1) {
        uint64_t count = 0;
        UndoInfo u;
        for (Move m : list) {
            if (pos.make_move(m, u)) {
                ++count;
                pos.unmake_move(m, u);
            }
        }
        return count;
    }
    uint64_t nodes = 0;
    UndoInfo u;
    for (Move m : list) {
        if (!pos.make_move(m, u)) continue;
        nodes += perft(pos, depth - 1);
        pos.unmake_move(m, u);
    }
    return nodes;
}

static void run_datagen(int num_games, int depth, const std::string& out_path) {
    std::ofstream ofs(out_path, std::ios::app);
    if (!ofs) {
        std::cerr << "Failed to open output file: " << out_path << "\n";
        return;
    }

    std::random_device rd;
    uint64_t seed = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd())
                  ^ static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count())
                  ^ reinterpret_cast<uintptr_t>(&ofs);
    std::mt19937_64 rng(seed);

    Searcher searcher(16);
    searcher.set_nnue_weight(100); // Pure NNUE speed (no double-eval with HCE!)
    searcher.set_contempt(0);

    uint64_t total_fens = 0;
    int w_wins = 0, b_wins = 0, draws = 0;
    int skipped_openings = 0;

    auto t0 = std::chrono::steady_clock::now();

    for (int g = 0; g < num_games; ++g) {
        Position pos;
        UndoInfo u;

        // Opening diversity + quality filter: reject positions already lost (> 350 cp)
        bool good_opening = false;
        for (int attempt = 0; attempt < 12; ++attempt) {
            pos.set_startpos();
            bool use_book_start = (rng() % 2 == 0);
            int target_plies = 6 + static_cast<int>(rng() % 5);
            for (int p = 0; p < target_plies; ++p) {
                Move m = MOVE_NONE;
                if (use_book_start && p < 8) {
                    m = book::probe(pos);
                }
                if (m == MOVE_NONE) {
                    MoveList legal;
                    movegen::generate_legal(pos, legal);
                    if (legal.count == 0) break;
                    m = legal.moves[rng() % legal.count];
                }
                pos.make_move(m, u);
            }
            if (!pos.in_check() && !pos.is_draw()) {
                SearchLimits check_lim;
                check_lim.depth = 3;
                SearchResult chk = searcher.search(pos, check_lim, false);
                if (chk.best_move != MOVE_NONE && std::abs(chk.score) <= 350) {
                    good_opening = true;
                    break;
                }
            }
            ++skipped_openings;
        }
        if (!good_opening) {
            pos.set_startpos();
        }

        searcher.clear_tt();

        struct Sample {
            std::string fen;
            int white_cp;
        };
        std::vector<Sample> samples;
        samples.reserve(128);

        double result = 0.5;
        int adj_win = 0, adj_loss = 0, adj_draw = 0;

        for (int ply = 0; ply < 180; ++ply) {
            if (pos.is_draw()) {
                result = 0.5;
                break;
            }
            MoveList legal;
            movegen::generate_legal(pos, legal);
            if (legal.count == 0) {
                if (pos.in_check()) result = (pos.side_to_move() == WHITE) ? 0.0 : 1.0;
                else result = 0.5;
                break;
            }

            SearchLimits lim;
            lim.depth = depth;
            SearchResult res = searcher.search(pos, lim, false);
            if (res.best_move == MOVE_NONE) break;

            int white_cp = (pos.side_to_move() == WHITE) ? res.score : -res.score;

            // Strict quality filter: quiet position, no check/capture/promo, non-extreme score
            if (!pos.in_check() && !move_is_capture(res.best_move) &&
                move_promo(res.best_move) == NO_PIECE_TYPE &&
                std::abs(res.score) < SCORE_MATE_IN_MAX &&
                std::abs(white_cp) <= 1400) {
                samples.push_back({pos.get_fen(), white_cp});
            }

            // Win/Loss adjudication (saves wasted tail plies, cleaner WDL labels)
            if (white_cp >= 700) { ++adj_win; adj_loss = 0; adj_draw = 0; }
            else if (white_cp <= -700) { ++adj_loss; adj_win = 0; adj_draw = 0; }
            else if (ply >= 56 && std::abs(white_cp) <= 12) { ++adj_draw; adj_win = 0; adj_loss = 0; }
            else { adj_win = 0; adj_loss = 0; adj_draw = 0; }

            if (adj_win >= 4) { result = 1.0; break; }
            if (adj_loss >= 4) { result = 0.0; break; }
            if (adj_draw >= 8) { result = 0.5; break; }

            pos.make_move(res.best_move, u);
        }

        if (result == 1.0) ++w_wins;
        else if (result == 0.0) ++b_wins;
        else ++draws;

        for (const auto& s : samples) {
            ofs << s.fen << "|" << s.white_cp << "|" << result << "\n";
        }
        total_fens += samples.size();

        if ((g + 1) % 50 == 0 || g + 1 == num_games) {
            auto t1 = std::chrono::steady_clock::now();
            double secs = std::max(0.001, std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count() / 1000.0);
            std::cout << "[datagen] game " << (g + 1) << "/" << num_games
                      << " | samples=" << total_fens
                      << " | pos/s=" << static_cast<int>(total_fens / secs)
                      << " | W/D/L=" << w_wins << "/" << draws << "/" << b_wins
                      << " | skipped_open=" << skipped_openings
                      << " | " << secs << "s" << std::endl;
        }
    }
}

static void handle_position(Position& pos, std::istringstream& iss) {
    std::string token;
    iss >> token;
    if (token == "startpos") {
        pos.set_startpos();
        iss >> token;
    } else if (token == "fen") {
        std::string fen;
        while (iss >> token && token != "moves") {
            if (!fen.empty()) fen += ' ';
            fen += token;
        }
        pos.set_fen(fen);
    }
    if (token == "moves") {
        std::string move_str;
        UndoInfo u;
        while (iss >> move_str) {
            Move m = movegen::parse_uci(pos, move_str);
            if (m != MOVE_NONE) pos.make_move(m, u);
        }
    }
}

static bool own_book = true;

static void handle_go(Position& pos, Searcher& searcher, std::istringstream& iss) {
    SearchLimits limits;
    std::string token;
    while (iss >> token) {
        if (token == "depth") iss >> limits.depth;
        else if (token == "nodes") iss >> limits.nodes;
        else if (token == "movetime") iss >> limits.movetime_ms;
        else if (token == "wtime") iss >> limits.time_ms[WHITE];
        else if (token == "btime") iss >> limits.time_ms[BLACK];
        else if (token == "winc") iss >> limits.inc_ms[WHITE];
        else if (token == "binc") iss >> limits.inc_ms[BLACK];
        else if (token == "movestogo") iss >> limits.movestogo;
        else if (token == "infinite") limits.infinite = true;
        else if (token == "perft") {
            int d = 1;
            iss >> d;
            auto t0 = std::chrono::steady_clock::now();
            uint64_t total = 0;
            MoveList legal;
            movegen::generate_legal(pos, legal);
            UndoInfo u;
            for (Move m : legal) {
                pos.make_move(m, u);
                uint64_t cnt = perft(pos, d - 1);
                pos.unmake_move(m, u);
                total += cnt;
                std::cout << move_to_uci(m) << ": " << cnt << "\n";
            }
            auto t1 = std::chrono::steady_clock::now();
            int64_t ms = std::max<int64_t>(1, std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());
            std::cout << "Nodes searched: " << total << " (" << (total * 1000ULL / ms) << " nps)\n" << std::flush;
            return;
        }
    }

    if (own_book && !limits.infinite && pos.fullmove_number() <= 14) {
        Move bm = book::probe(pos);
        if (bm != MOVE_NONE) {
            std::cout << "info string book move " << move_to_uci(bm) << "\n";
            std::cout << "bestmove " << move_to_uci(bm) << std::endl;
            return;
        }
    }

    SearchResult res = searcher.search(pos, limits, true);
    std::cout << "bestmove " << move_to_uci(res.best_move) << std::endl;
}

static void handle_setoption(Searcher& searcher, std::istringstream& iss) {
    std::string token, name, value;
    iss >> token; // "name"
    while (iss >> token && token != "value") {
        if (!name.empty()) name += ' ';
        name += token;
    }
    while (iss >> token) {
        if (!value.empty()) value += ' ';
        value += token;
    }
    if (name == "Hash") {
        int mb = std::max(1, std::min(1024, std::stoi(value)));
        searcher.set_tt_size(static_cast<size_t>(mb));
    } else if (name == "Threads") {
        int t = std::max(1, std::min(16, std::stoi(value)));
        searcher.set_threads(t);
    } else if (name == "TalAggression") {
        eval::tal_aggression = std::max(50, std::min(250, std::stoi(value)));
    } else if (name == "TalOverlay") {
        eval::tal_overlay_enabled = (value == "true" || value == "1");
    } else if (name == "Contempt") {
        searcher.set_contempt(std::max(-200, std::min(200, std::stoi(value))));
    } else if (name == "OwnBook") {
        own_book = (value == "true" || value == "1");
    } else if (name == "UseNNUE") {
        nnue::enabled = (value == "true" || value == "1") && nnue::loaded;
    } else if (name == "NNUEWeight") {
        searcher.set_nnue_weight(std::stoi(value));
    } else if (name == "NNUEFile") {
        if (nnue::load(value)) {
            std::cout << "info string Loaded NNUE: " << value << std::endl;
        } else {
            std::cout << "info string Failed to load NNUE: " << value << std::endl;
        }
    }
}

void loop() {
    Position pos;
    pos.set_startpos();
    Searcher searcher(128);
    // Enable pure NNUE by default for maximum Elo (TalOverlay remains toggleable via UCI)
    nnue::enabled = nnue::loaded;
    eval::tal_overlay_enabled = false;
    eval::tal_aggression = 100;
    searcher.set_contempt(0);
    searcher.set_nnue_weight(100);

    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream iss(line);
        std::string cmd;
        if (!(iss >> cmd)) continue;

        if (cmd == "uci") {
            std::cout << "id name WellEngine 5.0 (WENNUE03 + WENNUE02)\n";
            std::cout << "id author Original From-Scratch Engine\n";
            std::cout << "option name Hash type spin default 128 min 1 max 1024\n";
            std::cout << "option name Threads type spin default 1 min 1 max 16\n";
            std::cout << "option name TalAggression type spin default 100 min 50 max 250\n";
            std::cout << "option name TalOverlay type check default false\n";
            std::cout << "option name Contempt type spin default 0 min -200 max 200\n";
            std::cout << "option name OwnBook type check default true\n";
            std::cout << "option name UseNNUE type check default " << (nnue::loaded ? "true" : "false") << "\n";
            std::cout << "option name NNUEWeight type spin default 100 min 0 max 100\n";
            std::cout << "option name NNUEFile type string default wellengine_pretrain_18m.nnue\n";
            std::cout << "uciok\n" << std::flush;
        } else if (cmd == "isready") {
            std::cout << "readyok\n" << std::flush;
        } else if (cmd == "ucinewgame") {
            searcher.clear_tt();
            pos.set_startpos();
        } else if (cmd == "position") {
            handle_position(pos, iss);
        } else if (cmd == "go") {
            handle_go(pos, searcher, iss);
        } else if (cmd == "setoption") {
            handle_setoption(searcher, iss);
        } else if (cmd == "datagen") {
            int games = 100, depth = 5;
            std::string out = "selfplay.txt";
            iss >> games >> depth >> out;
            run_datagen(games, depth, out);
        } else if (cmd == "stop") {
            searcher.stop();
        } else if (cmd == "d") {
            pos.print();
        } else if (cmd == "eval") {
            std::cout << "HCE: " << eval::evaluate(pos) << " cp";
            if (nnue::loaded) std::cout << " | NNUE v" << nnue::version << ": " << nnue::evaluate(pos) << " cp";
            std::cout << "\n" << std::flush;
        } else if (cmd == "quit") {
            break;
        }
    }
}

} // namespace uci

} // namespace well
