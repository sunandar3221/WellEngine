#include "zobrist.h"
#include "bitboard.h"
#include "nnue.h"
#include "uci.h"
#include <string>

int main(int argc, char** argv) {
    well::zobrist::init();
    well::bb::init();

    // Auto-load default NNUE weights if present in cwd or alongside binary
    std::string exe_dir;
    if (argc > 0 && argv[0]) {
        std::string exe = argv[0];
        auto slash = exe.find_last_of("/\\");
        if (slash != std::string::npos) {
            exe_dir = exe.substr(0, slash + 1);
        }
    }

    const char* candidates[] = {
        "weights/wellengine_pretrain_18m.nnue",
        "wellengine_pretrain_18m.nnue",
        "weights/wellengine_v6_18m.nnue",
        "wellengine_v6_18m.nnue",
        "wellengine.nnue",
    };
    bool ok = false;
    for (const char* name : candidates) {
        if (well::nnue::load(name)) {
            ok = true;
            break;
        }
    }
    if (!ok && !exe_dir.empty()) {
        for (const char* name : candidates) {
            if (well::nnue::load(exe_dir + name)) {
                break;
            }
        }
    }

    well::uci::loop();
    return 0;
}
