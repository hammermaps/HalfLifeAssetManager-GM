# Vendored MDL tools

Two independent, internally used command line programs. Both are **never linked
into HLAM**; HLAM only starts them as subprocesses, exactly like the map
decompiler under `tools/mapdecompiler`. Their licenses therefore do not affect
HLAM's own license, but the license files have to be shipped next to the
binaries.

## DecompMDL (`tools/mdldec`)

- Upstream: <https://github.com/Toodles2You/halflife-tools>
- Commit: `6372a2453f772fdacc0e1e4d0bb85da47cbfd71f` (2023-10-18)
- Vendored: `src/*.c`, `src/*.h` (renamed directory only), plus
  `upstream_CMakeLists.txt` for reference
- License: Half-Life 1 SDK license (`licenses/LICENSE.HalfLifeSDK.txt`), free for
  non-commercial use with Valve products. Keep the file next to the binary.
- The license text asks for a `third_party_licenses.txt`. Neither this upstream
  nor Valve's own repository (<https://github.com/ValveSoftware/halflife>)
  contains such a file (checked 2026-12-24), so there is nothing to pass on. The
  Id Software notices in the source headers are kept unchanged.
- Local changes: **none to the sources**. The build is our own
  `CMakeLists.txt` because upstream relies on CMake precompiled headers and
  names the target differently (`decompmdl`). Two things a CMake target inside
  HLAM needs: `enable_language(C)` (HLAM's `project()` enables CXX only, and
  without C the `.c` sources are silently dropped) and `AUTOMOC OFF` (the global
  AUTOMOC would add a C++ translation unit to a plain C executable). The sources rely on `src/pch.h`
  providing the base types (`vec3_t`, ...); the CMake target adds it as a
  precompiled header, a plain `gcc` build needs `-include src/pch.h`.
- Function: `.mdl` -> SMD + QC + 8 bit BMPs (also `.spr` and `.wad`/`.bsp`
  extraction). Requires the external texture file (`<name>T.mdl`) and the
  sequence groups (`<name>01.mdl`, ...) next to the model, otherwise it aborts
  with `Not a Valve MDL` while reading the texture file.

Usage as HLAM calls it:

```sh
mdldec <model.mdl> <output directory>
```

The tool writes `<output dir>/<modelname>/`, i.e. the directory is created by
the tool, not by the caller.

## studiomdl (`tools/studiomdl`)

- Upstream: <https://github.com/fnky/studiomdl>
- Commit: `90a285aeea5f850a604be26bf18cf784e385baaf` (see
  `tools/studiomdl/PROVENANCE.md` for the build requirements: `-m32` and
  `-fcommon`, otherwise it segfaults in `WriteTextures`)
- License: Half-Life 1 SDK license, see above.
- Function: QC + SMD -> `.mdl` (the compiler, i.e. the reverse direction).

## Re-sync procedure

1. Check out the upstream commit above into a temporary directory.
2. Copy `src/*.c`, `src/*.h` over `tools/mdldec/src/` (or `src/` of the
   respective tool) - no local modifications exist, so the copy is a plain
   overwrite.
3. Build with `-DHLAM_MDLTOOLS=ON` and run the smoke test described in
   `docs/plan-mdl-tools.md`.
