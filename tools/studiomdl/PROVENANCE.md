# studiomdl (Half-Life model compiler)

- Upstream: <https://github.com/fnky/studiomdl>
- Commit: `90a285aeea5f850a604be26bf18cf784e385baaf`
- Vendored: `src/*.c`, `src/*.h`, `src/monsters/*.h` (renamed directory only),
  plus `upstream_Makefile` for reference
- License: Half-Life 1 SDK license (`licenses/LICENSE.HalfLifeSDK.txt`)
- The license text asks for a `third_party_licenses.txt`. Neither this upstream
  nor Valve's own repository (<https://github.com/ValveSoftware/halflife>)
  contains such a file (checked 2026-12-24), so there is nothing to pass on. The
  Id Software notices in the source headers are kept unchanged.
- Local changes to the sources, for 64 bit builds: `write.c` aligns and measures
  with pointers instead of casting them to `int`, `bmpread.c` includes
  `string.h`. Our `CMakeLists.txt` replaces the upstream Makefile and carries
  over its platform defines.

## Build requirements (learned the hard way)

- **Needs `-fcommon`.** The code has tentative definitions in several
  translation units (`numbones`, `attachment`, ...), which GCC >= 10 rejects by
  default.
- POSIX builds need the shims from the upstream Makefile (`SYSTEM_POSIX`,
  `stricmp=strcasecmp`, `_strdup=strdup`, `HAVE_*_H`, ...).

## Function

`studiomdl file.qc` compiles the QC (with its `$body`, `$sequence`, SMD and
texture references) into `<modelname>` and, for external textures, into
`<modelname>T.mdl`. The paths inside the QC are relative to the QC's directory
(`$cd`), and `$modelname valve/models/foo.mdl` means the `valve/models`
directories have to exist - the tool does not create them.

Round trip against DecompMDL (verified):
`agrunt.mdl` -> QC + 3 SMD + 62 BMP -> `studiomdl agrunt.qc` -> `agrunt.mdl`
(184,896 bytes) + `agruntT.mdl` (81,208 bytes).
