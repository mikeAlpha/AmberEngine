# THE DEPTHS — Blender → `.dmesh` → Engine Pipeline

**THE DEPTHS** is a first-person low-poly mining horror game built on top of `Engine` with a custom binary mesh format (`.dmesh` v1) and human-readable sidecar XML metadata (`.dmeta.xml`).

## Round-Trip Pipeline

```
Blender (.blend)
   └─► Tools/blender_export_dmesh.py  ──►  asset.dmesh (binary) + asset.dmeta.xml (XML)
                                                │
Blender (.obj/.fbx/.gltf)                       ▼
   └─► dmesh_compiler --convert       ──►  Engine/Assets/DMeshLoader (DMeshIO::LoadModel)
                                                │
Procedural starter assets                       ▼
   └─► dmesh_compiler --generate-depths    OpenGL 3.3 Core Rendering + F2 Inspector
```

## Binary Format: `.dmesh` (v1, Little-Endian)

| Section | Size | Fields |
|---|---|---|
| **Header** | 64 bytes | `magic[4]="DMSH"`, `version=1`, `flags`, `submeshCount`, `totalVertexCount`, `totalIndexCount`, `socketCount`, `vertexStride=44`, `boundsMin[3]`, `boundsMax[3]`, `reserved[2]` |
| **Submesh Table** | `96 × submeshCount` | `name[32]`, `materialName[32]`, `indexOffset`, `indexCount`, `boundsMin[3]`, `boundsMax[3]` |
| **Socket Table** | `72 × socketCount` | `name[32]`, `position[3]`, `rotation[3]`, `scale[3]`, `tag` (`0=generic`, `1=light`, `2=spawn`, `3=collider`, `4=interaction`, `5=patrol`) |
| **Vertex Buffer** | `44 × totalVertexCount` | `pos(3f)`, `normal(3f)`, `uv(2f)`, `color(3f)` |
| **Index Buffer** | `4 × totalIndexCount` | `uint32_t` triangle indices (CCW, Y-up) |

Defined in [DMeshFormat.h](../Engine/Assets/DMeshFormat.h) with `static_assert` size checks. Coordinate conversion from Blender Z-up to Engine Y-up is `(x, y, z) → (x, z, -y)`.

## Sidecar Metadata: `.dmeta.xml`

Parsed and written by the zero-dependency [XmlParser.h](../Engine/Assets/XmlParser.h) / [XmlParser.cpp](../Engine/Assets/XmlParser.cpp):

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
- **GUI**: Install `Tools/blender_export_dmesh.py` in Blender (`Edit → Preferences → Add-ons → Install`), then `File → Export → THE DEPTHS Binary Mesh (.dmesh)`.
- **Headless CLI**:
  ```powershell
  blender --background scene.blend --python Tools/blender_export_dmesh.py -- --out TheDepths/assets/my_prop.dmesh --category prop
  ```
- **Build starter assets in Blender**:
  ```powershell
  blender --background --python Tools/blender_build_mine_assets.py -- --out TheDepths/assets
  ```

### 2. From C++ CLI (`dmesh_compiler`)
```powershell
# Generate the full 12-asset low-poly mine library
.\build\Tools\dmesh_compiler.exe --generate-depths TheDepths\assets

# Convert any Blender-exported OBJ/FBX/GLTF to .dmesh + .dmeta.xml
.\build\Tools\dmesh_compiler.exe --convert path\to\model.obj TheDepths\assets\model.dmesh prop

# Inspect binary header, submeshes, materials, and sockets
.\build\Tools\dmesh_compiler.exe --inspect TheDepths\assets\ore_vein_gold.dmesh

# Byte-for-byte round-trip verification of all assets
.\build\Tools\dmesh_compiler.exe --verify-dir TheDepths\assets

# Dump .dmesh back to Wavefront .obj to inspect inside Blender
.\build\Tools\dmesh_compiler.exe --dump-obj TheDepths\assets\creature.dmesh creature_roundtrip.obj
```

### 3. Inside THE DEPTHS (`build\TheDepths\TheDepths.exe`)
Press **`F2`** at any time (title screen, pause menu, or in-game) to open the live **`.dmesh` / XML Asset Inspector** with:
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
- `F2` — Toggle `.dmesh` / XML Asset Pipeline Inspector
- `Esc` — Pause / release cursor
- `R` — Restart on end screen
