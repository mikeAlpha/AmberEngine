# WildLifeGameGL

WildLifeGameGL is a C++17 game project with a reusable OpenGL engine and **THE DEPTHS**, a first-person low-poly mining horror game. The engine includes rendering, window/input handling, scene and entity components, and a custom mesh asset loader.

## Repository layout

- `Engine/` — engine code, rendering, platform support, and asset loading.
- `TheDepths/` — THE DEPTHS game, gameplay code, and `.dmesh` assets.
- `Tools/` — the `dmesh_compiler` utility and Blender asset scripts.
- `Engine/libs/` — GLFW, GLM, and ImGui Git submodules; the build scripts initialize them.
- `CMakeLists.txt` — configures the engine, game, and tools.
- `build.cmd` / `build.sh` — Windows and Bash build wrappers.
- [`Tools/PIPELINE.md`](Tools/PIPELINE.md) — detailed Blender-to-engine asset workflow and game controls.

## Requirements

- Windows
- Git
- CMake
- A compatible **64-bit MinGW-w64** toolchain

The build scripts expect MinGW-w64 to be installed at **`C:\mingw64`**, with its tools in `C:\mingw64\bin`. The directory should include at least:

- `gcc.exe`
- `g++.exe`
- `mingw32-make.exe`
- `dwmapi.h` in the MinGW-w64 include directories

The `dwmapi.h` header is required by GLFW. Older or incompatible MinGW distributions may not include it and will fail during compilation.

If a compatible MinGW-w64 installation is not available, download it from [this MinGW-w64 package](https://drive.google.com/file/d/1iR3KlCVvbOlMK1hTn5CkwbGxB_4Kh445/view?usp=sharing). Extract it so the tools are located directly under `C:\mingw64\bin` (not in an extra nested directory).

## Build

Run these commands from the repository root.

### Windows Command Prompt

```bat
build.cmd
```

The default is a Debug build. You can also use:

```bat
build.cmd -d
build.cmd -r
build.cmd -c
```

### Bash

Run from Git Bash or another Bash environment with Git and CMake available:

```bash
./build.sh
```

The same `-d` (Debug), `-r` (Release), and `-c` (clean) options are supported.

Both scripts synchronize and initialize Git submodules before configuring and building with CMake. Successful builds show a short status message; if a build fails, the scripts print the CMake build log.

## Build outputs

- Debug: `build/`
- Release: `build-release/`
- Staged Release package: `Release/`

To run the Debug game after a successful build:

```bat
build\TheDepths\TheDepths.exe
```

The Release script installs the executable and tools under `Release/`, stages the MinGW runtime DLLs, generates the packaged game assets, and verifies them.
Run the packaged game with `Release\TheDepths.exe`.

## THE DEPTHS controls

- `WASD` — Move
- Mouse — Look
- `Shift` — Sprint
- `C` or `Ctrl` — Crouch
- `F` — Toggle headlamp
- Left mouse button — Swing pickaxe / mine ore
- `E` — Call the extraction elevator or ascend when inside the cage
- `M` — Mute or unmute procedural audio
- `F2` — Open the `.dmesh` asset inspector
- `Esc` — Pause / release cursor
- `R` — Restart from the end screen

## Asset tools

`dmesh_compiler` can generate and verify the game's starter assets. The Blender scripts export models to the project's `.dmesh` format. See [`Tools/PIPELINE.md`](Tools/PIPELINE.md) for conversion, inspection, verification, and Blender usage details.
