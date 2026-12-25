#!/usr/bin/env bash
set -euo pipefail

# Build WellEngine for Android (Termux native OR Android NDK cross-compile).
#
# Usage:
#   Termux (on Android phone):
#     pkg install clang make
#     ./scripts/build_android.sh
#
#   Linux/macOS with Android NDK:
#     ANDROID_NDK_HOME=/path/to/ndk ./scripts/build_android.sh [arm64-v8a|armeabi-v7a]

ABI="${1:-arm64-v8a}"
API="${ANDROID_API:-21}"
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

# 1. Native build inside Termux on Android
if [[ -n "${TERMUX_VERSION:-}" ]] || [[ "${PREFIX:-}" == *"com.termux"* ]]; then
    echo "Detected Termux environment — building native Android binary..."
    make clean
    make -j"$(nproc 2>/dev/null || echo 2)" \
        CXX="${CXX:-clang++}" \
        OPTFLAGS="-O3 -march=native" \
        TARGET="wellengine"
    echo "Done! Built: $ROOT_DIR/wellengine"
    echo "NNUE weights auto-load from: $ROOT_DIR/weights/wellengine_v6_18m.nnue"
    exit 0
fi

# 2. Cross-compile with Android NDK
NDK="${ANDROID_NDK_HOME:-${NDK_HOME:-}}"
if [[ -z "$NDK" ]] && [[ -n "${ANDROID_HOME:-}" ]] && [[ -d "$ANDROID_HOME/ndk" ]]; then
    NDK="$(find "$ANDROID_HOME/ndk" -maxdepth 1 -mindepth 1 -type d | sort -V | tail -n 1 || true)"
fi

if [[ -z "$NDK" ]] || [[ ! -d "$NDK" ]]; then
    echo "ERROR: Android NDK not found."
    echo ""
    echo "Choose one of these options:"
    echo "  1) Set ANDROID_NDK_HOME=/path/to/android-ndk and re-run:"
    echo "       ANDROID_NDK_HOME=/path/to/ndk ./scripts/build_android.sh arm64-v8a"
    echo "  2) Or build directly on Android using Termux:"
    echo "       pkg install git clang make python"
    echo "       ./scripts/build_android.sh"
    exit 1
fi

HOST_OS="$(uname -s | tr '[:upper:]' '[:lower:]')"
case "$HOST_OS" in
    linux) HOST_TAG="linux-x86_64" ;;
    darwin)
        if [[ -d "$NDK/toolchains/llvm/prebuilt/darwin-arm64" ]]; then
            HOST_TAG="darwin-arm64"
        else
            HOST_TAG="darwin-x86_64"
        fi
        ;;
    *) echo "Unsupported host OS: $HOST_OS"; exit 1 ;;
esac

TOOLCHAIN="$NDK/toolchains/llvm/prebuilt/$HOST_TAG/bin"
case "$ABI" in
    arm64-v8a)
        COMPILER="$TOOLCHAIN/aarch64-linux-android${API}-clang++"
        OPTFLAGS="-O3 -march=armv8-a+simd -flto"
        OUT="wellengine-android-arm64-v8a"
        ;;
    armeabi-v7a)
        COMPILER="$TOOLCHAIN/armv7a-linux-androideabi${API}-clang++"
        OPTFLAGS="-O3 -march=armv7-a -mfpu=neon -mfloat-abi=softfp -flto"
        OUT="wellengine-android-armeabi-v7a"
        ;;
    x86_64)
        COMPILER="$TOOLCHAIN/x86_64-linux-android${API}-clang++"
        OPTFLAGS="-O3 -flto"
        OUT="wellengine-android-x86_64"
        ;;
    *)
        echo "Unknown ABI: $ABI (supported: arm64-v8a, armeabi-v7a, x86_64)"
        exit 1
        ;;
esac

if [[ ! -x "$COMPILER" ]]; then
    echo "ERROR: Compiler not found: $COMPILER"
    exit 1
fi

echo "Building WellEngine for Android ($ABI, API $API) using $COMPILER..."
rm -f src/*.o src/*.d
make -j"$(nproc 2>/dev/null || echo 4)" \
    CXX="$COMPILER" \
    OPTFLAGS="$OPTFLAGS" \
    LDFLAGS="-static-libstdc++" \
    TARGET="$OUT"

if [[ -x "$TOOLCHAIN/llvm-strip" ]]; then
    "$TOOLCHAIN/llvm-strip" "$OUT"
fi

echo "Done! Built: $ROOT_DIR/$OUT"
echo "Copy '$OUT' and 'weights/wellengine_v6_18m.nnue' together to your Android chess GUI (e.g. DroidFish)."
