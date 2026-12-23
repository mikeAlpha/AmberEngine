# AmberEngine

AmberEngine is a C++17 OpenGL game engine with **THE DEPTHS**, a first-person low-poly mining horror game, as its sample game. It includes rendering, window/input handling, scene and entity components, and a custom mesh asset loader.

## Repository layout

- `Engine/` — engine code, rendering, platform support, scene serialization, reusable grid-ground generation, collider primitives, and asset loading.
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

Launch the Level Editor for a project (for example `TheDepths`) with:

```bat
build.cmd -l TheDepths
```

In Bash, use `./build.sh -l TheDepths`. The editor reads `.dscene` files from the project's `scenes/` directory, loads referenced models from `assets/`, and saves edited transforms back to the selected scene.

Both scripts synchronize and initialize Git submodules before configuring and building with CMake. Normal Debug/Release builds invoke the project's `export_scene` CMake target; THE DEPTHS configures that target to save assets provided by `MineLevel::BuildAssets` and generate `scenes/the_depths.dscene`. Release builds also stage the generated assets and scene. The `-l` option builds and launches only the Level Editor. Successful builds show a short status message; if a build fails, the scripts print the CMake build log.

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

`dmesh_compiler` provides reusable mesh conversion/inspection and scene asset export, serialization, validation, and packaging commands. Scene modules supply CPU mesh assets; the compiler writes the `.dmesh` and metadata files. The Blender scripts also export models to `.dmesh`. See [`Tools/PIPELINE.md`](Tools/PIPELINE.md) for details.

The Engine's `Scene::LoadFromFile` loads scene XML; call `Scene::LoadAssets` with the extracted package's `assets` directory and an active OpenGL shader to resolve model references and generate serialized grid-ground meshes. See [`Tools/PIPELINE.md`](Tools/PIPELINE.md) for a runtime example.

THE DEPTHS loads [`TheDepths/scenes/the_depths.dscene`](TheDepths/scenes/the_depths.dscene) beside its asset directory (or `scene/the_depths.dscene` in an extracted scene package). If no scene exists, it writes the current starter mine on first run. Scene implementations register a type with `AbstractScene` and use `amber_register_scene_module` plus `amber_configure_scene_export` to connect their scene module and export profile to the generic compiler; see [`Tools/PIPELINE.md`](Tools/PIPELINE.md). The mine scene must retain its `P`, `C`, and `E` grid markers and named elevator and pickaxe objects expected by gameplay.
