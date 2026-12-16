## DISCLAIMER AI USAGE.
This was coded with heavy use of Gemini 4 Neon. All the libraries used and listed below deserve the real credit. I'm a developer who had never used AI before this and built this as an experiment because current job postings all require using it, and it felt like a project that could help the community while letting me learn something by using it. I don't support using generative AI for artistic purposes at all. Whether for generating images, video, audio, or any artistic work.

## Nintendo 3DS Port

> **Note:** This `master` branch tracks **Godot 4.9-dev** (active development). If you want the **stable Godot 4.8** Nintendo 3DS port, use the [`4.8-3ds-p`](https://github.com/EvilNeboa/godot-3ds/tree/4.8-3ds-p) branch instead.

This fork adds a Nintendo 3DS homebrew platform backend (`platform/3ds/`) powered by `libctru`, `citro3d`, and `citro2d`.

### Prebuilt Releases (Quick Start — No Compilation Needed)

Prebuilt editors for **Linux**, **Windows**, and **macOS** (with `3dsxtool` and `smdhtool` bundled and auto-detected) plus the shared Nintendo 3DS export templates (`.tpz`) are published on the [Releases](https://github.com/EvilNeboa/godot-3ds/releases) page:

1. Download the **Editor** archive for your OS (`linux.x86_64.zip`, `win64.zip`, or `macos.universal.zip`) and the shared **`export_templates.tpz`**.
2. Extract the Editor archive (keep the `tools/` folder next to the editor executable; on **macOS**, run `xattr -cr Godot-3DS.app` if Gatekeeper blocks the unsigned app on first launch).
3. In Godot, open **Editor → Manage Export Templates → Install from File...** and select the `.tpz` file.
4. Open **Project → Export → Add... → Nintendo 3DS**, select your **Template Profile** (`3D Complete`, `3D Simple`, `2D Complete`, or `2D Simple`), and click **Export Project** to generate a `.3dsx`.

No devkitPro installation or Editor Settings configuration is required when using the prebuilt releases.

### Building from Source — Extra Dependencies

In addition to [Godot's standard build dependencies](https://docs.godotengine.org/en/latest/engine_details/development/compiling/) (Python 3, SCons, and a host C++ compiler), building the Nintendo 3DS export templates and exporting `.3dsx` packages requires **devkitPro** with the **`3ds-dev`** package group (which provides `devkitARM`, `libctru`, `citro3d`, `citro2d`, `picasso`, and `3dstools`).

Follow the official [devkitPro Getting Started](https://devkitpro.org/wiki/Getting_Started) and [devkitPro pacman](https://devkitpro.org/wiki/devkitPro_pacman) guides to install devkitPro's standalone package manager (`dkp-pacman`, which works across Linux distributions — Debian, Ubuntu, Fedora, openSUSE, etc. — and macOS; it is separate from Arch's system `pacman`):

- **Linux (Debian, Ubuntu, Fedora, etc.) & macOS:** Install devkitPro's `dkp-pacman` (`.deb` / installer script on Linux, `.pkg` on macOS) and run:
  ```bash
  sudo dkp-pacman -S 3ds-dev
  ```
- **Arch Linux:** Add the devkitPro repository to `/etc/pacman.conf` as documented on the [devkitPro pacman wiki](https://devkitpro.org/wiki/devkitPro_pacman) and run:
  ```bash
  sudo pacman -S 3ds-dev
  ```
- **Windows:** Run the [devkitPro Graphical Installer](https://github.com/devkitPro/installer/releases) and select **3DS Development** during setup.
- **Environment variables:** Ensure `DEVKITPRO` (e.g. `/opt/devkitpro`, `~/devkitpro`, or `C:/devkitPro`) and `DEVKITARM` (`$DEVKITPRO/devkitARM`) are set, or pass `devkitpro_path=/path/to/devkitpro` directly to SCons.

### Building the Godot Editor (with 3DS Export Support)

- **Linux:**
  ```bash
  scons platform=linuxbsd target=editor -j$(nproc)
  ```
- **macOS:**
  ```bash
  scons platform=macos target=editor -j$(sysctl -n hw.ncpu)
  ```
- **Windows:**
  ```cmd
  scons platform=windows target=editor -j%NUMBER_OF_PROCESSORS%
  ```

### Building Nintendo 3DS Export Templates

Four SCons profiles are provided under `platform/3ds/`. Use `target=template_debug` (includes bottom-screen debug console output) or `target=template_release` (smaller, optimized for distribution):

- **2D Simple** (lightweight 2D + 2D physics; no advanced GUI, no FreeType/MSDF/Brotli/SVG — bitmap `.fnt` fonts):
  ```bash
  scons platform=3ds profile=platform/3ds/3ds_2d_simple_profile.py target=template_release -j$(nproc)
  ```
- **3D Simple** (lightweight 2D + 3D + 3D physics; no CSG, no advanced GUI or vector text):
  ```bash
  scons platform=3ds profile=platform/3ds/3ds_3d_simple_profile.py target=template_release -j$(nproc)
  ```
- **2D Complete** (2D + advanced GUI, FreeType, MSDF, Brotli default font, SVG, deprecated APIs):
  ```bash
  scons platform=3ds profile=platform/3ds/3ds_2d_profile.py target=template_release -j$(nproc)
  ```
- **3D Complete** (full 2D + 3D + 3D physics + CSG + advanced GUI + text):
  ```bash
  scons platform=3ds profile=platform/3ds/3ds_3d_profile.py target=template_release -j$(nproc)
  ```

*(On Windows replace `-j$(nproc)` with `-j%NUMBER_OF_PROCESSORS%`; on macOS use `-j$(sysctl -n hw.ncpu)`.)*

Compiled templates are written to `bin/godot.3ds.template_<debug|release>.arm32.nothreads.elf` (alongside a standalone `.3dsx`). When exporting from the Godot Editor with RomFS embedding enabled, select the `.elf` file as the **Custom Template** and make sure `3dsxtool` and `smdhtool` (from `3dstools`) are available via `DEVKITPRO` or **Editor Settings → Export → 3DS → 3dsxtool Path**.

### Project Setup (Screen Resolution & Bottom Touchscreen)

Things that work: rendering on both screens, touch controls, 2D and 3D rendering, mesh animations, environment, basic lighting (directional light), general controls, text fonts...

#### 1. Setting the Window Resolution

The Nintendo 3DS has two screens with different native resolutions:
- **Top screen (main window):** `400 × 240`
- **Bottom screen (touchscreen):** `320 × 240`

For 1:1 pixel-accurate rendering and best performance on the main (top) screen, configure your project in **Project Settings → Display → Window → Size**:
- **Viewport Width:** `400`
- **Viewport Height:** `240`

*(If your game targets a larger base resolution, configure **Stretch → Mode** to `canvas_items` or `viewport` and **Stretch → Aspect** to `keep` / `expand` so Godot scales it into the `400 × 240` top screen.)*

#### 2. Rendering on the Bottom Screen & Handling Touch Input

By default, only the top screen renders Godot's main viewport (in `template_debug`, the bottom screen displays the debug log console). To render Godot scenes/UI on the **320 × 240 bottom screen**:

1. Disable embedded subwindows in **Project Settings → Display → Window → Subwindows**:
   - Uncheck **Embed Subwindows** (`display/window/subwindows/embed_subwindows = false`).
2. Add a **`Window`** node to your scene and configure it as a native secondary window:
   - **`size`**: `Vector2i(320, 240)`
   - **`force_native`**: `true`
   - **`visible`**: `true`
3. Put any 2D/UI (or 3D) nodes you want on the bottom screen as children of that `Window`. The first native subwindow automatically binds to the 3DS bottom screen (only one secondary native window is supported).

**Touchscreen input:**
- Stylus touches generate standard Godot `InputEventScreenTouch` and `InputEventScreenDrag` events (finger index `0`, coordinates in `0..319 × 0..239`).
- When the bottom-screen `Window` is active, touch events are automatically routed to it; otherwise they are dispatched to the main window.
- For UI nodes (`Button`, `Slider`, etc.) or mouse-based scripts to respond to the stylus automatically, enable **Project Settings → Input Devices → Pointing → Emulate Mouse From Touch** (`input_devices/pointing/emulate_mouse_from_touch = true`).


### Nintendo 3DS Toolchain & Library Credits

This port builds on top of the open-source [devkitPro](https://devkitpro.org/) Nintendo 3DS ecosystem (see [COPYRIGHT.txt](COPYRIGHT.txt) for full license texts):

- **[libctru](https://github.com/devkitPro/libctru)**, **[citro3d](https://github.com/devkitPro/citro3d)**, and **[citro2d](https://github.com/devkitPro/citro2d)** — Zlib License (linked into 3DS export templates).
- **[picasso](https://github.com/devkitPro/picasso)** — MIT/Expat License (external PICA200 shader assembler used at build time).
- **[3dstools](https://github.com/devkitPro/3dstools)** (`3dsxtool`, `smdhtool`) — GPL-3.0 License (external packaging tools invoked at build/export time, not linked into engine binaries).
- **[devkitARM](https://devkitpro.org/)** — GCC/binutils/newlib cross-compilation toolchain.

---

# Godot Engine

<p align="center">
  <a href="https://godotengine.org">
    <img src="misc/logo/logo_outlined.svg" width="400" alt="Godot Engine logo">
  </a>
</p>

## 2D and 3D cross-platform game engine

**[Godot Engine](https://godotengine.org) is a feature-packed, cross-platform
game engine to create 2D and 3D games from a unified interface.** It provides a
comprehensive set of [common tools](https://godotengine.org/features), so that
users can focus on making games without having to reinvent the wheel. Games can
be exported with one click to a number of platforms, including the major desktop
platforms (Linux, macOS, Windows), mobile platforms (Android, iOS), as well as
Web-based platforms and [consoles](https://godotengine.org/consoles).

## Free, open source and community-driven

Godot is completely free and open source under the very permissive [MIT license](https://godotengine.org/license).
No strings attached, no royalties, nothing. The users' games are theirs, down
to the last line of engine code. Godot's development is fully independent and
community-driven, empowering users to help shape their engine to match their
expectations. It is supported by the [Godot Foundation](https://godot.foundation/)
not-for-profit.

Before being open sourced in [February 2014](https://github.com/godotengine/godot/commit/0b806ee0fc9097fa7bda7ac0109191c9c5e0a1ac),
Godot had been developed by [Juan Linietsky](https://github.com/reduz) and
[Ariel Manzur](https://github.com/punto-) for several years as an in-house
engine, used to publish several work-for-hire titles.

![Screenshot of a 3D scene in the Godot Engine editor](https://raw.githubusercontent.com/godotengine/godot-design/master/screenshots/editor_tps_demo_1920x1080.jpg)

## Getting the engine

### Binary downloads

Official binaries for the Godot editor and the export templates can be found
[on the Godot website](https://godotengine.org/download).

### Compiling from source

[See the official docs](https://docs.godotengine.org/en/latest/engine_details/development/compiling)
for compilation instructions for every supported platform.

## Community and contributing

Godot is not only an engine but an ever-growing community of users and engine
developers. The main community channels are listed [on the homepage](https://godotengine.org/community).

The best way to get in touch with the core engine developers is to join the
[Godot Contributors Chat](https://chat.godotengine.org).

To get started contributing to the project, see the [contributing guide](CONTRIBUTING.md).
This document also includes guidelines for reporting bugs.

## Documentation and demos

The official documentation is hosted on [Read the Docs](https://docs.godotengine.org).
It is maintained by the Godot community in its own [GitHub repository](https://github.com/godotengine/godot-docs).

The [class reference](https://docs.godotengine.org/en/latest/classes/)
is also accessible from the Godot editor.

We also maintain official demos in their own [GitHub repository](https://github.com/godotengine/godot-demo-projects)
as well as the [Asset Store](https://store.godotengine.org/).

There are also a number of other
[learning resources](https://docs.godotengine.org/en/latest/community/tutorials.html)
provided by the community, such as text and video tutorials, demos, etc.
Consult the [community channels](https://godotengine.org/community)
for more information.

[![Code Triagers Badge](https://www.codetriage.com/godotengine/godot/badges/users.svg)](https://www.codetriage.com/godotengine/godot)
[![Translate on Weblate](https://hosted.weblate.org/widgets/godot-engine/-/godot/svg-badge.svg)](https://hosted.weblate.org/engage/godot-engine/?utm_source=widget)
