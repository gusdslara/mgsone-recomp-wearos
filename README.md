<h1 align="center">Midnight Ghost Stone — Wear OS</h1>

<p align="center">
  <b>Metal Gear Solid (PS1, USA) on your wrist and your phone, partly recompiled to native code.</b><br>
  The main program and the first stages are compiled on your device; the other stages are interpreted,
  unless you <a href="#build-with-your-own-rom-on-a-computer">compile them all on a computer</a>.
</p>

<p align="center">
  <a href="https://github.com/gusdslara/mgsone-recomp-wearos/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/gusdslara/mgsone-recomp-wearos?sort=semver"></a>
  <a href="https://github.com/gusdslara/mgsone-recomp-wearos/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/gusdslara/mgsone-recomp-wearos/actions/workflows/ci.yml/badge.svg"></a>
  <a href="LICENSE"><img alt="License: GPL-3.0" src="https://img.shields.io/badge/license-GPL--3.0-blue"></a>
  <img alt="Platforms" src="https://img.shields.io/badge/releases-Wear%20OS%20%7C%20Android-informational">
</p>

**This is a fork of [mgsone-recomp](https://github.com/coccofresco/mgsone-recomp) (*Midnight Ghost Stone*) by
coccofresco**, a desktop recompilation with a modern Vulkan presentation. For the game, the engine and the desktop
version, go to the original. Our version adds:

- a **Wear OS port** and an **Android phone** version, with an SDL3 / OpenGL ES frontend, for 32-bit and 64-bit ARM;
- **touch and gyro controls** made for a round watch: floating stick, buttons on the bezel, aiming by wrist;
- **translation on the device**: the app recompiles your own disc, so no download carries game code;
- **disc transfer to the watch** by QR code, by the watch's own network, or from a phone companion app.

<p align="center">
  <img src="watch_mgs_stealth_demo.png" alt="Metal Gear Solid running on a round Wear OS watch" width="420">
</p>

> [!IMPORTANT]
> **Bring your own discs.** We do not host, include, send or link to disc images or BIOS files. You need your own,
> legally obtained copy of Metal Gear Solid (USA v1.0, SLUS-00594 / SLUS-00776).
> No build published here contains disc images, BIOS files, assets or code of the game, original or
> recompiled: the game code is translated from your own disc. This is an unofficial fan project. It is **not affiliated
> with, endorsed or sponsored by Konami**. *Metal Gear Solid* and all related names and marks are
> trademarks of Konami Digital Entertainment; all other trademarks belong to their respective owners.

## How the game runs

| Build | Main program | Stages of disc 1 |
| --- | --- | --- |
| APKs from the releases (watch and phone) | Recompiled on your device | Title, opening and the first stages (5 of 73 code overlays) recompiled; the rest runs in a MIPS interpreter |
| APK you [build on a computer](#build-with-your-own-rom-on-a-computer) | Recompiled | All recompiled |
| Desktop, built from source with your discs | Recompiled | See [upstream](https://github.com/coccofresco/mgsone-recomp) |

The limit is there because the code of all stages does not fit in a 32-bit watch process. The PlayStation's video,
sound and disc drive are reproduced by a runtime library.

**What was tested:** first start and the opening on a Galaxy Watch7 (v0.2.0), and the start of the game on a Galaxy S23
(November 2026). A complete playthrough is not on record on any device, and neither is a build with every stage compiled.

## Downloads

The [latest release](https://github.com/gusdslara/mgsone-recomp-wearos/releases/latest) has one APK per device,
each for 64-bit (`arm64-v8a`) and 32-bit (`armeabi-v7a`) ARM:

| File | What it is |
| --- | --- |
| `mgsone-wearos-<version>-watch.apk` | The game on the watch |
| `mgsone-wearos-<version>-phone-game.apk` | The game on an Android 7+ phone |
| `mgsone-wearos-<version>-phone.apk` | Companion that only sends the disc to the watch |

None of them contains code or data of the game: on the first launch the app translates and compiles **your** disc
on the device. To do that step on a computer instead, see
[Build with your own ROM on a computer](#build-with-your-own-rom-on-a-computer).

## Installing on Wear OS

1. Enable **Developer options → ADB debugging** (and **Debug over Wi-Fi**) on the watch.
2. Install the watch APK: `adb -s <watch-ip>:<port> install mgsone-wearos-<version>-watch.apk`
   (or use a sideloading app such as *Wear Installer* / *Bugjaeger*).
3. Optional: install the phone APK on your Android phone.

> [!NOTE]
> Releases are signed with a dedicated release key. If you installed an earlier debug-signed
> build, **uninstall it once** before installing a release APK (Android refuses updates signed
> with a different key). The watch and phone APKs share the package name and signing key, which
> the Wear OS Data Layer requires.

### Sending your discs to the watch

On first launch the watch shows a transfer screen. Send Disc 1 (and Disc 2 in the same batch, or
later) as `.bin` + `.cue` or as `.chd` (converted on the watch). Each disc is identified by its boot
file (`SLUS_005.94` / `SLUS_007.76`) and saved as `discs/mgs1.bin` / `discs/mgs2.bin`. No internet
connection is needed:

| Route | How | Speed |
| :--- | :--- | :--- |
| **Wi-Fi** | Phone/PC on the same Wi-Fi as the watch (the router needs no internet): scan the QR code, pick the files. | Fastest — use this for CD images |
| **Watch network** | No router: long-press the QR (or tap when there is no Wi-Fi), join with QR 1, tap, open QR 2. Not every watch supports it. | Fast |
| **Bluetooth** | Companion phone app; it switches to Wi-Fi by itself when possible. | Slow for CD images |

The transfer keeps running with the screen off or the watch or phone locked (foreground services hold
wake and Wi-Fi locks), and an interrupted upload resumes where it stopped, over Wi-Fi or Bluetooth. Without a Wi-Fi address for 10 seconds the watch starts its own
network by itself; Wear OS may still switch Wi-Fi back on while it is charging or not connected to its phone.

`adb push <disc1>.bin /sdcard/Android/data/com.mgsnative.wear/files/discs/mgs1.bin` also works.

## Wear OS features

- **Floating analog stick** — appears where your thumb touches the left half of the screen. Soft
  tilt walks quietly (no footsteps on metal grates), the outer ring sprints.
- **Bezel controls** — L (items) and R (weapons) on the upper curve, Square, Circle and Cross along the right
  edge, Triangle (first person) at the bottom, **CODEC** (Select) and START at the top. Icons show what each
  button does at that moment.
- **Gyro aiming** — in first-person view, tilt your wrist, or drag on the right side, to look around and aim.
- **Round-aware picture** — the whole 4:3 frame inside the circle (default), or *Fill*, which zooms in and crops the
  edges. Swipe up from the bottom rim for the menu: picture mode, gyro aim, START. The picture is presented at up
  to 30 fps, as in the original; whether a watch keeps that pace in every stage was not measured.
- **Disc 1 → Disc 2 change**, memory card saves and `.chd` support on the watch.

## Desktop features (from upstream)

No desktop package is released here; use [upstream](https://github.com/coccofresco/mgsone-recomp) or build it from source.
The desktop build runs the same recompiled game with a modern **Vulkan** presentation built
around the original assets: original KMD/ZMD meshes and PCX textures, true 4K output with fixed
16:9 framing, per-pixel lighting, ambient occlusion adapted from Godot / Intel ASSAO, modern
water, fog and particles, CRT-style Codec and surveillance effects, fast loading, automatic disc
change, quick-state slots, a native controller-friendly launcher and Steam Input support.
See the upstream docs kept in this repo:
[installation](docs/mgs-alpha-install.md), [Windows](docs/mgs-windows.md),
[SteamOS](docs/mgs-steamos.md), [controllers](docs/mgs-controllers.md).

| Action | Default desktop control |
| --- | --- |
| Move | Arrow keys / D-pad / left stick |
| Cross / Circle / Square / Triangle | Z / X / A / S |
| L1 / R1 / L2 / R2 | Q / W / E / R |
| Start / Select | Enter / Backspace |
| Host pause menu | Esc / R3 |
| Save / load quick state | F5 / F9 |
| Toggle fullscreen | F11 |

In the desktop launcher, choose both original USA v1.0 discs, **Verify and import both discs**,
then **PLAY**. Game data is prepared locally from your discs.

> [!WARNING]
> Desktop builds inherit upstream's **untested alpha** status: a continuous start-to-finish
> playthrough and every boss fight are not certified. Keep in-game Codec saves as well as quick states.

## Build with your own ROM on a computer

1. Put your disc 1 (`.chd`, or `.cue` + `.bin`) in the root folder of this repository. The file name does not matter.
2. Run `./build-with-rom.sh`
3. Install the APK for your device from `personal/`, open the app and give it the same disc, as with the public APK.

**You need** Linux (or WSL) with JDK 17, Python 3.11+, a C++20 compiler, Git, and the Android SDK with NDK
28.2.13676358 and CMake 3.22.1. The script checks these first and says what is missing.

**When to use it.** The public APK prepares the game on the device with a small compiler (TinyCC): that takes time on
a watch, and only the main program and the first stages are compiled; the code of the other stages is interpreted. This
build translates every stage of disc 1 on the computer and compiles it with `clang -O2`, so there is nothing to prepare
on the device. If the disc in the device is not the one the APK was built from, the app prepares it there as usual.

```bash
./build-with-rom.sh --target watch --abi armeabi-v7a   # one device, smaller APK
./build-with-rom.sh --rom ~/discs/mgs1.chd             # a disc somewhere else
./build-with-rom.sh --install SERIAL                   # also install it with adb
```

> [!WARNING]
> **Keep that APK to yourself.** It contains code translated from your copy of the game. `personal/` is git-ignored, and
> `scripts/check-no-game-data.sh` refuses the APK in a release. It does not contain the disc, and it does not update
> itself. An APK signed with another key cannot replace the installed one: uninstall that first (this erases its saves),
> or sign with your own key by passing `--signing FILE`.

## Building from source

**Bring your own ROM.** No file in this repository or in any build contains code generated from the
game: the translation (`engine/ps1Runtime/src/recompiled_out*`) is produced from *your* discs and is
git-ignored. Without it the runtime builds with a stub and does not run the game. To build a
playable desktop copy for yourself, regenerate it from your discs with upstream's `scripts/build_alpha.sh`.
Surface effects recognize the game's animation scripts by SHA-256 identity only
(`engine/ps1Runtime/src/games/mgs_animation_digests.inc`); the bytes are read from your RAM.

`engine/mgsByo` is the same preparation in C++ for the player's device (`mgsPrepare` on the
desktop): it reads disc 1, writes the native configuration and the player's overlays, recompiles to
C and binds the decomp bridges. `scripts/tests/test_mgs_byo_parity.py` checks it against the Python
scripts byte for byte on a synthetic disc.

On the watch, the first launch shows "Preparando o jogo": the app translates disc 1 to C, compiles
every unit with **libtcc** (TinyCC, shipped as the replaceable `libtcc.so`, source and LGPL terms in
[third_party/tinycc](third_party/tinycc)) into a sealed object cache (`files/translation/seal.txt`:
SHA-256 of each object, the disc/translator identity and the compiler), then deletes the C sources,
the configuration, the executable copy and the overlay images. Later launches verify the seal and
relocate the objects in memory; a broken seal or an app update with another translator prepares the
game again. On the device only the main program and the boot overlays are compiled; the other stages' overlay code
runs in the runtime's MIPS interpreter. `mgsPrepare prepare|compile|check` runs the same steps on the desktop.

**Wear OS / Android** (JDK 17, Android SDK 34, NDK 28.2.13676358, CMake 3.22.1):

```bash
git clone --recursive https://github.com/gusdslara/mgsone-recomp-wearos.git
cd mgsone-recomp-wearos/android
./gradlew :wear:assembleRelease :companion:assembleRelease :phone:assembleRelease
```

Useful properties: `-Pmgs.abis=arm64-v8a` (single ABI), `-Pmgs.compileJobs=4` (caps parallel
compiles; each recompiled shard needs 1–2 GB of RAM), and `-Pmgs.signing=/path/release.properties`
(`storeFile`, `storePassword`, `keyAlias`, `keyPassword`). Without signing, release APKs are unsigned.

**Linux desktop** (CMake 3.20+, Ninja, a C++20 compiler, SDL2, Vulkan headers, `glslc`, Python 3.11+):

```bash
cmake -S engine -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPS1RECOMP_USE_STUB=OFF -DPS1RECOMP_DIAGNOSTIC_FAST_COMPILE=ON
cmake --build build --target ps1Runtime mgsFrontend
python3 scripts/package_alpha.py stage --build-dir build
```

**Windows desktop** is cross-compiled from Linux with a pinned llvm-mingw toolchain:
`python3 scripts/build_windows.py && python3 scripts/package_windows.py stage`
(see [docs/mgs-windows.md](docs/mgs-windows.md)).

To regenerate the translation from your own discs, follow upstream's `scripts/build_alpha.sh`.

### Continuous integration and releases

- [`ci.yml`](.github/workflows/ci.yml) — Python checks, source-only engine build and unit tests
  (stub game), plus an Android build of the watch and phone APKs.
- [`release.yml`](.github/workflows/release.yml) — on a `v*` tag, builds the watch and phone APKs,
  checks that no disc data or translated game function is packaged, and attaches them with the
  TinyCC source (`tinycc-43c7708-source.zip`, LGPL) and `SHA256SUMS` to the GitHub Release. The
  desktop packages have no on-device translation yet; they build only from a manual run with
  `desktop` checked.

## Credits

This project stands on a great deal of other people's work:

- **[coccofresco/mgsone-recomp](https://github.com/coccofresco/mgsone-recomp)** — the Midnight Ghost
  Stone desktop recompilation this fork is based on. Its author describes it as AI-generated under human
  direction.
- **[PS1Recomp](https://github.com/PS1Recomp/ps1-recomp)** by Italo Dell Areti — the static
  recompiler and runtime foundation (GPL-3.0).
- **[FoxdieTeam / mgs_reversing](https://github.com/FoxdieTeam/mgs_reversing)** — decompilation
  research behind the understanding of the game; the adapted texture module is attributed in source.
- **[SwanStation](https://github.com/libretro/swanstation)** — instrumented reference for original behaviour.
- **[Rex](https://github.com/Jayveer/Rex)**, **[MGS-KMD-Noesis](https://github.com/Jayveer/MGS-KMD-Noesis)**,
  **[mint](https://github.com/virusek20/mint)**, **[PSXRecomp](https://github.com/RetroPortingToolKit/psxrecomp)**,
  **[RecompOne](https://github.com/BlackLabelHQ/RecompOne)** and
  **[Alexbeav's MGS recomp](https://github.com/Alexbeav/metal-gear-solid-recomp)** — format and research references.
- **[SDL](https://github.com/libsdl-org/SDL)** (SDL3 on Wear OS, SDL2 on desktop),
  **[libchdr](https://github.com/rtissera/libchdr)**, **[ZXing](https://github.com/zxing/zxing)**,
  **Dear ImGui**, **Godot / Intel ASSAO**, **N8AO**, **fmt**, **toml11**, **ELFIO** and
  **SDL_GameControllerDB**.
- **Konami** and the original Metal Gear Solid team, who made the game worth all of this.

Full notices and license scope: [packaging/THIRD_PARTY_NOTICES.md](packaging/THIRD_PARTY_NOTICES.md)
and [docs/engine-provenance.json](docs/engine-provenance.json).

## License

The engine and this port are licensed under **GPL-3.0** ([LICENSE](LICENSE)). Third-party code keeps
its own license and notices; TinyCC (libtcc) is LGPL-2.1-or-later, see
[third_party/tinycc](third_party/tinycc). The FoxdieTeam texture adaptation carries no separate license grant;
see the notices before reusing it. Game code and data remain the property of Konami.

Please report issues with the build version, device (watch model / OS / GPU), disc and exact steps.
Never attach disc images, extracted assets or savestates to public issues.
