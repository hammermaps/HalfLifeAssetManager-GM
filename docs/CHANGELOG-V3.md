# Changelog for Version 3

[< Back to CHANGELOG](CHANGELOG.md)

## Changes in V3.1.0 (unreleased)

### New features

* PXPK packages can store entries with LZ4 (`LZ4 (loads faster)` next to `Compress entries on save`); packages with LZ4 entries keep that method when saved
* The BSP viewer draws faces whose textures are only stored in a WAD file. The pixels come from the WADs next to the
  map, in the directory above, named by the map or in the configured game directories; missing textures are drawn as
  a checkerboard. Before, such maps were shown empty
* PrimeXT maps that are packed with LZ4 (`pxlz4`, `pxrad -lz4`) can be opened and decompiled
* Half-Life BSP files (`.bsp`, version 30 and version 29 Alpha) can be opened read-only: overview with the header's lump table and reader warnings, entity tree with key/values, and texture list with dimensions, mip level count and masked flag
* Map decompilation: the Half-Life Unified SDK Map Decompiler is bundled and can be started from `Asset > Decompile Map...` and `Tools > Half-Life Map` (single map, whole folder, cancel), with all decompiler options, live log output and a `_generated.wad` for embedded textures
* 3D BSP viewer in the `Viewer` tab: world geometry with textures, additive
  lightmaps, sky surfaces and transparent liquids, camera starting at
  `info_player_start`. Textures use the palette of the user's own WAD3 files
  (each miptex's embedded palette is used, `gfx/palette.lmp`/WAD3 as fallback);
  free-look camera with mouse look and W/A/S/D movement (Q/E or Ctrl/Space for
  up/down, Shift to move faster)
* Tool textures such as `AAATRIGGER` and `ORIGIN` are drawn at 40 % opacity in a
  separate blended pass; the engine hides those brushes entirely
* Clicking a brush in the 3D view selects it: the picked face is tinted orange,
  the rest of the brush blue, and a side panel lists the entity (class,
  targetname, all key values) as well as the face (texture, size, flags,
  distance)
* Entity icons for everything that has no brush geometry (monsters, items,
  lights, triggers, path nodes, ...): colour-coded diamonds of constant screen
  size that ignore depth, clickable like brushes. Entities with an editor icon
  in `sprites.pak` (`sprites/light.spr`, `sprites/camera.spr`, `trigger_*`, ...)
  are drawn with that icon instead
* Studio models referenced by entities are rendered in the 3D view (sequence 0,
  frame 0, shared decoded model per file); the entity icon is skipped where a
  model is drawn
* Vendored MDL tools (`tools/mdldec`, `tools/studiomdl`): DecompMDL turns models
  into SMD/QC/bitmaps, studiomdl compiles QC back into a model. Built with
  `HLAM_MDLTOOLS=ON`, shipped next to the application as separate programs
* New `Models` tab lists the studio models (.mdl) the entities reference with
  header name, bone/sequence/body-part counts and load status; monster classes
  without a `model` key fall back to the engine's standard model
  (`monster_zombie` → `models/zombie.mdl`, ...)
* New `Sprites` tab lists every sprite the entities reference (thumbnail, size,
  frame count, load status), and the sprites are drawn in the viewer as
  camera-facing billboards (additive for `SPR_ADDITIVE`). Multi-frame sprites are
  animated on the scene clock; the entity `framerate` key overrides the sprite's
  own intervals and `SPR_RANDOM` sprites get an individual start phase
* New options page `Tools > Map Decompiler` for the decompiler program path and the default decompiler options
* New options page `Tools > Model Tools` for the paths of the bundled DecompMDL decompiler and the studiomdl compiler, with automatic detection of the bundled copies
* `StudioModel > Decompile Model...` and `Compile Model...` in the Tools menu (and `Decompile Model...` in the StudioModel asset menu) run the bundled model tools in a dialog with live output, an output directory and cancel support

### Bug fixes

* Fixed a crash when the first asset opened was a WAD, sprite, PAK or BSP file: the StudioModel provider read the "show controls bar/timeline/edit controls" actions without checking that they exist, and those actions are only created when its own asset menu is populated. It now falls back to the persisted settings.

### Project changes

* Vendored `tools/mapdecompiler/` (GPL-2.0-only, .NET 10, target framework raised from net6.0). Built and shipped as a separate program, never linked into Asset Manager; `tools/mapdecompiler/PROVENANCE.md` records the upstream commit, the patch set and the re-sync procedure
* New CMake options `HLAM_MAPDECOMPILER` (default `OFF`) and `HLAM_MAPDECOMPILER_GUI`; the tool is published into `tools/mapdecompiler` next to the executable and installed with it
* New read-only BSP reader (`src/hlam/formats/bsp/`) and BSP provider (`src/hlam/plugins/halflife/bsp/`)
* Two new standalone regression tests: `tests/bsp_test.cpp` and `tests/mapdecompiler_args_test.cpp`

## Changes in V3.0.0

### Installer changes

* Properly convert slashes to backslashes in file type registration to fix file type associations not working properly
* Added progid to avoid use of autogenerated id in file type associations

### Bug fixes

* Set the locale to `en_US` to match game behavior. This fixes numeric input widgets not accepting the same inputs as the game and other tools
* Fixed mirror model not accounting for ground height
* Fixed shadow height not matching ground height. The shadow is now rendered on the ground if the ground is below the model origin, matching the game's behavior
* Always render the ground after main scene to match original behavior. This fixes the ground sometimes changing transparency when changing camera angles
* Fixed importing texture with different dimensions breaking UV coordinates when the model has multiple skins used on the same mesh
* Fixed Transparent Screenshots setting not saving correctly
* Fixed texture filter settings not syncing properly when loaded
* Draw scene in separate framebuffer with transparent black background to avoid background color bleeding through when Transparent Screenshots are enabled
    * **Note**: this bug fix requires the use of OpenGL framebuffers. In OpenGL version 2.1 this is provided as an extension. If your driver does not support framebuffers then the Transparent Screenshots feature will be disabled
* Removed alpha channel from main OpenGL window. This fixes the content behind the program window showing when certain 3D elements are rendered when running in a virtual machine

### User interface changes

* Excluded Qt diagnostics output from messages panel by default

### Project changes

* Added Linux version
* Updated Github Actions to use Node.js 20-based versions
* Added CPack configuration to enable the creation of Debian packages on Linux. See [README.md](../README.md) for more information
