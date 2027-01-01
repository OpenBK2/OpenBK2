[English](README.md)        [Русский](README_Russian.md)        [中文](README_Chinese.md)        [हिन्दी](README_Hindi.md)        [Español](README_Spanish.md)        [Français](README_French.md)        [Deutsch](README_German.md)        [Português](README_Portuguese.md)        [日本語](README_Japanese.md)        [Bahasa Indonesia](README_Indonesian.md)

[![Build (Windows)](https://github.com/OpenBK2/OpenBK2/actions/workflows/build-windows.yml/badge.svg)](https://github.com/OpenBK2/OpenBK2/actions/workflows/build-windows.yml) [![Build (Linux)](https://github.com/OpenBK2/OpenBK2/actions/workflows/build-linux.yml/badge.svg)](https://github.com/OpenBK2/OpenBK2/actions/workflows/build-linux.yml)

[![Blitzkrieg II Trailer](Blitzkrieg_2.png)](https://www.youtube.com/watch?v=Cw8rA2hvDGg)

The computer game [Blitzkrieg 2](https://en.wikipedia.org/wiki/Blitzkrieg_2) is the second installment of the legendary series of real-time strategy war games, developed by [Nival Interactive](http://nival.com/) and released in 2005.

The game is still available on [Steam](https://store.steampowered.com/app/313500/Blitzkrieg_2_Anthology) and [GOG.com](https://www.gog.com/en/game/blitzkrieg_2_anthology).

In 2025, the game's source code was released under a [special license](LICENSE.md) that prohibits commercial use but is completely open for the game's community, education and research.
Please review the terms of the [license agreement](LICENSE.md) carefully before using it.

## Supported operating systems (native support)
- Windows (both 32 bit and 64 bit)
- Linux

## Online lobby

Run `py -3 scripts/server/local.py --play` on Windows or
`python3 scripts/server/local.py --play` on Linux with Docker and a current game build.
The [Docker server guide](docs/docker-server.md) covers local play, deployment and backups.

## Tech stack

NOTE: all proprietary libraries that the old game binaries depended on were replaced by open source alternatives  

- **Game engine**: Custom 3D "Enigma" engine, mostly written in C++
- **Scripting language**: Lua
- **Animation**: Granny Animation (RAD Game Tools) - from our custom `libgr2` implementation, game also now supports modern GLTF 3D format, keeping Granny as a legacy lib for backwards compatibility
- **Audio**: FLESSD sound system - Open source version of FMOD (based on [SDL3](https://wiki.libsdl.org/SDL3/FrontPage))
- **Video**: [FFMPEG](https://www.ffmpeg.org/) video library
- **Text**: [FreeType](https://freetype.org) renders the UI fonts at the exact size they are drawn at, from open fonts shipped with the game

## New changes

- Old BK2 source code was ported to modern Visual Studio 2026, CMake
- BK2 can now also be compiled as 64 bit app
- Replaced FMOD with FLESSD
- Removed dependence on S3TC lib
- Some new features:
    - Added an option to disable certain techlevels for certain nations in MP
    - Reworked reinforcement inheritance system in MP
    - Fixed the "green team base capping advantage" on neutral bases by introducing the contested base state
    - Player color pallete (HP bars) now supports up to 16 colors (which is also the max possible number of players)

## What is in this repository

- `Complete` — game data and resources
- `Design` — design documents and art resources  
- `Soft` — source code and development tools
- `Sound` — game sound resources
- `Tools` — development and build tools
- `Localizations` — localization files
- `Versions` — different build configurations and testing environments
- `Versions/Temporary/Engine/Sources` — complete game engine source code

---

# Running the game

## Basic launch
1. Navigate to the `Complete/bin/` directory
2. Run the game executable (if available)

---

# Map editor and development tools

## Map editor
- **Location**: `Complete/Editor/`
- **Documentation**: `Design/Manuals/MapEditorManual/`
- **Manual**: `Design/Manuals/MapEditorManual/Final/`
- **FAQ**: `Design/Manuals/MapEditorManual/FAQ/`

## Development tools
- **Maya plugins**: `Tools/MayaScripts/`
- **Texture converters**: `Tools/TexConv.exe`, `Tools/DxTex.exe`
- **Font generator**: `Tools/FontGen.exe`
- **Granny tools**: `Tools/Granny/`

---


# Building the project

See [Contributing.md](https://github.com/OpenBK2/OpenBK2/blob/port/Contributing.md) file.

For support, you can join the [discord](https://discord.gg/unC4RCM9n4) server.

---

## License Information

This project is released under a **special non-commercial license** from NIVAL INTERNATIONAL LTD.

### ✅ What's included and open source:
- **Game engine source code** - Custom license from NIVAL INTERNATIONAL LTD (non-commercial use only)
- ~~**zlib compression library** - zlib License (permissive, commercial use allowed)~~ replaced by [zlib-ng](https://github.com/zlib-ng/zlib-ng)
- **Game scripts, assets, and data** - Custom license from NIVAL INTERNATIONAL LTD (non-commercial use only)


### 📋 Third-party licenses:
- ~~**zlib** (v1.1.3) - Copyright (C) 1995-1998 Jean-loup Gailly and Mark Adler - zlib License~~ replaced by [zlib-ng](https://github.com/zlib-ng/zlib-ng)
- **FreeType** - FreeType License. Portions of this software are copyright © 2026 The FreeType Project (https://freetype.org). All rights reserved.
- **Fonts** in `Versions/Current/Data/Fonts/Files` - SIL Open Font License 1.1, each with its license file beside it: PT Sans (ParaType), Oswald (The Oswald Project Authors), Liberation Sans (Red Hat)

Please review the complete [license agreement](LICENSE.md) before using this code.
