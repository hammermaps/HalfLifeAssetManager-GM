# Third Party Dependencies

Asset Manager would not have been possible without both the tools and libraries that were used in its construction, as well as the many people who helped and contributed to make it the program it is today.

## 3rd Party Credits

The following libraries and components are incorporated into Asset Manager, listed here in no particular order. Thanks go out to the developers and contributors behind each of these libraries who generously donated their work to other free projects!

* [Half-Life SDK](https://github.com/ValveSoftware/halflife) - Half Life 1 SDK Copyright© Valve Corp.

Original model viewer code, model file format definitions.

> **Note**
> This is not a permissive license.

See the [Half-Life SDK license](https://github.com/ValveSoftware/halflife/blob/master/LICENSE) for more information.

* [fmtlib](https://github.com/fmtlib/fmt) - Copyright (c) 2012 - present, Victor Zverovich, distributed under the MIT license.

String formatting in log messages.

* [spdlog](https://github.com/gabime/spdlog) - Copyright (c) 2016 Gabi Melman, distributed under the MIT license.

Used for message logging.

* [OpenGL Mathematics](https://github.com/g-truc/glm) - Copyright (c) 2005 - G-Truc Creation, distributed under the MIT license.

Vector mathematics and interaction with OpenGL APIs.

* [OpenAL Soft](https://github.com/kcat/openal-soft) - Copyright (c) 2015, Archontis Politis, Copyright (c) 2019, Anis A. Hireche, Copyright (c) 2019, Christopher Robinson, distributed under the BSD 3-Clause.

Used for audio playback.

* [libnyquist](https://github.com/ddiakopoulos/libnyquist) - Copyright (c) 2019, Dimitri Diakopoulos, distributed under the BSD 2-Clause "Simplified" License.

Used for audio file decoding.

Dependencies included by libnyquist can be found [here](https://github.com/ddiakopoulos/libnyquist/blob/master/COPYING).

* [Half-Life Unified SDK Map Decompiler](https://github.com/twhl-community/HalfLife.UnifiedSdk.MapDecompiler) - Copyright (c) Sam Vanheer and contributors, distributed under the GNU General Public License version 2.0 only.

Vendored source under `tools/mapdecompiler/`, built as a separate program that HLAM
starts as a child process (`HLAM_MAPDECOMPILER` CMake option, off by default). It
is not linked into HLAM and does not change the license of this program. Its own
license files (`LICENSE`, `Sledge_LICENSE`, `Sledge_Formats_LICENSE`) and
`PROVENANCE.md` ship with the tool. The decompiler's algorithms are derived from
Quake 3's GPLv2 `bspc`; Sledge code is BSD-3-Clause, Sledge.Formats is MIT.

* [Qt](https://www.qt.io/) - Copyright 2023 The Qt Company Ltd, distributed under the GNU Lesser General Public License (LGPL) version 2.1.

Used for the user interface and configuration files.

## Contributors

* [Joël Troch](https://github.com/JoelTroch)
* [Nico](https://github.com/incognico)
* [Marc-Antoine Lortie](https://github.com/malortie)
