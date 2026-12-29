# The Protocol FPS: AI prototype

This is an early greybox encounter, not the full game described in the GDD. Reach the green marker at the north end of the map. Placeholder soldiers patrol, use vision and approximate sound clues, share nearby alerts, search, lose track of the player, and return to patrol. Their combat is intentionally basic.

## Run

From the repository root:

```powershell
.\build-toolchain\build.cmd -d TheProtocolFPS
.\TheProtocolFPS\TheProtocolFPS-debug\TheProtocolFPS.exe
```

To run the separate procedural terrain test scene:

```powershell
.\TheProtocolFPS\TheProtocolFPS-debug\TheProtocolFPS.exe --scene TerrainTest.dscene
```

For the low-poly mountain test, run `.\TheProtocolFPS\TheProtocolFPS-debug\TheProtocolFPS.exe --scene MountainTest.dscene`.

For the streamed 4000 × 4000 world, run `.\TheProtocolFPS\TheProtocolFPS-debug\TheProtocolFPS.exe --scene World4000.dscene`.

WASD moves; mouse looks; Shift sprints; Ctrl crouches; left mouse fires; right mouse aims; R reloads; Escape opens the pause menu. Press I to open or close the inventory; Escape also closes it. Select either of the two AK-74M rifles by clicking its inventory slot, or scroll the mouse wheel during gameplay. Each rifle has its own magazine; both use the same reserve, and switching cancels a reload in progress. The world continues running while the inventory is open, but player controls are disabled. Non-weapon slots are placeholders. Use the pause menu's restart button at any time, or restart from the death/completion menu with the button or Enter. F2 displays AI state, clue source, last known area and current destination in Debug builds. Noise and nearby searching are currently communicated with text, not audio.

Inventory entries implement `InventoryItem`; each `WeaponItem` has its own magazine, first-person `SceneObject`, render component, and animator. The hardcoded definitions in `DefaultWeaponLoadout` specify each weapon's model path relative to `assets`, magazine capacity, hip/aim offsets, rotation in radians, scale, and muzzle offset. Models are loaded by path and shared when weapons use the same asset; the selected object's model and animator are rendered in camera space. These viewmodel objects are not added to the world scene. Restart reconstructs the loadout, and item definitions are not yet loaded from XML.

Both player weapons and the soldiers currently use `AK-74M.dmesh`; placeholder enemy bodies, muzzle flashes, and impacts use `greybox_cube.dmesh`. The rifle is drawn at its exported scale, with its barrel toward local negative Z. To use a different player model, update its `WeaponDefinition` asset path and adjust its viewmodel offsets, rotation, scale, and muzzle offset for that mesh. Soldiers continue to use their separate AK-74M model.

The game HUD shows FPS and this process's CPU usage in Debug and Release. CPU includes all game threads and is normalized across logical processors (100% means all logical processors are fully occupied by the game). Both values are averaged over roughly half a second; `--` appears while the first sample is collected.

## Scene editing

Run `build.cmd -l TheProtocolFPS` from `build-toolchain` to edit the scene. Add a Navigation component with Walkable enabled to each ground object that soldiers should use. At scene load, the game builds the engine navigation mesh from those objects and carves out movement-blocking colliders; saving scene changes and restarting the game rebuilds it. Keep `player` and `exit` as named markers. Scenes without sector populations also require `soldier-0` through `soldier-2` and `patrol-0` through `patrol-2`; without walkable objects, their soldiers cannot navigate and a warning is logged. The player and soldier transforms specify ground-level spawn positions; patrol markers specify the second patrol point. The green exit marker is the goal.

Select `TerrainTest.dscene` in the Level Editor and select its `terrain` object to adjust the Terrain component's size, subdivisions, height, frequency, climb, seed, tree count and vegetation count. Height and frequency control the amplitude and spacing of surface variation; climb adds an edge-to-edge height change toward local negative Z (negative values reverse it). Existing saved terrain without a climb value keeps its original shape. The preview regenerates asynchronously; save and restart the game to rebuild navigation. Add a TerrainCollider to the same object to block sight and bullets against the generated surface; its movement and sight flags can be edited independently. Trees and vegetation are deterministic from the seed; tree trunks block movement and sight, while vegetation is decorative. The test game supports one unrotated Terrain component with positive scale. Player and AI gravity follow its surface, and slopes over 60 degrees are excluded from navigation and blocked for walking. Scenes without terrain retain their existing flat movement.

Enable **Mountains** on a Terrain component for seeded low-poly ridges, erosion-shaped gullies, snow, and a winding dirt road. Height sets mountain scale and Frequency controls feature spacing. Road Width controls the road (zero disables it), Snow Line is a fraction of mountain height, and Erosion adjusts the procedural gully strength; it is not a physical erosion simulation. Trees and vegetation avoid the road, steep slopes and snow. Existing scenes retain their original terrain style. The mountain test is a single 120-unit terrain, not a streamed open world; editing terrain requires repositioning scene markers to the new surface.

`World4000.dscene` uses 20 × 20 chunks of 200 units, with a default 192-unit view distance. Chunk geometry and navigation are generated asynchronously and unloaded outside the view distance; chunks intersecting that distance are retained as a whole. In the editor, streaming follows the camera: hold right mouse and use WASD to move, with Shift for faster travel. The terrain's **Chunks Per Side**, **Subdivisions Per Chunk** and **View Distance** controls are editable; tree and vegetation counts are per chunk. Generation uses a dedicated terrain worker mutex and copies of terrain settings, not live editor state.

Terrain trees and grass use shared GPU meshes with per-chunk instance buffers in the game and Level Editor. Placement and tree colliders remain deterministic, and instance buffers are released when chunks unload. The game skips drawing chunks whose terrain and vegetation bounds are outside the camera frustum; this does not change loading, collisions, or enemy activation. It does not yet perform occlusion culling. For single-chunk terrain, a custom shader without `uInstanced` uses the original combined geometry; an instancing-aware shader must use `uInstanced` and a `vec3` offset at vertex attribute location 4.

On streamed terrain, navigation is built for loaded chunks at two-unit resolution and can cross their boundaries; routes do not extend into unloaded chunks. Combining navigation tiles happens on a worker thread. Soldiers pause while a new combined mesh is pending so they cannot follow routes through unloaded terrain; player controls remain active. The game prevents entering a chunk until its visual geometry and tree colliders are ready. GPU uploads still run on the render thread, limited to one visual chunk per update; an individual upload can still cause a stall. Streamed terrain currently requires an unrotated, unit-scale transform, chunk edges aligned to the two-unit navigation grid, and the terrain as the only walkable object.

`World4000.sectors.xml` enables procedurally populated enemy sectors for the matching scene. Each 200 × 200 sector matches a terrain chunk. Its seed selects an approximately equal mix of empty, low (1–2), medium (3–5), and high (6–8) density clusters. Change `seed` in the XML to change the distribution; `sectorSize` must match the terrain chunk size. Debug builds show the current sector's planned density with F2. These generated enemies replace the three authored soldiers in this scene; the other scenes retain their authored soldiers.

Enemies spawn only when their terrain and navigation are ready, on walkable ground away from obstacles and at least 25 units from the player spawn. A sector may contain fewer enemies than planned if it lacks safe terrain; a warning is logged. Soldiers stop simulating outside loaded sectors, and their positions, health, and deaths persist when sectors unload and reload during an encounter. Restarting restores the seeded populations; this state is not saved across game sessions. Sector enemies are generated at runtime and are not visible as editable objects in the Level Editor.

The prototype supports **unrotated AABB colliders**; unsupported collider shapes or rotations fail explicitly at startup. Navigation carving samples walkable geometry at half-unit resolution with a 0.35-unit soldier radius, so narrow passages may be excluded. It uses the highest walkable surface at each sample and does not support overlapping floors. The generated cube asset is included with the project; `ProtocolAssetGenerator` can create it at a new path but refuses to overwrite an existing asset or sidecar.

## Current limits

Combat is placeholder hitscan with basic damage, simple geometric rifles, muzzle flashes, impact sparks, and a red screen flash when the player is hit. Enemies do not yet use authored cover, flank, reload, or have voice/audio assets. Pickups, healing, hunger, hydration, checkpoints, persistent saves, a proper tutorial, and additional regions are not implemented. The encounter is not yet a validated 10–20-minute vertical slice. External playtesting is needed to evaluate fairness, pacing and stealth routes.

## Tests

Build the `ProtocolAITests`, `ProtocolSceneTests`, `ProtocolTerrainTests`, `ProtocolMountainTests`, `ProtocolChunkTests`, `ProtocolStreamingTests`, `ProtocolSectorTests`, `ProtocolPerformanceTests`, `ProtocolGameTests`, and `EditorTerrainStreamingTests` targets in a Debug build. Run `ProtocolAITests.exe`, `ProtocolStreamingTests.exe`, `ProtocolSectorTests.exe`, and `ProtocolPerformanceTests.exe` with no arguments, `ProtocolSceneTests.exe <scene.dscene> <asset-directory>`, `ProtocolTerrainTests.exe <original TerrainTest.dscene>`, `ProtocolMountainTests.exe <original MountainTest.dscene>`, `ProtocolChunkTests.exe <World4000.dscene>`, `ProtocolGameTests.exe <project-data-directory>`, and `EditorTerrainStreamingTests.exe <new-scratch-project-path>`. Streaming, scene and game tests create hidden OpenGL windows.

Run `ProtocolGameTests.exe <project-data-directory> --inventory-only` to exercise inventory, pause, input blocking, and combat while the inventory is open.
