#!/usr/bin/env bash
set -e

MINGW_PATH="/c/mingw64/bin"
BUILD_TYPE="${1:-Debug}"

case "$BUILD_TYPE" in
    -d)
        BUILD_TYPE="Debug"
        BUILD_DIR="build"
        ;;
    Debug|debug|DEBUG)
        BUILD_TYPE="Debug"
        BUILD_DIR="build"
        ;;
    -r)
        BUILD_TYPE="Release"
        BUILD_DIR="build-release"
        ;;
    Release|release|RELEASE)
        BUILD_TYPE="Release"
        BUILD_DIR="build-release"
        ;;
    -c)
        cd "$(dirname "$0")"
        rm -rf build build-release
        echo "Removed Debug and Release build directories."
        exit 0
        ;;
    Clean|clean|CLEAN)
        cd "$(dirname "$0")"
        rm -rf build build-release
        echo "Removed Debug and Release build directories."
        exit 0
        ;;
    -h|--help)
        echo "Usage: build.sh [-d|-r|-c]"
        echo "  -d  Build Debug (default)."
        echo "  -r  Build and stage Release executable, Engine library, compiler, and assets."
        echo "  -c  Remove Debug and Release build directories."
        exit 0
        ;;
    *)
        echo "Invalid build type: $BUILD_TYPE" >&2
        echo "Usage: build.sh [-d|-r|-c]" >&2
        exit 2
        ;;
esac

cd "$(dirname "$0")"
git submodule sync --recursive
git submodule update --init --recursive

rm -rf "$BUILD_DIR"

cmake -S . -B "$BUILD_DIR" -G "MinGW Makefiles" \
    -DCMAKE_C_COMPILER="${MINGW_PATH}/gcc.exe" \
    -DCMAKE_CXX_COMPILER="${MINGW_PATH}/g++.exe" \
    -DCMAKE_MAKE_PROGRAM="${MINGW_PATH}/mingw32-make.exe" \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE"

BUILD_LOG="$BUILD_DIR/build-output.log"
echo "Building Engine..."
if cmake --build "$BUILD_DIR" --parallel "$(nproc)" >"$BUILD_LOG" 2>&1; then
    rm -f "$BUILD_LOG"
else
    BUILD_STATUS=$?
    cat "$BUILD_LOG" >&2
    rm -f "$BUILD_LOG"
    exit "$BUILD_STATUS"
fi

if [ "$BUILD_TYPE" = "Release" ]; then
    cmake --install "$BUILD_DIR" --prefix Release
    mkdir -p Release/Engine/assets
    cp "${MINGW_PATH}/libgcc_s_seh-1.dll" Release/
    cp "${MINGW_PATH}/libstdc++-6.dll" Release/
    cp "${MINGW_PATH}/libwinpthread-1.dll" Release/
    cp "${MINGW_PATH}/libgcc_s_seh-1.dll" Release/Tools/
    cp "${MINGW_PATH}/libstdc++-6.dll" Release/Tools/
    cp "${MINGW_PATH}/libwinpthread-1.dll" Release/Tools/
    Release/Tools/dmesh_compiler.exe --generate-depths Release/Engine/assets
    Release/Tools/dmesh_compiler.exe --verify-dir Release/Engine/assets
fi

echo "${BUILD_TYPE} build completed successfully."
