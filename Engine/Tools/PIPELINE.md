# THE DEPTHS — Blender → `.dmesh` → Engine Pipeline

**THE DEPTHS** is a first-person low-poly mining horror game built on top of `Engine` with a custom binary mesh format (`.dmesh` v1) and human-readable sidecar XML metadata (`.dmeta.xml`).

## Round-Trip Pipeline

```
Blender (.blend)
   └─► Engine/Tools/blender_export_dmesh.py  ──►  asset.dmesh (binary) + asset.dmeta.xml (XML)
                                                │
Blender (.obj/.fbx/.gltf)                       ▼
   └─► dmesh_compiler --convert       ──►  Engine/Assets/DMeshLoader (DMeshIO::LoadModel)
                                                │
Procedural starter assets                       ▼
   └─► MineLevel::BuildAssets ──► dmesh_compiler --export-assets
```

## Binary Format: `.dmesh` (v1, Little-Endian)

| Section | Size | Fields |
|---|---|---|
| **Header** | 64 bytes | `magic[4]="DMSH"`, `version=1`, `flags`, `submeshCount`, `totalVertexCount`, `totalIndexCount`, `socketCount`, `vertexStride=44`, `boundsMin[3]`, `boundsMax[3]`, `reserved[2]` |
| **Submesh Table** | `96 × submeshCount` | `name[32]`, `materialName[32]`, `indexOffset`, `indexCount`, `boundsMin[3]`, `boundsMax[3]` |
| **Socket Table** | `72 × socketCount` | `name[32]`, `position[3]`, `rotation[3]`, `scale[3]`, `tag` (`0=generic`, `1=light`, `2=spawn`, `3=collider`, `4=interaction`, `5=patrol`) |
| **Vertex Buffer** | `44 × totalVertexCount` | `pos(3f)`, `normal(3f)`, `uv(2f)`, `color(3f)` |
| **Index Buffer** | `4 × totalIndexCount` | `uint32_t` triangle indices (CCW, Y-up) |

Defined in [DMeshFormat.h](../Assets/DMeshFormat.h) with `static_assert` size checks. Coordinate conversion from Blender Z-up to Engine Y-up is `(x, y, z) → (x, z, -y)`.

## Sidecar Metadata: `.dmeta.xml`

Parsed and written by the zero-dependency [XmlParser.h](../Assets/XmlParser.h) / [XmlParser.cpp](../Assets/XmlParser.cpp):

```xml
<?xml version="1.0" encoding="UTF-8"?>
<DepthsAsset format="dmesh" version="1">
  <Info name="ore_vein_gold" mesh="ore_vein_gold.dmesh" category="mineable" author="blender_export_dmesh" />
  <Stats vertices="144" triangles="48" submeshes="2" sockets="2" />
  <Bounds min="-0.800 -0.100 -0.700" max="0.820 1.350 0.720" />
  <Physics solid="true" collider="aabb" tag="ore" />
  <Gameplay mineable="true" maxHits="3" oreValue="1" noiseRadius="24.0" />
  <Materials>
    <Material name="dark_rock" color="0.190 0.190 0.220" emissive="0.000 0.000 0.000" emissiveStrength="0.00" roughness="0.94" />
    <Material name="ore_vein_gold_crystal" color="0.960 0.720 0.180" emissive="0.920 0.620 0.100" emissiveStrength="0.85" roughness="0.22" />
  </Materials>
  <Sockets>
    <Socket name="hit_spark" tag="interaction" pos="0.000 0.680 0.520" rot="0.000 0.000 0.000" scale="1.000 1.000 1.000" />
  </Sockets>
</DepthsAsset>
```

## Using the Pipeline

### 1. From Blender (Add-on or CLI)
- **GUI**: Install `Engine/Tools/blender_export_dmesh.py` in Blender (`Edit → Preferences → Add-ons → Install`), then `File → Export → THE DEPTHS Binary Mesh (.dmesh)`.
- **Headless CLI**:
  ```powershell
  blender --background scene.blend --python Engine/Tools/blender_export_dmesh.py -- --out TheDepths/assets/my_prop.dmesh --category prop
  ```
- **Build starter assets in Blender**:
  ```powershell
  blender --background --python Engine/Tools/blender_build_mine_assets.py -- --out TheDepths/assets
  ```

### 2. From C++ CLI (`dmesh_compiler`)
From the repository root, after building THE DEPTHS in Debug:

```powershell
# Save the assets defined by the registered scene module
.\TheDepths\TheDepths-debug\Engine\Tools\dmesh_compiler.exe --export-assets depths TheDepths\assets

# Serialize a registered scene type into XML and verify it reloads
.\TheDepths\TheDepths-debug\Engine\Tools\dmesh_compiler.exe --export-scene depths TheDepths\assets TheDepths\scenes\the_depths.dscene

# Convert any Blender-exported OBJ/FBX/GLTF to .dmesh + .dmeta.xml
.\TheDepths\TheDepths-debug\Engine\Tools\dmesh_compiler.exe --convert path\to\model.obj TheDepths\assets\model.dmesh prop

# Inspect binary header, submeshes, materials, and sockets
.\TheDepths\TheDepths-debug\Engine\Tools\dmesh_compiler.exe --inspect TheDepths\assets\ore_vein_gold.dmesh

# Byte-for-byte round-trip verification of all assets
.\TheDepths\TheDepths-debug\Engine\Tools\dmesh_compiler.exe --verify-dir TheDepths\assets

# Dump .dmesh back to Wavefront .obj to inspect inside Blender
.\TheDepths\TheDepths-debug\Engine\Tools\dmesh_compiler.exe --dump-obj TheDepths\assets\creature.dmesh creature_roundtrip.obj

# Package a scene definition and all files under its asset directory into one compressed file
.\TheDepths\TheDepths-debug\Engine\Tools\dmesh_compiler.exe --package-scene path\to\scene.dscene TheDepths\assets path\to\scene.dscenepack

# Validate a serialized scene definition
.\TheDepths\TheDepths-debug\Engine\Tools\dmesh_compiler.exe --validate-scene path\to\scene.dscene

# Save and reload a scene to verify its serialization round-trip
.\TheDepths\TheDepths-debug\Engine\Tools\dmesh_compiler.exe --roundtrip-scene path\to\scene.dscene path\to\scene.roundtrip.dscene

# Extract a package for inspection or deployment
.\TheDepths\TheDepths-debug\Engine\Tools\dmesh_compiler.exe --extract-scene path\to\scene.dscenepack extracted_scene
```

`.dscene` files are versioned XML scene descriptions. The engine's `SceneSerializer` can save and load scene objects and registered serializable components; runtime-only components are omitted when saving. `--package-scene` stores that XML file and every regular file in the supplied asset directory recursively in one LZ4-compressed `.dscenepack` archive.

After extracting a package, runtime code can load the scene and bind its assets:

```cpp
std::string error;
if (!scene.LoadFromFile("extracted_scene/scene/the_depths.dscene", &error) ||
    !scene.LoadAssets("extracted_scene/assets", worldShader, &error))
{
    // Surface error to the application's logger or UI.
}
```

`LoadAssets` must run while an OpenGL context is current. It loads and caches referenced `.dmesh` models, generates meshes for `GridGround` components, and assigns the provided shader. Registered scene-specific component types must be registered before `LoadFromFile`.

THE DEPTHS loads `scenes/the_depths.dscene` beside its asset directory, or `scene/the_depths.dscene` from an extracted `.dscenepack`. The saved `.dscene` is authoritative; when it is missing, startup reports an error instead of regenerating a hardcoded scene. `GridGround` is an optional generated-geometry component and is not required by gameplay. Player, creature, and elevator spawn positions come from their scene-object transforms. A `Navigation` component with `Walkable` enabled contributes the object's upward-facing mesh triangles to creature pathfinding; without marked walkable objects, the scene still loads and creature path queries return no route. Gameplay still requires `creature`, `elevator-cage`, `elevator-door`, and `pickaxe-viewmodel` objects.

Scene implementations derive from `AbstractScene` and register a factory by type name. Their `BuildAssets` method returns CPU mesh data and metadata; `dmesh_compiler --export-assets <scene_type> <out_dir>` writes the `.dmesh` and `.dmeta.xml` files. The compiler's `--export-scene <scene_type> <asset_dir> <out.dscene>` builds, saves, and reloads the registered scene implementation; scene construction, objects, and colliders come from that implementation's `Build` method. Game projects connect their module sources and default export using shared CMake helpers:

```cmake
set(MY_GAME_SCENE_MODULE
    src/GameScene.cpp
    src/GameSceneModule.cpp
)
amber_register_scene_module(dmesh_compiler "${CMAKE_CURRENT_SOURCE_DIR}/src"
    ${MY_GAME_SCENE_MODULE}
)
amber_configure_scene_export(
    my_game
    "${CMAKE_CURRENT_SOURCE_DIR}/assets"
    "${CMAKE_CURRENT_SOURCE_DIR}/scenes/main.dscene"
)
```

The scene module registers its scene factory and custom serializable component factories; its sources are linked into `dmesh_compiler`, not embedded in the compiler implementation. These tool targets are configured for Debug builds. `cmake --build <build_dir> --target export_assets` asks the module for its CPU assets and saves them without modifying the `.dscene`. The separate `export_scene` target depends on `export_assets`, then loads and validates the saved scene and writes it to the configured path; it does not reconstruct scene objects from C++ hardcoding. Normal Debug builds run only `export_assets`, so saved Level Editor scene changes are preserved. Release builds exclude the compiler/editor and do not export assets or scenes. THE DEPTHS currently registers as `depths`; other projects can provide their own `BuildAssets` implementation and scene module without changing `Engine/Tools/dmesh_compiler.cpp` or `Engine/Tools/CMakeLists.txt`.

`Collider` and `MineCollider` support `shape="aabb"` (default) and `shape="meshFootprint"`. The latter merges adjacent projected mesh triangles into convex pieces and retains a vertical range per piece. Movement tests the player's circle and height against those pieces, while ray tests use the same decomposed shape. This avoids one whole-object convex hull filling doorways or other concave openings. Keep AABBs for grid walls.

## Level Editor

From `build-toolchain`, run `build.cmd -l TheDepths` (or `./build.sh -l TheDepths`) to build and launch the ImGui Level Editor for that project. It enumerates `.dscene` files under `<project>/scenes`, displays every scene object in the hierarchy, loads its render assets from `<project>/assets`, and lets you edit position, rotation, scale, and visibility. The player spawn appears as a labeled viewport marker even though it has no render mesh; select `player` in the hierarchy to edit its Transform. The Inspector's `Add Component` list is populated from registered serializable component factories and prevents duplicate component types on an object. Component classes can expose editable fields through the engine's generic `GetEditorProperties` descriptors, so custom components do not require type-specific code in the editor. Render, Collider, GridGround, Navigation, and THE DEPTHS light/ore components have editable properties; enable `Walkable` on Navigation components to use an object's upward-facing mesh surfaces for pathfinding. GridGround cells and settings rebuild the generated mesh after editing ends.

Click an object in the viewport to select it; use the Move/Rotate/Scale gizmo buttons or `W`/`E`/`R` to choose a mode, then drag an axis or the center handle (Move/Scale) to transform it. `Show Colliders` toggles collider wireframes in the viewport; mesh-footprint colliders are drawn from their simplified mesh hull and AABB colliders from their bounds. The `Project Meshes` section can add any `.dmesh` under `<project>/assets` to the scene, or `Import .dmesh...` copies a selected mesh file (and an available `.dmeta.xml` sidecar) into the project assets before adding it as a new scene object with Transform, Render, and a mesh-footprint Collider component. `Refresh Assets` rescans the directory. `Remove Selected Object` removes the selected object from the scene after confirmation, without deleting its asset file.

Mesh reading, collider preparation, grid generation, imports, and asset scans run on worker threads. Scene objects remain editable while assets load; completed meshes are uploaded to OpenGL on the editor thread. The Inspector shows pending work and retains asset errors. Saving waits for pending imports so that imported objects are not omitted. Switching scenes cancels pending work; if an import finishes copying during the switch, its files remain in the project assets and the editor reports their location. `Save Scene` or Ctrl+S writes changes back to the open XML file. To carry editor changes into the packaged Release game, save the scene and rebuild with `build.cmd -r TheDepths`; Release includes the game, scene, and assets, but no development tools. In Release, the game uses the primary monitor's current resolution in fullscreen.

For the focused loader tests, build the Debug `EditorAssetLoaderTests` target and run the resulting executable with a path to a new scratch directory. The test removes that directory on success.

For a named project, use `build.cmd -p MyGame` to create the starter, then
`build.cmd -l MyGame` to edit its scene and `build.cmd -r MyGame` to package it
under `MyGame/MyGame-release/`. Add `-s <directory>` to choose another output
parent. The Bash wrapper accepts the same options.

### 3. Inside THE DEPTHS (`TheDepths\TheDepths-debug\TheDepths.exe`)
In Debug builds, press **`F2`** at any time (title screen, pause menu, or in-game) to open the live **`.dmesh` / XML Asset Inspector** with:
- Orbit/zoom preview of every loaded `.dmesh` asset
- Wireframe, AABB collider bounds, and socket marker overlays
- Live readout of binary header flags, vertex/triangle counts, XML material swatches, gameplay tags, and sockets

## Controls (THE DEPTHS)
- `WASD` — Move
- `Mouse` — Look
- `Shift` — Sprint (fast, loud)
- `C` / `Ctrl` — Crouch (quiet, harder to spot)
- `F` — Toggle headlamp (OFF reduces creature sight range)
- `Left Click` — Swing pickaxe / mine targeted ore vein
- `E` — Call extraction elevator / ascend when inside cage
- `M` — Mute / unmute procedural audio
- `F2` — Toggle `.dmesh` / XML Asset Pipeline Inspector (Debug only)
- `Esc` — Pause / release cursor
- `R` — Restart on end screen
