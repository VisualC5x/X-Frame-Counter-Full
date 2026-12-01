#  X FRAME COUNTER `v3.16.2`
**by LNTB017** · Geode mod · GD 2.2074 · any macro TPS · Windows + Android 64

> 🟥 1f · 🟧 2f · 🟨 3f · 🟩 4-5f · 🟦 6-8f · 🔵 9-15f · 🟣 16f+

## Version v3.16.2
-  Same timing as xdBot: inputs applied after the physics step, xdBot frame offset (+1 for macros < v2.3.6, Frame Offset setting) and Frame Fixes
-  No endless loop: a macro that dies while XFC plays it stops (retries setting); analysis has time limits and is ~6x faster
-  Every real click is shown with its real frame; Live Capture analyses a macro played by xdBot without loading a file
-  Recent macros: the macro you load is first in the list

## Version v3.15.2
-  Fixed the freeze ("Not responding") during analysis: it now runs in small slices and shows `click N/M`
-  The level is hidden while XFC re-simulates (no wrong-looking jumps)
-  Lost clicks fixed: every press is verified and repeated if swallowed
-  xdBot sync: no burst of old clicks after respawn
-  Survive-check default 300 frames

### v3.0.0
-  Noclip macros are analysed too (setting: Noclip macro support)
-  Clicks are never lost: every run starts with nothing held, real touches are ignored while XFC plays, a press on a still-held button is preceded by a release
-  Analysis and playback run at the macro's own TPS
-  No lag: cached settings, cheap circles, throttled frame counter
-  One version: `mod.json` is the only place it lives

Full history: [changelog.md](changelog.md)

## Build on GitHub
Push this folder to the repository root. Actions builds `.github/workflows/build.yml` and builds Windows (Win64) and Android 64-bit and uploads one combined `.geode` as the `XFC-v<version>-Win64` artifact (for example `XFC-v3.16.2-Win64`).

## Local tests (pure logic, no Geode needed)
`sh tests/run.sh`

## Targeting Geode 5.x / GD 2.2074
Change `geode` and `gd` in `mod.json`, `sdk:` in the workflow (currently v4.10.0), and the `processCommands` hook in `src/Engine.cpp`
(the 2.2081 signature has two extra bool parameters).
