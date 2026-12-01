# Changelog

## v3.16.2
- Analysis is ~6x faster: sub-frame refinement uses 1/16 frame (was 1/64) over a shorter high-TPS horizon
- Hard limits: a click that takes more than 10 s is skipped, the whole measuring phase stops after 8 min with a partial result (it can no longer run for 20+ minutes)

## v3.16.1
- xdBot "Frame Offset" setting is honoured while following / capturing xdBot (xdBot plays at frame - offset; XFC compared raw frames, so every window was shifted when the offset was not 0)

## v3.16.0
<cy>Exact frames like xdBot, no more endless loop</c>
- <cr>Build fix</c>: removed the stale src/main.cpp (a second copy of the menu buttons with the same class names + a setting that does not exist) - it was still in the source and compiled together with Entry.cpp
- <cj>Same timing as xdBot</c>: inputs are now applied AFTER the physics command step and compared with the frame read after it (like xdBot's handlePlaying), every due input at once. Before, XFC clicked one step later than xdBot, so clicks were late and the re-simulation did not reproduce the recorded run
- <cj>Same frame numbers as xdBot</c>: macros recorded by xdBot older than v2.3.6 are shifted by +1 frame exactly like xdBot's own importer
- <cj>Frame fixes</c>: the recorded player positions (xdBot Accuracy = Frame Fixes) are applied in own playback and in the analysis (setting: Apply xdBot frame fixes)
- <cj>Checkpoint resume is exact</c>: every checkpoint remembers how many inputs / fixes were already applied; the held-button state is rebuilt from that, no frame guessing
- <cr>Endless loop fixed</c>: when the macro died while XFC played it, it was restarted for ever. Now it stops on the first death and says on which frame (setting: Retries after a death). The analysis has a watchdog: a click that takes longer than 25 s is skipped, a recording phase that stops advancing ends with an error
- <cj>Every click is shown</c>: real presses seen by the game (xdBot's playback) are matched to the nearest analysed click and announced with their real frame, each click once per attempt (the frame-only announcer could lose clicks)
- <cj>Live capture</c> (menu > xdBot): play the macro with xdBot, XFC records every real input with its exact frame, the run becomes the macro when the level is completed, press ANALYZE - no macro file needed
- <cj>Recent macros</c>: the macro you load is always first in the list
- Cache file name now contains a hash of the macro, so an edited macro never reuses an old analysis (press ANALYZE once more)

## v3.15.2
<cy>No more freeze, no more lost clicks</c>
- <cr>Fixed the crash-like freeze</c> (game open but "Not responding") during ANALYZE: the re-simulation ran a whole click (dozens of 600-frame runs) in one go on the main thread. It is now cut into small slices (8 ms per frame), the game stays responsive and shows `click N/M`
- <cj>No flashing jumps</c>: the level is hidden while XFC re-simulates, so you no longer see moved (wrong looking) clicks or the run looping
- <cj>Lost clicks fixed</c>: every injected press is verified and repeated if the game swallowed it; a press and its release are never squeezed into the same physics step
- <cj>xdBot sync</c>: following xdBot no longer fires all old clicks at once after a respawn / checkpoint
- Survive-check default is now 300 frames (was 600): about twice as fast, adjustable in the settings
- Version is 3.15.2 everywhere (mod.json is the only place). Versions 3.0.1 - 3.15.1 were never released

## v3.0.0
<cy>Noclip support, zero lag, one version everywhere</c>
- <cj>Noclip macros are analysed</c>: hazards the recorded run touched are whitelisted, every other click is still measured exactly (setting: Noclip macro support). Fixes "The level would not start cleanly (frame 2 ...)" on noclip macros
- <cj>Analysis at the macro's own TPS</c> (240, 360, 480 ... no longer forced to 240), playback also runs at the macro's TPS
- <cj>Hazard detection first</c>: XFC sees a hazard touch before any noclip mod can swallow it, outside the analysis the noclip mod works normally
- <cj>No lag</c>: settings are cached (no lookups per physics step), frame counter redraws only when it changed (max 30/s), 1 label per circle text instead of 9, at most 48 circles alive, O(1) click lookup, small analysis time slice
- <cj>One version</c>: mod.json is the only place; CMake, the menu and the mod page read it. about.md and this changelog were corrected
- Build: GitHub Actions workflow for <cy>Windows (Win64)</c> and <cy>Android 64-bit</c>
- <cj>Lost clicks fixed</c>: the game ignores a press while it still thinks the button is held (left over from the last attempt / a checkpoint / your finger). Now every run starts with nothing held, real touches are dropped while XFC plays or analyses, and a press on a still-held button is preceded by a release. Windows measured after a lost click were wrong
- <cj>Removed the stale src/main.cpp</c> (a second copy of the menu buttons; it also read a setting that does not exist)
- Old cached analyses are discarded once (press ANALYZE again)

## v2.9.7
- Menu: drag to scroll (arrows removed), real clipping, hidden tabs no longer steal taps (buttons always work)
- Rings: hollow, thick, coloured, smaller; number of window frames (and ms) above; clicks only, no release rings
- Counter rows like the reference: 1, 2, 3, 4, 5-6, 7-8, 9-12, 13-15
- PLAY analyses first (counts frames), then plays; a death restarts the macro


## v2.9.6
<cy>PLAY works on its own</c>
- PLAY starts the macro right away, it no longer waits for (or depends on) the analysis

## v2.9.5
<cy>Menu fixed + macro search</c>
- Menu pages and the macro list are always visible now (own scrolling: drag, or the two arrows next to the close button)
- <cy>Search bar</c> in Macros: type part of a name and the list filters
- ON / OFF written on every switch, tab pictures, new XFC circle icon
- Macros found in the xdBot folder automatically; the last macro is remembered; ANALYZE / PLAY load one by themselves
- Analysis: the game's own updates are muted while XFC re-simulates, clean restart + automatic retry, clearer error text
- Developer name set as <cy>LNTB017</c>

## v2.9.4
<cy>Phone-friendly package</c>
- One combined .geode for <cy>Windows + Android 32/64 + iOS</c>
- Source zip has no .git folder; `github/build.yml` is a visible copy of the workflow

## v2.9.3
<cy>Mobile (Android + iOS)</cy>
- XFC now builds for <cy>Android 32/64-bit</c> and <cy>iOS</c> next to Windows (one combined .geode)
- Bigger touch targets on phones: rows, buttons, tabs and the close button
- Build workflow builds every platform and packs one .geode

## v2.9.2
<cy>Click and release circles</cy>
- <cj>Thick, very clear circle</c> around the player on every <cy>click</c> (big, window colour, <cy>F1234</c> = exact frame, window in frames below it) and on every <cy>release</c> (smaller white circle, <cy>R1250</c> under it) with a dark outline so it reads on any background
- New option: circle on every release

## v2.9.1
<cy>Button icon</c>
- Round button: dark disc, glowing X, plain white rim (no coloured ring)

## v2.9.0
<cy>New menu, new counter, round X buttons</c>

<cg>Changed</c>
- <cj>Counter rows</c> are now exactly <cy>15-20, 10-15, 9-10 ... 1-2, 0-1</c> (12 windows, widest on top), colours like the reference counter
- <cj>Round X button</c> in the main menu and in the pause menu only, the same size as the buttons next to it. The in-level button is gone
- <cj>Completely new menu</c>: dark purple, rounded rows, sidebar tabs, scrolling pages. Nothing can stick out or hide; the whole panel fits the screen
- Old cached analyses are discarded again (the windows are bucketed differently) - press ANALYZE once

## v2.8.2
<cy>Macro reading, exact frames, menu</cy>

<cg>Fixes</c>
- <cj>False "macro dies on its own" error</c>: clicks were sent to the wrong player (the game's `handleButton` takes `isPlayer1`, XFC passed `player2`). Player 1 clicks now go to player 1, player 2 clicks to player 2
- <cj>Frame counter</c> is now the game's own physics-step counter (the same one xdBot stamps on its inputs), saved and restored by checkpoints, so frames match the macro exactly
- <cj>.gdr reader</c> rewritten: never loses its place on unknown / nested fields, same-frame inputs keep their recorded order (spam), accepts every MessagePack type, tells JSON macros apart from broken ones
- <cj>Analysis</c>: held buttons are restored exactly when a checkpoint is loaded (the old run's held state leaked into the next test), a run that reaches the end of the level counts as survived (no more false deaths / end screen)
- <cj>Old cached analyses are discarded</c> (they were made with the wrong click routing) - press ANALYZE once again
- <cj>Menu</c> is 300 high now: it was 330 on a 320-high screen, which pushed the close X out of the screen. X is placed inside the corner
- <cj>In-level X button</c> lives in the same menu as GD's pause button, so it always reacts; the pause-menu XFC button has a fallback if GD's node ids are missing. A stale menu pointer can no longer block opening; a failed open now shows a message

## v2.8.1
<cr>Crash fix</c>
- Fixed a crash when opening a level (touch-priority call on a menu that was not on screen yet)
- The in-level X button is a plain menu button again (no touch-priority tricks)

## v2.8.0
<cy>Stability + macro fixes</c>

<cg>Fixes</c>
- <cj>Crash fixed</c>: circles that faded out were still referenced when the level restarted (crashed after a while). The HUD and panel pointers are now cleared safely, and quitting in the middle of an analysis no longer leaves the game in simulation mode
- <cj>Tier colours, HUD and menu text could turn black / invisible</c> when a setting was missing - every setting now has a built-in default
- <cj>PLAY / ANALYZE from the pause menu</c> now closes the pause menu first (the paused game never ran the macro)
- <cj>PLAY / ANALYZE outside a level</c> opens the macro's level automatically (the level must be saved on this device)
- <cj>No more made-up click windows</c>: a macro is analysed with the real physics before it is played
- Survive-check setting stepped to 240 max; it now goes 60 - 6000 as in the settings file
- Menu icon is bigger and sharp; XFC buttons are sharp in every menu
- The in-level X button no longer sits on top of the pause button

## v2.7.0
<cy>Maximum-accuracy analysis, solid hollow rings, icon buttons</c>

<cg>Accuracy</c>
- <cj>Release moves with the click</c>: press and release shift together, so the hold length stays the same (ship, wave, orbs, holds). Setting: "Move release with the click"
- <cj>Deeper survive-check</c>: a moved click must now survive until <cy>3 later clicks</c> are behind it (was: the next click), up to 6000 frames. Both values are settings
- <cj>Every window is verified</c>: the baseline and both edges are re-run once more, a click that disagrees is marked <cr>~</c>
- <cj>Checkpoint drift detector</c>: after every click the replay from the snapshot must land on the exact same player state. If not, the HUD and the menu warn you
- Window search up to <cy>60 frames</c> each way (was 30)
- Ring text shows the full picture: `5f (-2/+2)` = width, early, late

<co>Visual</c>
- <cj>Rings are solid and hollow</c>: fully opaque colour, black outline, no fade, no transparency, thicker and bigger
- <cj>New round icons</c> on the ANALYZE and SETTINGS buttons
- Menu panel is taller so nothing overlaps

<cb>Release</c>
- Build artifact is named with the version: `XFC-v2.7.0-Win64`
- The workflow stops with a clear message if `mod.json` and `CMakeLists.txt` versions differ

## v2.6.0
<cy>Visual overhaul + safer analysis</c>

<cg>Added</c>
- Big round icon in the XFC menu, close button (X) fully inside the top-left corner of the panel
- Solid, opaque rings with a black outline, no fade
- Before / after window on every ring
- Settings: HUD live frame counter and HUD last-click text can be switched off
- Toggles in the menu for every text option

<co>Changed</c>
- Pause menu button is the normal pause-menu size
- Menu panel is wider, bars and numbers re-aligned
- HUD text is only redrawn when it really changes

<cr>Fixed</c>
- Crash after the level ends or when leaving the level
- Analysis can no longer finish into a level that is already showing the end screen
- Bars sticking out of the analysis panel
- Close button half hidden behind the panel edge

## v2.5.0
<cy>Rebuilt from scratch</c>
- No raw addresses: hooks use Geode bindings only
- Integer-frame windows measured by re-simulation from checkpoints, spam aware
- Ring with the frame count around every click, HUD with tier counts
- Macro level check, 240 fps check, clear error when the macro dies on its own
