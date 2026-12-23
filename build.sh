#!/usr/bin/env bash
set -e

MINGW_PATH="/c/mingw64/bin"
BUILD_TYPE="${1:-Debug}"
LEVEL_EDITOR_PROJECT=""

if [ "$BUILD_TYPE" = "-l" ]; then
    LEVEL_EDITOR_PROJECT="${2:-}"
    if [ -z "$LEVEL_EDITOR_PROJECT" ]; then
        echo "Usage: build.sh -l <project_name>" >&2
        exit 2
    fi
    BUILD_TYPE="Debug"
    BUILD_DIR="build"
else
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
        echo "Usage: build.sh [-d|-r|-c] or build.sh -l <project_name>"
        echo "  -d  Build Debug (default)."
        echo "  -r  Build and stage Release executable, Engine library, compiler, and assets."
        echo "  -c  Remove Debug and Release build directories."
        echo "  -l  Build and launch the Level Editor for the named project."
        exit 0
        ;;
    *)
        echo "Invalid build type: $BUILD_TYPE" >&2
        echo "Usage: build.sh [-d|-r|-c] or build.sh -l <project_name>" >&2
        exit 2
        ;;
esac
fi

cd "$(dirname "$0")"

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR"

BUILD_LOG="$BUILD_DIR/build-output.log"
> "$BUILD_LOG"

echo "Syncing submodules...(Make sure you have git installed and available in your PATH)"
if git submodule sync --recursive >"$BUILD_LOG" 2>&1; then
    :
else
    SUBMODULE_STATUS=$?
    cat "$BUILD_LOG" >&2
    exit "$SUBMODULE_STATUS"
fi

if git submodule update --init --recursive >>"$BUILD_LOG" 2>&1; then
    :
else
    SUBMODULE_STATUS=$?
    cat "$BUILD_LOG" >&2
    exit "$SUBMODULE_STATUS"
fi

echo "Engine configuration..."
if cmake -S . -B "$BUILD_DIR" -G "MinGW Makefiles" \
    -DCMAKE_C_COMPILER="${MINGW_PATH}/gcc.exe" \
    -DCMAKE_CXX_COMPILER="${MINGW_PATH}/g++.exe" \
    -DCMAKE_MAKE_PROGRAM="${MINGW_PATH}/mingw32-make.exe" \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" >>"$BUILD_LOG" 2>&1; then
    :
else
    CONFIGURE_STATUS=$?
    cat "$BUILD_LOG" >&2
    exit "$CONFIGURE_STATUS"
fi

if [ -n "$LEVEL_EDITOR_PROJECT" ]; then
    echo "Building Level Editor..."
    if cmake --build "$BUILD_DIR" --target LevelEditor --parallel "$(nproc)" >>"$BUILD_LOG" 2>&1; then
        :
    else
        BUILD_STATUS=$?
        cat "$BUILD_LOG" >&2
        exit "$BUILD_STATUS"
    fi

    echo "Launching Level Editor for $LEVEL_EDITOR_PROJECT..."
    if PATH="$MINGW_PATH:$PATH" "$BUILD_DIR/Tools/LevelEditor.exe" "$LEVEL_EDITOR_PROJECT"; then
        exit 0
    else
        EDITOR_STATUS=$?
        exit "$EDITOR_STATUS"
    fi
fi

echo "Building Engine...Please Do not close this window. This may take a few minutes."
if cmake --build "$BUILD_DIR" --parallel "$(nproc)" >>"$BUILD_LOG" 2>&1; then
    :
else
    BUILD_STATUS=$?
    cat "$BUILD_LOG" >&2
    exit "$BUILD_STATUS"
fi

if PATH="$MINGW_PATH:$PATH" cmake --build "$BUILD_DIR" --target export_scene \
    --parallel "$(nproc)" >>"$BUILD_LOG" 2>&1; then
    :
else
    SCENE_EXPORT_STATUS=$?
    cat "$BUILD_LOG" >&2
    exit "$SCENE_EXPORT_STATUS"
fi

if [ "$BUILD_TYPE" = "Release" ]; then
    cmake --install "$BUILD_DIR" --prefix Release
    mkdir -p Release/Engine/assets
    mkdir -p Release/Engine/scenes
    cp TheDepths/scenes/the_depths.dscene Release/Engine/scenes/
    cp "${MINGW_PATH}/libgcc_s_seh-1.dll" Release/
    cp "${MINGW_PATH}/libstdc++-6.dll" Release/
    cp "${MINGW_PATH}/libwinpthread-1.dll" Release/
    cp "${MINGW_PATH}/libgcc_s_seh-1.dll" Release/Tools/
    cp "${MINGW_PATH}/libstdc++-6.dll" Release/Tools/
    cp "${MINGW_PATH}/libwinpthread-1.dll" Release/Tools/
    Release/Tools/dmesh_compiler.exe --export-assets depths Release/Engine/assets
    Release/Tools/dmesh_compiler.exe --verify-dir Release/Engine/assets
fi

echo "${BUILD_TYPE} build completed successfully."
