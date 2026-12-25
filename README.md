# WellEngine

A simple, lightweight chess engine written from scratch in C++20 for beginners (~300 Elo).

> Just a casual hobby project built for fun and learning chess! Designed to be approachable for beginners getting started with UCI chess engines.

## Features
- Written from scratch in C++20 with no external chess libraries
- Standard UCI protocol support
- Simple, easy-to-build codebase (`make`)
- Estimated strength: ~300 Elo (beginner friendly)

## Build & Run
```bash
make -j4
./wellengine
```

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
