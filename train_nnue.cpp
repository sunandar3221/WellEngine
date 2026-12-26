#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <random>
#include <chrono>
#include <thread>

// WENNUE03 architecture: 4 king buckets (with horizontal mirroring) x 768 -> 512x2 -> 8 output buckets
static constexpr int KING_BUCKETS = 4;
static constexpr int BASE_INPUT_SIZE = 768;
static constexpr int INPUT_SIZE = KING_BUCKETS * BASE_INPUT_SIZE; // 3072
static constexpr int HIDDEN_SIZE = 512;
static constexpr int OUTPUT_BUCKETS = 8;
static constexpr int QA = 255;
static constexpr int QB = 64;

struct Sample {
    uint16_t w_feats[32];
    uint16_t b_feats[32];
    uint8_t n_feats;
    uint8_t stm;
    uint8_t ob; // output bucket 0..7
    float target;
};

static inline int king_bucket_rel(int rksq) {
    int rank = rksq >> 3;
    int file = rksq & 7;
    int mf = (file >= 4) ? (file ^ 7) : file;
    if (rank == 0) return (mf <= 1) ? 0 : 1;
    if (rank <= 2) return 2;
    return 3;
}

static inline int output_bucket(int piece_count) {
    int b = (piece_count - 2) / 4;
    return (b < 0) ? 0 : ((b >= OUTPUT_BUCKETS) ? (OUTPUT_BUCKETS - 1) : b);
}

static inline int feat_idx_v3(int persp, int king_sq, int piece_col, int pt, int sq) {
    int rksq = (persp == 0) ? king_sq : (king_sq ^ 56);
    int hm = ((rksq & 7) >= 4) ? 7 : 0;
    int kb = king_bucket_rel(rksq);
    int c = (persp == piece_col) ? 0 : 1;
    int s = ((persp == 0) ? sq : (sq ^ 56)) ^ hm;
    return kb * BASE_INPUT_SIZE + c * 384 + (pt - 1) * 64 + s;
}

static bool parse_line(const std::string& line, double lambda, double inv_k, Sample& out) {
    size_t p1 = line.find('|');
    if (p1 == std::string::npos) return false;
    size_t p2 = line.find('|', p1 + 1);
    if (p2 == std::string::npos) return false;

    std::string fen = line.substr(0, p1);
    double white_cp = std::stod(line.substr(p1 + 1, p2 - p1 - 1));
    double wdl = std::stod(line.substr(p2 + 1));

    std::istringstream iss(fen);
    std::string board, side;
    if (!(iss >> board >> side)) return false;

    out.stm = (side == "b") ? 1 : 0;

    int cols[32], pts[32], sqs[32];
    int n = 0;
    int w_ksq = -1, b_ksq = -1;

    int r = 7, f = 0;
    for (char ch : board) {
        if (ch == '/') { --r; f = 0; }
        else if (ch >= '1' && ch <= '8') { f += ch - '0'; }
        else {
            int col = (ch >= 'A' && ch <= 'Z') ? 0 : 1;
            char lc = (col == 0) ? (ch - 'A' + 'a') : ch;
            int pt = 0;
            if (lc == 'p') pt = 1;
            else if (lc == 'n') pt = 2;
            else if (lc == 'b') pt = 3;
            else if (lc == 'r') pt = 4;
            else if (lc == 'q') pt = 5;
            else if (lc == 'k') pt = 6;
            else return false;
            if (n >= 32) return false;
            int sq = r * 8 + f;
            cols[n] = col; pts[n] = pt; sqs[n] = sq;
            if (pt == 6) {
                if (col == 0) w_ksq = sq;
                else b_ksq = sq;
            }
            ++n;
            ++f;
        }
    }
    if (w_ksq < 0 || b_ksq < 0 || n < 2) return false;

    out.n_feats = static_cast<uint8_t>(n);
    out.ob = static_cast<uint8_t>(output_bucket(n));
    for (int i = 0; i < n; ++i) {
        out.w_feats[i] = static_cast<uint16_t>(feat_idx_v3(0, w_ksq, cols[i], pts[i], sqs[i]));
        out.b_feats[i] = static_cast<uint16_t>(feat_idx_v3(1, b_ksq, cols[i], pts[i], sqs[i]));
    }

    double score_prob = 1.0 / (1.0 + std::exp(-white_cp * inv_k));
    double white_target = lambda * score_prob + (1.0 - lambda) * wdl;
    out.target = static_cast<float>(out.stm == 0 ? white_target : (1.0 - white_target));
    return true;
}

static inline float screlu(float x) {
    float c = std::max(0.0f, std::min(1.0f, x));
    return c * c;
}

static inline float dscrelu(float x) {
    if (x <= 0.0f || x >= 1.0f) return 0.0f;
    return 2.0f * x;
}

static inline float compute_loss(float pred, float target, bool use_bce) {
    if (use_bce) {
        float p = std::clamp(pred, 1e-6f, 1.0f - 1e-6f);
        return -(target * std::log(p) + (1.0f - target) * std::log(1.0f - p));
    }
    float err = pred - target;
    return err * err;
}

struct AdamParam {
    std::vector<float> w, m, v;
    void init(size_t n) {
        w.assign(n, 0.0f);
        m.assign(n, 0.0f);
        v.assign(n, 0.0f);
    }
    void step(const std::vector<float>& g, float lr, float beta1, float beta2, float eps,
              float bc1, float bc2, float inv_batch, float wd, float clip = 1.98f) {
        for (size_t i = 0; i < w.size(); ++i) {
            float gi = g[i] * inv_batch + wd * w[i];
            m[i] = beta1 * m[i] + (1.0f - beta1) * gi;
            v[i] = beta2 * v[i] + (1.0f - beta2) * gi * gi;
            float mh = m[i] / bc1;
            float vh = v[i] / bc2;
            w[i] -= lr * mh / (std::sqrt(vh) + eps);
            if (clip > 0.0f) w[i] = std::max(-clip, std::min(clip, w[i]));
        }
    }
};

struct GradBuf {
    std::vector<float> g_w1, g_b1, g_w2, g_b2;
    double loss = 0.0;
    void init() {
        g_w1.assign(INPUT_SIZE * HIDDEN_SIZE, 0.0f);
        g_b1.assign(HIDDEN_SIZE, 0.0f);
        g_w2.assign(OUTPUT_BUCKETS * 2 * HIDDEN_SIZE, 0.0f);
        g_b2.assign(OUTPUT_BUCKETS, 0.0f);
        loss = 0.0;
    }
    void clear() {
        std::fill(g_w1.begin(), g_w1.end(), 0.0f);
        std::fill(g_b1.begin(), g_b1.end(), 0.0f);
        std::fill(g_w2.begin(), g_w2.end(), 0.0f);
        std::fill(g_b2.begin(), g_b2.end(), 0.0f);
        loss = 0.0;
    }
};

static double eval_loss(const std::vector<Sample>& data, const std::vector<int>& idx,
                        const AdamParam& w1, const AdamParam& b1,
                        const AdamParam& w2, const AdamParam& b2, bool use_bce) {
    double sum = 0.0;
    float hu[HIDDEN_SIZE], ht[HIDDEN_SIZE];
    for (int id : idx) {
        const Sample& s = data[id];
        const uint16_t* uf = (s.stm == 0) ? s.w_feats : s.b_feats;
        const uint16_t* tf = (s.stm == 0) ? s.b_feats : s.w_feats;
        for (int h = 0; h < HIDDEN_SIZE; ++h) { hu[h] = b1.w[h]; ht[h] = b1.w[h]; }
        for (int k = 0; k < s.n_feats; ++k) {
            const float* uw = &w1.w[uf[k] * HIDDEN_SIZE];
            const float* tw = &w1.w[tf[k] * HIDDEN_SIZE];
            for (int h = 0; h < HIDDEN_SIZE; ++h) { hu[h] += uw[h]; ht[h] += tw[h]; }
        }
        size_t w2_base = static_cast<size_t>(s.ob) * 2 * HIDDEN_SIZE;
        float out = b2.w[s.ob];
        for (int h = 0; h < HIDDEN_SIZE; ++h) {
            out += screlu(hu[h]) * w2.w[w2_base + h] + screlu(ht[h]) * w2.w[w2_base + HIDDEN_SIZE + h];
        }
        float pred = 1.0f / (1.0f + std::exp(-std::clamp(out, -12.0f, 12.0f)));
        sum += static_cast<double>(compute_loss(pred, s.target, use_bce));
    }
    return sum / std::max<size_t>(1, idx.size());
}

static void save_quantized_v3(const std::string& path,
                              const AdamParam& w1, const AdamParam& b1,
                              const AdamParam& w2, const AdamParam& b2) {
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) return;
    const char magic[8] = {'W','E','N','N','U','E','0','3'};
    int32_t kb = KING_BUCKETS, in_sz = BASE_INPUT_SIZE, h_sz = HIDDEN_SIZE, ob = OUTPUT_BUCKETS;
    ofs.write(magic, 8);
    ofs.write(reinterpret_cast<const char*>(&kb), sizeof(kb));
    ofs.write(reinterpret_cast<const char*>(&in_sz), sizeof(in_sz));
    ofs.write(reinterpret_cast<const char*>(&h_sz), sizeof(h_sz));
    ofs.write(reinterpret_cast<const char*>(&ob), sizeof(ob));

    for (float x : w1.w) {
        int16_t v = static_cast<int16_t>(std::clamp<int32_t>(static_cast<int32_t>(std::lround(x * QA)), -32767, 32767));
        ofs.write(reinterpret_cast<const char*>(&v), sizeof(v));
    }
    for (float x : b1.w) {
        int16_t v = static_cast<int16_t>(std::clamp<int32_t>(static_cast<int32_t>(std::lround(x * QA)), -32767, 32767));
        ofs.write(reinterpret_cast<const char*>(&v), sizeof(v));
    }
    for (float x : w2.w) {
        // Clamp to [-125, 125] so u * w2 (max 255 * 125 = 31875) never overflows int16_t in AVX2/NEON SCReLU
        int16_t v = static_cast<int16_t>(std::clamp<int32_t>(static_cast<int32_t>(std::lround(x * QB)), -125, 125));
        ofs.write(reinterpret_cast<const char*>(&v), sizeof(v));
    }
    for (int i = 0; i < OUTPUT_BUCKETS; ++i) {
        int32_t qb2 = static_cast<int32_t>(std::lround(b2.w[i] * QA * QB));
        ofs.write(reinterpret_cast<const char*>(&qb2), sizeof(qb2));
    }
    std::cout << "Saved best quantized WENNUE03 to " << path << std::endl;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: " << argv[0]
                  << " <dataset.txt> <out.nnue> [epochs=20] [lr=0.002] [lambda=0.75] [threads=4] [loss=bce|mse] [k=300] [batch=4096]\n";
        return 1;
    }

    std::string data_path = argv[1];
    std::string out_path = argv[2];
    int epochs = (argc > 3) ? std::stoi(argv[3]) : 20;
    float max_lr = (argc > 4) ? std::stof(argv[4]) : 0.002f;
    double lambda = (argc > 5) ? std::stod(argv[5]) : 0.75;
    int num_threads = (argc > 6) ? std::max(1, std::min(16, std::stoi(argv[6]))) : 4;
    std::string loss_name = (argc > 7) ? argv[7] : "bce";
    bool use_bce = (loss_name != "mse");
    double k_scale = (argc > 8) ? std::max(50.0, std::stod(argv[8])) : 300.0;
    int batch_size = (argc > 9) ? std::max(64, std::stoi(argv[9])) : 4096;
    double inv_k = 1.0 / k_scale;

    std::vector<Sample> data;
    data.reserve(650000);
    std::ifstream ifs(data_path);
    std::string line;
    while (std::getline(ifs, line)) {
        Sample s;
        if (parse_line(line, lambda, inv_k, s)) data.push_back(s);
    }
    std::cout << "WENNUE03 Trainer (4KB x 768 -> 512x2 -> 8OB)\n"
              << "Loaded " << data.size() << " samples from " << data_path
              << " | loss=" << (use_bce ? "BCE" : "MSE")
              << " | K=" << k_scale
              << " | lambda=" << lambda
              << " | batch=" << batch_size
              << " | threads=" << num_threads << "\n";
    if (data.size() < 100) return 1;

    std::mt19937 rng(2026);
    std::vector<int> all_idx(data.size());
    for (size_t i = 0; i < data.size(); ++i) all_idx[i] = static_cast<int>(i);
    std::shuffle(all_idx.begin(), all_idx.end(), rng);

    size_t val_sz = std::min<size_t>(15000, std::max<size_t>(10, data.size() / 10));
    std::vector<int> val_idx(all_idx.begin(), all_idx.begin() + val_sz);
    std::vector<int> train_idx(all_idx.begin() + val_sz, all_idx.end());
    std::cout << "Split: train=" << train_idx.size() << " | val=" << val_idx.size() << "\n";

    std::normal_distribution<float> nd(0.0f, 0.045f);
    AdamParam w1, b1, w2, b2;
    w1.init(INPUT_SIZE * HIDDEN_SIZE);
    b1.init(HIDDEN_SIZE);
    w2.init(OUTPUT_BUCKETS * 2 * HIDDEN_SIZE);
    b2.init(OUTPUT_BUCKETS);
    for (auto& x : w1.w) x = nd(rng);
    for (auto& x : w2.w) x = nd(rng) * 0.5f;

    std::vector<GradBuf> gbufs(num_threads);
    for (auto& gb : gbufs) gb.init();

    const float beta1 = 0.9f, beta2 = 0.999f, eps = 1e-8f;
    const float wd = 1e-5f;
    int t_step = 0;
    double best_val = 1e9;
    AdamParam best_w1 = w1, best_b1 = b1, best_w2 = w2, best_b2 = b2;

    auto t0 = std::chrono::steady_clock::now();

    for (int ep = 1; ep <= epochs; ++ep) {
        std::shuffle(train_idx.begin(), train_idx.end(), rng);
        // Cosine annealing LR with slight floor
        float progress = static_cast<float>(ep - 1) / std::max(1, epochs - 1);
        float lr = max_lr * (0.03f + 0.97f * 0.5f * (1.0f + std::cos(3.14159265f * progress)));

        double total_loss = 0.0;
        size_t n_batches = 0;

        for (size_t start = 0; start < train_idx.size(); start += batch_size) {
            size_t end = std::min(train_idx.size(), start + batch_size);
            size_t bs = end - start;
            if (bs < 32) continue;

            for (auto& gb : gbufs) gb.clear();

            std::vector<std::thread> pool;
            pool.reserve(num_threads);
            size_t chunk = (bs + num_threads - 1) / num_threads;

            for (int tid = 0; tid < num_threads; ++tid) {
                size_t c_start = start + tid * chunk;
                size_t c_end = std::min(end, c_start + chunk);
                if (c_start >= c_end) continue;
                pool.emplace_back([&, tid, c_start, c_end]() {
                    GradBuf& gb = gbufs[tid];
                    float hu[HIDDEN_SIZE], ht[HIDDEN_SIZE], d_hu[HIDDEN_SIZE], d_ht[HIDDEN_SIZE];
                    for (size_t i = c_start; i < c_end; ++i) {
                        const Sample& s = data[train_idx[i]];
                        const uint16_t* uf = (s.stm == 0) ? s.w_feats : s.b_feats;
                        const uint16_t* tf = (s.stm == 0) ? s.b_feats : s.w_feats;

                        for (int h = 0; h < HIDDEN_SIZE; ++h) { hu[h] = b1.w[h]; ht[h] = b1.w[h]; }
                        for (int k = 0; k < s.n_feats; ++k) {
                            const float* uw = &w1.w[uf[k] * HIDDEN_SIZE];
                            const float* tw = &w1.w[tf[k] * HIDDEN_SIZE];
                            for (int h = 0; h < HIDDEN_SIZE; ++h) { hu[h] += uw[h]; ht[h] += tw[h]; }
                        }

                        size_t w2_base = static_cast<size_t>(s.ob) * 2 * HIDDEN_SIZE;
                        float out = b2.w[s.ob];
                        for (int h = 0; h < HIDDEN_SIZE; ++h) {
                            out += screlu(hu[h]) * w2.w[w2_base + h] + screlu(ht[h]) * w2.w[w2_base + HIDDEN_SIZE + h];
                        }

                        float pred = 1.0f / (1.0f + std::exp(-std::clamp(out, -12.0f, 12.0f)));
                        gb.loss += static_cast<double>(compute_loss(pred, s.target, use_bce));

                        // Exact logit gradient: BCE -> (pred - target), MSE -> 2*(pred - target)*pred*(1-pred)
                        float err = pred - s.target;
                        float d_out = use_bce ? err : (2.0f * err * pred * (1.0f - pred));
                        gb.g_b2[s.ob] += d_out;

                        for (int h = 0; h < HIDDEN_SIZE; ++h) {
                            float au = screlu(hu[h]);
                            float at = screlu(ht[h]);
                            gb.g_w2[w2_base + h] += d_out * au;
                            gb.g_w2[w2_base + HIDDEN_SIZE + h] += d_out * at;
                            d_hu[h] = d_out * w2.w[w2_base + h] * dscrelu(hu[h]);
                            d_ht[h] = d_out * w2.w[w2_base + HIDDEN_SIZE + h] * dscrelu(ht[h]);
                            gb.g_b1[h] += d_hu[h] + d_ht[h];
                        }

                        for (int k = 0; k < s.n_feats; ++k) {
                            float* ug = &gb.g_w1[uf[k] * HIDDEN_SIZE];
                            float* tg = &gb.g_w1[tf[k] * HIDDEN_SIZE];
                            for (int h = 0; h < HIDDEN_SIZE; ++h) {
                                ug[h] += d_hu[h];
                                tg[h] += d_ht[h];
                            }
                        }
                    }
                });
            }
            for (auto& th : pool) th.join();

            // Reduce gradients into gbufs[0]
            double b_loss = gbufs[0].loss;
            for (int tid = 1; tid < num_threads; ++tid) {
                b_loss += gbufs[tid].loss;
                for (size_t i = 0; i < gbufs[0].g_w1.size(); ++i) gbufs[0].g_w1[i] += gbufs[tid].g_w1[i];
                for (size_t i = 0; i < gbufs[0].g_b1.size(); ++i) gbufs[0].g_b1[i] += gbufs[tid].g_b1[i];
                for (size_t i = 0; i < gbufs[0].g_w2.size(); ++i) gbufs[0].g_w2[i] += gbufs[tid].g_w2[i];
                for (size_t i = 0; i < gbufs[0].g_b2.size(); ++i) gbufs[0].g_b2[i] += gbufs[tid].g_b2[i];
            }

            ++t_step;
            float bc1 = 1.0f - std::pow(beta1, t_step);
            float bc2 = 1.0f - std::pow(beta2, t_step);
            float inv_b = 1.0f / static_cast<float>(bs);

            w1.step(gbufs[0].g_w1, lr, beta1, beta2, eps, bc1, bc2, inv_b, wd, 1.98f);
            b1.step(gbufs[0].g_b1, lr, beta1, beta2, eps, bc1, bc2, inv_b, 0.0f, 1.98f);
            w2.step(gbufs[0].g_w2, lr, beta1, beta2, eps, bc1, bc2, inv_b, wd, 1.95f);
            b2.step(gbufs[0].g_b2, lr, beta1, beta2, eps, bc1, bc2, inv_b, 0.0f, 4.0f);

            total_loss += b_loss / static_cast<double>(bs);
            ++n_batches;
        }

        double val = eval_loss(data, val_idx, w1, b1, w2, b2, use_bce);
        if (val < best_val) {
            best_val = val;
            best_w1 = w1; best_b1 = b1; best_w2 = w2; best_b2 = b2;
            save_quantized_v3(out_path, best_w1, best_b1, best_w2, best_b2);
        }

        auto t1 = std::chrono::steady_clock::now();
        double secs = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count() / 1000.0;
        std::cout << "Epoch " << ep << "/" << epochs
                  << " | lr=" << lr
                  << " | train=" << (total_loss / std::max<size_t>(1, n_batches))
                  << " | val=" << val
                  << " | best=" << best_val
                  << " | " << secs << "s" << std::endl;
    }

    save_quantized_v3(out_path, best_w1, best_b1, best_w2, best_b2);
    return 0;
}
