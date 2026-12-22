# Provenance

Vendored third-party source. Do not edit unless the change is recorded here.

## Origin

- Project: Half-Life Unified SDK Map Decompiler
- Upstream: <https://github.com/twhl-community/HalfLife.UnifiedSdk.MapDecompiler>
- Commit: `23e2adbcd74f702ede979725393c308c7d71a504` ("Point links to twhl-community", 2024-01-15)
- Taken over: 2026-12-22 by the HLAM fork (`hammermaps/HalfLifeAssetManager-GM`)
- Files: 83 (4 projects, solution, README, 3 license files, upstream `.gitignore`)
- Licenses: `LICENSE` (GPL-2.0-only), `Sledge_LICENSE` (BSD-3-Clause),
  `Sledge_Formats_LICENSE` (MIT)

The tree was extracted with `git archive 23e2adb`, so it matches the commit and
not the upstream working tree. That working tree reported every file as modified
with "0 insertions, 0 deletions" — a `core.autocrlf` checkout artifact, not local
work. All blobs are LF; only `…GUI/Assets/avalonia-logo.ico` contains CR bytes
(binary).

## Local patches

Keep this list minimal and limited to manifest lines, so an upstream re-sync is a
file copy plus a re-apply instead of a merge.

1. `HalfLife.UnifiedSdk.MapDecompiler/*.csproj` and
   `HalfLife.UnifiedSdk.MapDecompiler.Jobs/*.csproj`,
   `HalfLife.UnifiedSdk.MapDecompiler.CmdLine/*.csproj`,
   `HalfLife.UnifiedSdk.MapDecompiler.GUI/*.csproj`:
   `<TargetFramework>net6.0</TargetFramework>` → `net10.0`.
   Reason: no net6.0 targeting pack in the toolchain; net10.0 is the LTS line
   used by the workspace. Verified: the whole solution builds unchanged
   otherwise (`dotnet build -c Release`, 5 projects, 0 errors).

No source file of any project was modified.

## Not built by HLAM

`HalfLife.UnifiedSdk.MapDecompiler.GUI` (Avalonia 11) is taken over for
completeness but is not built, installed or shipped unless
`-DHLAM_MAPDECOMPILER_GUI=ON` is passed to CMake. HLAM is the user interface for
this tool; a second GUI would only duplicate it. The GUI also pulls
`Tmds.DBus.Protocol` 0.15.0 through Avalonia, which currently reports a known
high-severity advisory — another reason to keep it out of the shipped set.

## Re-sync procedure

```sh
# from a checkout of the upstream repository at the desired commit
git archive <commit> | tar -x -C <this-repo>/tools/mapdecompiler
# then re-apply patch 1 (TargetFramework lines) for every .csproj that is built
grep -rl 'net6.0' tools/mapdecompiler --include=*.csproj | xargs sed -i \
  's|<TargetFramework>net6.0</TargetFramework>|<TargetFramework>net10.0</TargetFramework>|'
```

Update this file with the new commit hash afterwards.

## Why vendored instead of a submodule

Upstream is effectively inactive, the source is small (66 `.cs` files, 6022
lines, 4635 of them in the projects that are built), and the tool is GPL-2.0-only
while HLAM is not; keeping the source in-tree makes the license boundary
explicit and the build reproducible without a second clone.
