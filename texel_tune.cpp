#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <thread>
#include <chrono>
#include "src/types.h"
#include "src/bitboard.h"
#include "src/zobrist.h"
#include "src/position.h"

using namespace well;

// Total linear parameters:
// MG_MAT[5] + EG_MAT[5] = 10
// MG_PST[6][64] + EG_PST[6][64] = 768
// Extras:
//   0: bishop_pair
//   1..4: mobility N, B, R, Q
//   5..10: passed pawn rank 1..6
//   11: isolated pawn
//   12: doubled pawn
//   13: open file
//   14: semi-open file
//   15: rook on 7th
//   16: outpost
//   17: connected rooks
//   18: rook behind passer
//   19: pawn threat minor
//   20: pawn threat major
//   21: space
// Total extras = 22 * 2 (mg, eg) = 44
// Plus tempo (1)
static constexpr int OFF_MG_MAT = 0;
static constexpr int OFF_EG_MAT = 5;
static constexpr int OFF_MG_PST = 10;
static constexpr int OFF_EG_PST = 10 + 384;
static constexpr int OFF_MG_EXT = 10 + 768;
static constexpr int OFF_EG_EXT = 10 + 768 + 22;
static constexpr int IDX_TEMPO  = 10 + 768 + 44;
static constexpr int NUM_PARAMS = IDX_TEMPO + 1;

static constexpr int EXT_BISHOP_PAIR = 0;
static constexpr int EXT_MOB_N = 1;
static constexpr int EXT_MOB_B = 2;
static constexpr int EXT_MOB_R = 3;
static constexpr int EXT_MOB_Q = 4;
static constexpr int EXT_PASSED_1 = 5; // ..10
static constexpr int EXT_ISO = 11;
static constexpr int EXT_DOUBLED = 12;
static constexpr int EXT_OPEN = 13;
static constexpr int EXT_SEMI = 14;
static constexpr int EXT_R7 = 15;
static constexpr int EXT_OUTPOST = 16;
static constexpr int EXT_CONN_R = 17;
static constexpr int EXT_R_BEHIND = 18;
static constexpr int EXT_PT_MIN = 19;
static constexpr int EXT_PT_MAJ = 20;
static constexpr int EXT_SPACE = 21;

struct Term {
    uint16_t idx;
    int16_t coeff; // White - Black
};

struct Entry {
    std::vector<Term> terms;
    float phase_mg; // clamped_phase / 24.0
    float phase_eg; // 1 - phase_mg
    int8_t stm;     // 0=W, 1=B
    float target;   // White perspective [0..1]
};

static inline int pst_idx(Color c, Square s) {
    return (c == WHITE) ? (s ^ 56) : s;
}

static bool extract_entry(const std::string& line, double lambda, Entry& out) {
    size_t p1 = line.find('|');
    if (p1 == std::string::npos) return false;
    size_t p2 = line.find('|', p1 + 1);
    if (p2 == std::string::npos) return false;

    std::string fen = line.substr(0, p1);
    double white_cp = std::stod(line.substr(p1 + 1, p2 - p1 - 1));
    double wdl = std::stod(line.substr(p2 + 1));

    Position pos;
    if (!pos.set_fen(fen)) return false;

    // Skip extreme tactical outliers
    if (std::abs(white_cp) > 1200) return false;

    double sp = 1.0 / (1.0 + std::exp(-white_cp / 400.0));
    out.target = static_cast<float>(lambda * sp + (1.0 - lambda) * wdl);
    out.stm = (pos.side_to_move() == WHITE) ? 0 : 1;

    static constexpr int PHASE_VAL[PIECE_TYPE_NB] = { 0, 0, 1, 1, 2, 4, 0 };
    static constexpr Bitboard CENTER_FILES = FILE_C_BB | FILE_D_BB | FILE_E_BB | FILE_F_BB;
    static constexpr Bitboard WHITE_SPACE_MASK = CENTER_FILES & (RANK_2_BB | RANK_3_BB | RANK_4_BB);
    static constexpr Bitboard BLACK_SPACE_MASK = CENTER_FILES & (RANK_5_BB | RANK_6_BB | RANK_7_BB);

    int mat_diff[5] = {0};
    int ext_diff[22] = {0};
    int phase = 0;
    out.terms.clear();
    out.terms.reserve(48);

    Bitboard occ = pos.occupied();
    Bitboard pawns[2] = { pos.pieces(WHITE, PAWN), pos.pieces(BLACK, PAWN) };
    Bitboard pawn_att[2] = {
        shift_ne(pawns[WHITE]) | shift_nw(pawns[WHITE]),
        shift_se(pawns[BLACK]) | shift_sw(pawns[BLACK])
    };

    for (int ci = 0; ci < 2; ++ci) {
        Color us = static_cast<Color>(ci);
        Color them = ~us;
        int sgn = (us == WHITE) ? 1 : -1;
        Bitboard our_pawns = pawns[us];
        Bitboard their_pawns = pawns[them];
        Bitboard safe_mob = ~pos.pieces(us) & ~pawn_att[them];
        Bitboard our_rooks = pos.pieces(us, ROOK);

        if (popcount(pos.pieces(us, BISHOP)) >= 2) ext_diff[EXT_BISHOP_PAIR] += sgn;

        Bitboard em = pos.pieces(them, KNIGHT) | pos.pieces(them, BISHOP);
        Bitboard ej = pos.pieces(them, ROOK) | pos.pieces(them, QUEEN);
        ext_diff[EXT_PT_MIN] += sgn * popcount(pawn_att[us] & em);
        ext_diff[EXT_PT_MAJ] += sgn * popcount(pawn_att[us] & ej);

        Bitboard smask = (us == WHITE) ? WHITE_SPACE_MASK : BLACK_SPACE_MASK;
        ext_diff[EXT_SPACE] += sgn * popcount(smask & ~our_pawns & ~pawn_att[them]);

        // Pawns
        Bitboard pb = our_pawns;
        while (pb) {
            Square s = pop_lsb(pb);
            int idx = pst_idx(us, s);
            int r = relative_rank(us, rank_of(s));
            int f = file_of(s);
            mat_diff[0] += sgn;
            out.terms.push_back({static_cast<uint16_t>(idx), static_cast<int16_t>(sgn)});
            if ((bb::passed_pawn_mask[us][s] & their_pawns) == 0 && r >= 1 && r <= 6) {
                ext_diff[EXT_PASSED_1 + (r - 1)] += sgn;
                if (bb::forward_file_mask[them][s] & our_rooks) ext_diff[EXT_R_BEHIND] += sgn;
            }
            if ((bb::isolated_pawn_mask[f] & our_pawns) == 0) ext_diff[EXT_ISO] += sgn;
            if (bb::forward_file_mask[us][s] & our_pawns) ext_diff[EXT_DOUBLED] += sgn;
        }

        // Knights
        Bitboard nb = pos.pieces(us, KNIGHT);
        while (nb) {
            Square s = pop_lsb(nb);
            phase += PHASE_VAL[KNIGHT];
            mat_diff[1] += sgn;
            out.terms.push_back({static_cast<uint16_t>(64 + pst_idx(us, s)), static_cast<int16_t>(sgn)});
            int mob = popcount(bb::knight_attacks[s] & safe_mob) - 4;
            ext_diff[EXT_MOB_N] += sgn * mob;
            int r = relative_rank(us, rank_of(s));
            if (r >= 3 && r <= 5 && (bb::pawn_attacks[them][s] & our_pawns)) {
                if ((bb::passed_pawn_mask[us][s] & bb::isolated_pawn_mask[file_of(s)] & their_pawns) == 0)
                    ext_diff[EXT_OUTPOST] += sgn;
            }
        }

        // Bishops
        Bitboard bb_p = pos.pieces(us, BISHOP);
        while (bb_p) {
            Square s = pop_lsb(bb_p);
            phase += PHASE_VAL[BISHOP];
            mat_diff[2] += sgn;
            out.terms.push_back({static_cast<uint16_t>(128 + pst_idx(us, s)), static_cast<int16_t>(sgn)});
            int mob = popcount(bb::bishop_attacks(s, occ) & safe_mob) - 6;
            ext_diff[EXT_MOB_B] += sgn * mob;
        }

        // Rooks
        Bitboard rb = our_rooks;
        Square rsq[8]; int nr = 0;
        while (rb) {
            Square s = pop_lsb(rb);
            if (nr < 8) rsq[nr++] = s;
            phase += PHASE_VAL[ROOK];
            mat_diff[3] += sgn;
            out.terms.push_back({static_cast<uint16_t>(192 + pst_idx(us, s)), static_cast<int16_t>(sgn)});
            int mob = popcount(bb::rook_attacks(s, occ) & safe_mob) - 7;
            ext_diff[EXT_MOB_R] += sgn * mob;
            int f = file_of(s), r = relative_rank(us, rank_of(s));
            if ((FILE_BB[f] & our_pawns) == 0) {
                if ((FILE_BB[f] & their_pawns) == 0) ext_diff[EXT_OPEN] += sgn;
                else ext_diff[EXT_SEMI] += sgn;
            }
            if (r == 6) ext_diff[EXT_R7] += sgn;
        }
        if (nr >= 2) {
            for (int i = 0; i < nr; ++i)
                for (int j = i + 1; j < nr; ++j)
                    if (bb::rook_attacks(rsq[i], occ) & sq_bb(rsq[j]))
                        ext_diff[EXT_CONN_R] += sgn;
        }

        // Queens
        Bitboard qb = pos.pieces(us, QUEEN);
        while (qb) {
            Square s = pop_lsb(qb);
            phase += PHASE_VAL[QUEEN];
            mat_diff[4] += sgn;
            out.terms.push_back({static_cast<uint16_t>(256 + pst_idx(us, s)), static_cast<int16_t>(sgn)});
            int mob = popcount(bb::queen_attacks(s, occ) & safe_mob) - 14;
            ext_diff[EXT_MOB_Q] += sgn * mob;
        }

        // King
        Square ks = pos.king_sq(us);
        out.terms.push_back({static_cast<uint16_t>(320 + pst_idx(us, ks)), static_cast<int16_t>(sgn)});
    }

    int cp = std::min(phase, 24);
    out.phase_mg = cp / 24.0f;
    out.phase_eg = 1.0f - out.phase_mg;

    // Encode material & extras in separate special indices
    // To keep it super simple: terms with idx < 384 are PSTs; 384..388 are mat; 389..410 are ext.
    for (int i = 0; i < 5; ++i) {
        if (mat_diff[i]) out.terms.push_back({static_cast<uint16_t>(384 + i), static_cast<int16_t>(mat_diff[i])});
    }
    for (int i = 0; i < 22; ++i) {
        if (ext_diff[i]) out.terms.push_back({static_cast<uint16_t>(389 + i), static_cast<int16_t>(ext_diff[i])});
    }
    return true;
}

static void print_arr64(std::ostream& os, const char* name, const double* p) {
    os << "static constexpr int " << name << "[64] = {\n";
    for (int r = 0; r < 8; ++r) {
        os << "    ";
        for (int f = 0; f < 8; ++f) {
            int v = static_cast<int>(std::lround(p[r * 8 + f]));
            os << (v < 0 ? "" : " ");
            os.width(3);
            os << v << (r == 7 && f == 7 ? "" : ", ");
        }
        os << "\n";
    }
    os << "};\n\n";
}

int main(int argc, char** argv) {
    zobrist::init();
    bb::init();

    if (argc < 3) {
        std::cerr << "Usage: " << argv[0] << " <dataset.txt> <out_weights.h> [epochs=80] [lr=0.8] [lambda=0.6]\n";
        return 1;
    }
    std::string data_path = argv[1];
    std::string out_path = argv[2];
    int epochs = (argc > 3) ? std::stoi(argv[3]) : 80;
    double lr = (argc > 4) ? std::stod(argv[4]) : 0.8;
    double lambda = (argc > 5) ? std::stod(argv[5]) : 0.6;
    int n_threads = 4;

    std::vector<Entry> data;
    data.reserve(260000);
    std::ifstream ifs(data_path);
    std::string line;
    while (std::getline(ifs, line)) {
        Entry e;
        if (extract_entry(line, lambda, e)) data.push_back(std::move(e));
    }
    std::cout << "Loaded " << data.size() << " positions for Texel tuning\n";
    if (data.empty()) return 1;

    // Initialize with standard baseline material & small values
    std::vector<double> w(NUM_PARAMS, 0.0), m(NUM_PARAMS, 0.0), v(NUM_PARAMS, 0.0);
    double init_mat_mg[5] = {82, 337, 365, 477, 1025};
    double init_mat_eg[5] = {94, 281, 297, 512, 936};
    for (int i = 0; i < 5; ++i) {
        w[OFF_MG_MAT + i] = init_mat_mg[i];
        w[OFF_EG_MAT + i] = init_mat_eg[i];
    }
    w[OFF_MG_EXT + EXT_BISHOP_PAIR] = 35; w[OFF_EG_EXT + EXT_BISHOP_PAIR] = 50;
    w[OFF_MG_EXT + EXT_MOB_N] = 4; w[OFF_EG_EXT + EXT_MOB_N] = 4;
    w[OFF_MG_EXT + EXT_MOB_B] = 5; w[OFF_EG_EXT + EXT_MOB_B] = 5;
    w[OFF_MG_EXT + EXT_MOB_R] = 3; w[OFF_EG_EXT + EXT_MOB_R] = 4;
    w[OFF_MG_EXT + EXT_MOB_Q] = 2; w[OFF_EG_EXT + EXT_MOB_Q] = 3;
    w[OFF_MG_EXT + EXT_ISO] = -14; w[OFF_EG_EXT + EXT_ISO] = -18;
    w[OFF_MG_EXT + EXT_DOUBLED] = -12; w[OFF_EG_EXT + EXT_DOUBLED] = -18;
    w[OFF_MG_EXT + EXT_OPEN] = 24; w[OFF_EG_EXT + EXT_OPEN] = 12;
    w[OFF_MG_EXT + EXT_SEMI] = 14; w[OFF_EG_EXT + EXT_SEMI] = 6;
    w[OFF_MG_EXT + EXT_R7] = 22; w[OFF_EG_EXT + EXT_R7] = 28;
    w[OFF_MG_EXT + EXT_OUTPOST] = 24; w[OFF_EG_EXT + EXT_OUTPOST] = 14;
    w[OFF_MG_EXT + EXT_CONN_R] = 12; w[OFF_EG_EXT + EXT_CONN_R] = 8;
    w[OFF_MG_EXT + EXT_R_BEHIND] = 10; w[OFF_EG_EXT + EXT_R_BEHIND] = 20;
    w[OFF_MG_EXT + EXT_PT_MIN] = 14; w[OFF_EG_EXT + EXT_PT_MIN] = 10;
    w[OFF_MG_EXT + EXT_PT_MAJ] = 22; w[OFF_EG_EXT + EXT_PT_MAJ] = 14;
    w[OFF_MG_EXT + EXT_SPACE] = 2; w[OFF_EG_EXT + EXT_SPACE] = 0;
    w[IDX_TEMPO] = 14;

    constexpr double K = 1.0 / 400.0;
    auto t0 = std::chrono::steady_clock::now();

    for (int ep = 1; ep <= epochs; ++ep) {
        std::vector<std::vector<double>> tg(n_threads, std::vector<double>(NUM_PARAMS, 0.0));
        std::vector<double> tloss(n_threads, 0.0);
        std::vector<std::thread> pool;
        size_t chunk = (data.size() + n_threads - 1) / n_threads;

        for (int tid = 0; tid < n_threads; ++tid) {
            size_t s0 = tid * chunk;
            size_t s1 = std::min(data.size(), s0 + chunk);
            pool.emplace_back([&, tid, s0, s1]() {
                auto& g = tg[tid];
                double loss = 0.0;
                for (size_t i = s0; i < s1; ++i) {
                    const Entry& e = data[i];
                    double mg = 0.0, eg = 0.0;
                    for (const Term& t : e.terms) {
                        if (t.idx < 384) {
                            mg += w[OFF_MG_PST + t.idx] * t.coeff;
                            eg += w[OFF_EG_PST + t.idx] * t.coeff;
                        } else if (t.idx < 389) {
                            int k = t.idx - 384;
                            mg += w[OFF_MG_MAT + k] * t.coeff;
                            eg += w[OFF_EG_MAT + k] * t.coeff;
                        } else {
                            int k = t.idx - 389;
                            mg += w[OFF_MG_EXT + k] * t.coeff;
                            eg += w[OFF_EG_EXT + k] * t.coeff;
                        }
                    }
                    double tempo = (e.stm == 0 ? 1.0 : -1.0) * w[IDX_TEMPO];
                    double score = mg * e.phase_mg + eg * e.phase_eg + tempo;
                    double sig = 1.0 / (1.0 + std::exp(-std::clamp(score * K, -12.0, 12.0)));
                    double err = sig - e.target;
                    loss += err * err;

                    double d = 2.0 * err * sig * (1.0 - sig) * K;
                    double dmg = d * e.phase_mg;
                    double deg = d * e.phase_eg;
                    for (const Term& t : e.terms) {
                        if (t.idx < 384) {
                            g[OFF_MG_PST + t.idx] += dmg * t.coeff;
                            g[OFF_EG_PST + t.idx] += deg * t.coeff;
                        } else if (t.idx < 389) {
                            int k = t.idx - 384;
                            g[OFF_MG_MAT + k] += dmg * t.coeff;
                            g[OFF_EG_MAT + k] += deg * t.coeff;
                        } else {
                            int k = t.idx - 389;
                            g[OFF_MG_EXT + k] += dmg * t.coeff;
                            g[OFF_EG_EXT + k] += deg * t.coeff;
                        }
                    }
                    g[IDX_TEMPO] += d * (e.stm == 0 ? 1.0 : -1.0);
                }
                tloss[tid] = loss;
            });
        }
        for (auto& th : pool) th.join();

        double total_loss = 0.0;
        for (int tid = 0; tid < n_threads; ++tid) total_loss += tloss[tid];
        double inv_n = 1.0 / static_cast<double>(data.size());

        // Full-batch Adam update with mild L2 regularization
        double bc1 = 1.0 - std::pow(0.9, ep);
        double bc2 = 1.0 - std::pow(0.999, ep);
        double cur_lr = lr * (0.1 + 0.9 * 0.5 * (1.0 + std::cos(3.14159265 * (ep - 1) / std::max(1, epochs - 1))));
        for (int p = 0; p < NUM_PARAMS; ++p) {
            double grad = 0.0;
            for (int tid = 0; tid < n_threads; ++tid) grad += tg[tid][p];
            grad *= inv_n;
            // Anchor PSTs gently so unvisited squares stay clean
            if (p >= OFF_MG_PST && p < OFF_MG_EXT) grad += 1e-6 * w[p];
            m[p] = 0.9 * m[p] + 0.1 * grad;
            v[p] = 0.999 * v[p] + 0.001 * grad * grad;
            double mh = m[p] / bc1;
            double vh = v[p] / bc2;
            w[p] -= cur_lr * mh / (std::sqrt(vh) + 1e-8);
        }

        // Clamp absurd material drift
        for (int i = 0; i < 5; ++i) {
            w[OFF_MG_MAT + i] = std::clamp(w[OFF_MG_MAT + i], init_mat_mg[i] * 0.75, init_mat_mg[i] * 1.25);
            w[OFF_EG_MAT + i] = std::clamp(w[OFF_EG_MAT + i], init_mat_eg[i] * 0.75, init_mat_eg[i] * 1.25);
        }

        if (ep % 10 == 0 || ep == 1 || ep == epochs) {
            auto t1 = std::chrono::steady_clock::now();
            double secs = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count() / 1000.0;
            std::cout << "Epoch " << ep << "/" << epochs << " | MSE=" << (total_loss * inv_n)
                      << " | mat_mg=[" << std::lround(w[0]) << "," << std::lround(w[1]) << "," << std::lround(w[2]) << "," << std::lround(w[3]) << "," << std::lround(w[4]) << "]"
                      << " | " << secs << "s" << std::endl;
        }
    }

    std::ofstream ofs(out_path);
    ofs << "#pragma once\n// Auto-generated by WellEngine Texel Tuner on " << data.size() << " self-play positions\n\n";
    ofs << "static constexpr int MG_MAT[PIECE_TYPE_NB] = { 0, "
        << std::lround(w[0]) << ", " << std::lround(w[1]) << ", " << std::lround(w[2]) << ", "
        << std::lround(w[3]) << ", " << std::lround(w[4]) << ", 0 };\n";
    ofs << "static constexpr int EG_MAT[PIECE_TYPE_NB] = { 0, "
        << std::lround(w[5]) << ", " << std::lround(w[6]) << ", " << std::lround(w[7]) << ", "
        << std::lround(w[8]) << ", " << std::lround(w[9]) << ", 0 };\n\n";

    print_arr64(ofs, "MG_PAWN_PST",   &w[OFF_MG_PST + 0]);
    print_arr64(ofs, "EG_PAWN_PST",   &w[OFF_EG_PST + 0]);
    print_arr64(ofs, "MG_KNIGHT_PST", &w[OFF_MG_PST + 64]);
    print_arr64(ofs, "EG_KNIGHT_PST", &w[OFF_EG_PST + 64]);
    print_arr64(ofs, "MG_BISHOP_PST", &w[OFF_MG_PST + 128]);
    print_arr64(ofs, "EG_BISHOP_PST", &w[OFF_EG_PST + 128]);
    print_arr64(ofs, "MG_ROOK_PST",   &w[OFF_MG_PST + 192]);
    print_arr64(ofs, "EG_ROOK_PST",   &w[OFF_EG_PST + 192]);
    print_arr64(ofs, "MG_QUEEN_PST",  &w[OFF_MG_PST + 256]);
    print_arr64(ofs, "EG_QUEEN_PST",  &w[OFF_EG_PST + 256]);
    print_arr64(ofs, "MG_KING_PST",   &w[OFF_MG_PST + 320]);
    print_arr64(ofs, "EG_KING_PST",   &w[OFF_EG_PST + 320]);

    auto emit = [&](const char* name, int idx) {
        ofs << "static constexpr int " << name << " = " << std::lround(w[idx]) << ";\n";
    };
    emit("T_BISHOP_PAIR_MG", OFF_MG_EXT + EXT_BISHOP_PAIR);
    emit("T_BISHOP_PAIR_EG", OFF_EG_EXT + EXT_BISHOP_PAIR);
    emit("KNIGHT_MOB_MG", OFF_MG_EXT + EXT_MOB_N);
    emit("KNIGHT_MOB_EG", OFF_EG_EXT + EXT_MOB_N);
    emit("BISHOP_MOB_MG", OFF_MG_EXT + EXT_MOB_B);
    emit("BISHOP_MOB_EG", OFF_EG_EXT + EXT_MOB_B);
    emit("ROOK_MOB_MG", OFF_MG_EXT + EXT_MOB_R);
    emit("ROOK_MOB_EG", OFF_EG_EXT + EXT_MOB_R);
    emit("QUEEN_MOB_MG", OFF_MG_EXT + EXT_MOB_Q);
    emit("QUEEN_MOB_EG", OFF_EG_EXT + EXT_MOB_Q);
    emit("T_ISO_MG", OFF_MG_EXT + EXT_ISO);
    emit("T_ISO_EG", OFF_EG_EXT + EXT_ISO);
    emit("T_DOUBLED_MG", OFF_MG_EXT + EXT_DOUBLED);
    emit("T_DOUBLED_EG", OFF_EG_EXT + EXT_DOUBLED);
    emit("T_OPEN_MG", OFF_MG_EXT + EXT_OPEN);
    emit("T_OPEN_EG", OFF_EG_EXT + EXT_OPEN);
    emit("T_SEMI_MG", OFF_MG_EXT + EXT_SEMI);
    emit("T_SEMI_EG", OFF_EG_EXT + EXT_SEMI);
    emit("T_R7_MG", OFF_MG_EXT + EXT_R7);
    emit("T_R7_EG", OFF_EG_EXT + EXT_R7);
    emit("T_OUTPOST_MG", OFF_MG_EXT + EXT_OUTPOST);
    emit("T_OUTPOST_EG", OFF_EG_EXT + EXT_OUTPOST);
    emit("T_CONN_R_MG", OFF_MG_EXT + EXT_CONN_R);
    emit("T_CONN_R_EG", OFF_EG_EXT + EXT_CONN_R);
    emit("T_R_BEHIND_MG", OFF_MG_EXT + EXT_R_BEHIND);
    emit("T_R_BEHIND_EG", OFF_EG_EXT + EXT_R_BEHIND);
    emit("T_PT_MIN_MG", OFF_MG_EXT + EXT_PT_MIN);
    emit("T_PT_MIN_EG", OFF_EG_EXT + EXT_PT_MIN);
    emit("T_PT_MAJ_MG", OFF_MG_EXT + EXT_PT_MAJ);
    emit("T_PT_MAJ_EG", OFF_EG_EXT + EXT_PT_MAJ);
    emit("T_SPACE_MG", OFF_MG_EXT + EXT_SPACE);
    emit("T_TEMPO", IDX_TEMPO);

    ofs << "static constexpr int PASSED_MG[8] = { 0";
    for (int i = 0; i < 6; ++i) ofs << ", " << std::lround(w[OFF_MG_EXT + EXT_PASSED_1 + i]);
    ofs << ", 0 };\n";
    ofs << "static constexpr int PASSED_EG[8] = { 0";
    for (int i = 0; i < 6; ++i) ofs << ", " << std::lround(w[OFF_EG_EXT + EXT_PASSED_1 + i]);
    ofs << ", 0 };\n";

    std::cout << "Wrote tuned weights to " << out_path << "\n";
    return 0;
}
