# AmberEngine

AmberEngine is a C++17 OpenGL game engine with **THE DEPTHS**, a first-person low-poly mining horror game, as its sample game. It includes rendering, window/input handling, scene and entity components, and a custom mesh asset loader.

## Repository layout

- `Engine/` — engine code, rendering, platform support, scene serialization, reusable grid-ground generation, collider primitives, and asset loading.
- `TheDepths/` — THE DEPTHS game, gameplay code, and `.dmesh` assets.
- `Engine/Tools/` — the Level Editor, `dmesh_compiler`, and Blender asset scripts.
- `Engine/libs/` — GLFW, GLM, and ImGui Git submodules.
- `build-toolchain/` — CMake configuration, project templates, and build wrappers.
- [`Engine/Tools/PIPELINE.md`](Engine/Tools/PIPELINE.md) — detailed asset workflow and game controls.

## Requirements

- Windows
- Git
- CMake
- A compatible **64-bit MinGW-w64** toolchain

The build scripts look for 64-bit MinGW-w64 at **`C:\mingw64`** or **`C:\MinGW`**. The `bin` directory must contain the runtime DLLs and at least:

- `gcc.exe`
- `g++.exe`
- `mingw32-make.exe`
- `dwmapi.h` in the MinGW-w64 include directories

The `dwmapi.h` header is required by GLFW. Older or incompatible MinGW distributions may not include it and will fail during compilation.

If a compatible MinGW-w64 installation is not available, download it from [this MinGW-w64 package](https://drive.google.com/file/d/1iR3KlCVvbOlMK1hTn5CkwbGxB_4Kh445/view?usp=sharing). Extract it so the tools are located directly under `C:\mingw64\bin` (not in an extra nested directory).

## Build

Initialize dependencies once from the repository root:

```bat
git submodule update --init --recursive
```

Run the following commands from `build-toolchain`:

### Create and build a project

```bat
build.cmd -p MyGame
build.cmd -d MyGame
build.cmd -l MyGame
build.cmd -r MyGame
build.cmd -r MyGame -s "D:\Game Builds"
```

In Git Bash, use `./build.sh` with the same arguments. `-p` creates
`MyGame/` with an `assets/` directory, an empty `scenes/MyGame.dscene`,
`src/main.cpp`, `src/MyGameLayer.h`, `src/MyGameLayer.cpp`, and a CMake file
linking Amber Engine. Names must begin with a letter and contain only letters,
digits, or underscores; existing paths are never overwritten.

The starter layer loads and updates the saved scene and renders it from a fixed
camera. Use `-l` to edit the scene, and customize the layer for game logic and
camera controls. Imported meshes are loaded from the project assets directory.
`-d` and `-r` stage the game, assets, and scenes in `MyGame/MyGame-debug/`
and `MyGame/MyGame-release/`, respectively. Pass `-s <directory>` to place
that output folder under a different parent; relative paths are resolved from
the current working directory. Debug packages also contain the selected
project's engine tools in `Engine/Tools/`. Release packages omit the tools.
Intermediate builds are isolated under `build-toolchain/build/`.
Build output and errors are appended to
`build-toolchain/logs/<project>/<Debug|Release>.log`; the console shows
progress and the log path. Logs are retained when the build cache is cleaned.
The same commands work with `TheDepths` as the project name.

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

THE DEPTHS Debug builds include the Level Editor, `dmesh_compiler`, asset export, and the in-game F2 mesh inspector. Release builds contain the game and its data only: the game starts fullscreen at the primary monitor's current resolution, and editor, inspector, and export tools are excluded. Debug builds run a project's `export_assets` target when one is registered, without regenerating its saved scene. Release builds stage the existing scenes and full project asset folder, including imported meshes. Save editor changes before building Release to include them in the package. The optional `export_scene` target for THE DEPTHS validates and rewrites the saved scene through its registered scene module. The `-l` option builds and launches the editor with the selected project's modules.

Commands without a project name default to THE DEPTHS. `-c` removes the
toolchain's intermediate build cache, not project packages.

## Build outputs

- Default Debug package: `<project>/<project>-debug/`
- Default Release package: `<project>/<project>-release/`
- With `-s <directory>`: `<directory>/<project>-debug/` or `<directory>/<project>-release/`
- Intermediate build files: `build-toolchain/build/<project>/<Debug|Release>/`

To run the Debug game after a successful build (the build scripts copy the MinGW runtime DLLs beside the executable):

```bat
..\TheDepths\TheDepths-debug\TheDepths.exe
```

Run the packaged Release game with `..\TheDepths\TheDepths-release\TheDepths.exe`.

## THE DEPTHS controls

- `WASD` — Move
- Mouse — Look
- `Shift` — Sprint
- `C` or `Ctrl` — Crouch
- `F` — Toggle headlamp
- Left mouse button — Swing pickaxe / mine ore
- `E` — Call the extraction elevator or ascend when inside the cage
- `M` — Mute or unmute procedural audio
- `F2` — Open the `.dmesh` asset inspector (Debug builds only)
- `Esc` — Pause / release cursor
- `R` — Restart from the end screen

## Asset tools

In Debug builds, `dmesh_compiler` provides reusable mesh conversion/inspection and scene asset export, serialization, validation, and packaging commands. Scene modules supply CPU mesh assets; the compiler writes the `.dmesh` and metadata files. The Blender scripts also export models to `.dmesh`. See [`Engine/Tools/PIPELINE.md`](Engine/Tools/PIPELINE.md) for details.

THE DEPTHS colliders can use either the existing AABB or a mesh-derived `meshFootprint`: indexed mesh triangles are merged into convex pieces with individual vertical bounds. This keeps concave openings clear and lets the player pass below overhead geometry; ray tests use the same pieces.

The Engine's `Scene::LoadFromFile` loads scene XML; call `Scene::LoadAssets` with the extracted package's `assets` directory and an active OpenGL shader to resolve model references and generate serialized grid-ground meshes. See [`Engine/Tools/PIPELINE.md`](Engine/Tools/PIPELINE.md) for a runtime example.

THE DEPTHS loads [`TheDepths/scenes/the_depths.dscene`](TheDepths/scenes/the_depths.dscene) beside its asset directory (or `scene/the_depths.dscene` in an extracted scene package). The saved scene is authoritative: a missing scene is reported rather than silently reconstructed from hardcoded assets. `GridGround` is optional; gameplay spawn positions come from the player, creature, and elevator scene-object transforms. Add a `Navigation` component to a scene object and enable `Walkable` to include its upward-facing mesh triangles in creature pathfinding. Scene implementations register a type with `AbstractScene` and use `amber_register_scene_module` plus `amber_configure_scene_export` to connect their scene module and export profile to the generic compiler; see [`Engine/Tools/PIPELINE.md`](Engine/Tools/PIPELINE.md).
