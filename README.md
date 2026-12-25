# WellEngine

A simple, lightweight chess engine written from scratch in C++20 for beginners (~300 Elo).

> Just a casual hobby project built for fun and learning chess! Designed to be approachable for beginners getting started with UCI chess engines.

## Features
- Written from scratch in C++20 with no external chess libraries
- Standard UCI protocol support
- Simple, easy-to-build codebase (`make`)
- Estimated strength: ~300 Elo (beginner friendly)

## Build & Run (Desktop)
```bash
make -j4
./wellengine
```

WellEngine automatically loads `wellengine.nnue` or `weights/wellengine_v6_18m.nnue` (from the current directory or next to the binary).

## Android Support (ARM NEON)
`src/nnue.cpp` includes native ARM NEON SIMD acceleration for `arm64-v8a` / `armeabi-v7a`.

### Option A: Build directly on Android (Termux)
```bash
pkg install git clang make python
./scripts/build_android.sh
```

### Option B: Cross-compile with Android NDK
```bash
ANDROID_NDK_HOME=/path/to/android-ndk ./scripts/build_android.sh arm64-v8a
```
Copy the generated `wellengine-android-arm64-v8a` binary and `weights/wellengine_v6_18m.nnue` together to your Android chess GUI (e.g., DroidFish).

## Lichess Bot
### Option A: Built-in lightweight runner (works on Linux/PC & Android Termux)
```bash
pip install chess requests
export LICHESS_TOKEN="lip_your_bot_token_here"
python3 scripts/lichess_bot.py
```

### Option B: Official `lichess-bot`
Use the included [`lichess-bot/config.yml`](lichess-bot/config.yml) with [`lichess-bot-devs/lichess-bot`](https://github.com/lichess-bot-devs/lichess-bot).

### Example UCI Commands
```text
uci
isready
position startpos
go depth 4
quit
```

## License
Released under the [MIT License](LICENSE).
