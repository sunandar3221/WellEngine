#include "zobrist.h"
#include "bitboard.h"
#include "nnue.h"
#include "uci.h"
#include <string>

int main(int argc, char** argv) {
    well::zobrist::init();
    well::bb::init();

    // Auto-load wellengine.nnue if present in cwd or alongside binary
    if (!well::nnue::load("wellengine.nnue")) {
        if (argc > 0) {
            std::string exe = argv[0];
            auto slash = exe.find_last_of("/\\");
            if (slash != std::string::npos) {
                well::nnue::load(exe.substr(0, slash + 1) + "wellengine.nnue");
            }
        }
    }

    well::uci::loop();
    return 0;
}
