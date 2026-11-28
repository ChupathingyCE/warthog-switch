# Overrides of the game's files

Fixes the Switch needs in the game itself (the `chupathingyce` submodule),
each kept here as a whole copy of the fixed file until upstream has it. The
folder is laid out as the game is: `source/memory/data.c` here would stand in
for the submodule's `source/memory/data.c`. The build (`port/switch/build.py`)
compiles a `.c` override in the game file's place, with the game file's flags,
and finds a `.h` override before the game's header (the overrides' directories
come first on the include path), so the submodule stays at upstream's commit
and the workflows need nothing. The game's own sources (`source/`) and the
platform layer it shares with the desktop (`port/linux/src/`) can both be
overridden, and a `.c` under `port/linux/game/` that the game has no file for
is an addition: a game unit of the port's own, compiled with the game's units
until upstream takes it.

`python3 tools/switch_overrides.py` lists the overrides; `--diff` shows each
one's change against the submodule's file. The Port tests workflow runs it,
and it fails when an override no longer differs from upstream's file (upstream
has the fix: repin the submodule, delete the override and its entry here),
when its game file is gone, or when it is not listed below.

Every override is listed here, with what it fixes and where it is going.

## port/linux/game/overlay_commands.c

An addition: commands from outside the game through a file, for an Ultrahand
overlay on the Switch. Once a second the game looks for `command.txt` in the
overlay package's folder (`/switch/.packages/halo/overlay`), takes it (the
file is deleted) and runs it: a console command as typed at the console
(cheats, `map_name`, `game_revert`), or `config <setting> <value>`, which sets
and saves a setting as the menus do. `result.txt` beside it says what came of
it. Each boolean the commands can set, a console global or a setting, has an
empty `flags/<name>.flag` while it is true (`show_hud`'s is `hud.flag`), and
`game/ChupaThingyCE.flag` names the game the package is talking to. Only when
the package's folder is there at the start; then the main menu says the
overlay is present, and the package's `game` and `flags` folders are emptied
or made for the run. `game.overlay_commands` turns the look off.

- From the Switch port's reference implementation (2026-10-24), with the
  game's flag named for ChupaThingyCE.
- Needs: `source/main/main.c` (the call), `port/linux/src/port_config.c` and
  `.h` (the setting, `config_set_text`, `config_boolean_setting`),
  `port/linux/src/msvc_crt.c` (the host-path file helpers), below; and in the
  host, a folder removed through `unlinkat` with `AT_REMOVEDIR`
  (`port/switch/host/host_syscall.c`, the port's own).
- Upstream: pull request to be opened, if wanted there.

## source/interface/terminal.c

Where the game's messages (the terminal's output lines, at the bottom left:
the notices, what the console's commands print) are drawn, as the setting
`game.terminal_output` says when `terminal_render` is 2, its default: upstream
draws them only while the console is open, and the Switch cannot open its
console, so no message ever showed there, the overlay's "Ultrahand Overlay
present and enabled" among them. "menus" draws them in the main menu too,
the default under `HALO_SWITCH_CONSOLE`; "console" is upstream's behaviour and
the default elsewhere; "none" and "always" as they say. The reference's rule,
on upstream's `terminal_render` values.

- Base: upstream `25552b2a` (v0.9.2a).
- Upstream: pull request to be opened (the setting with its "console"
  default changes nothing on the desktop; a console build could turn
  "menus" on through a capability of `halo_console_features.h`).

## source/main/main.c

The call of `overlay_commands_update` after `telnet_console_process` in both
main loops (the pregame's and the game's), and its prototype. For
`port/linux/game/overlay_commands.c`.

- Base: upstream `25552b2a` (v0.9.2a). v0.9.1a's own
  `first_person_field_of_view_widened` replaced the copy added here 2026-11-07.

## port/linux/src/port_config.h

The prototypes of `config_set_text` and `config_boolean_setting`, for
`port/linux/game/overlay_commands.c`.

## port/linux/src/msvc_crt.c

`platform_fopen_host`, `platform_remove_host` and
`platform_remove_directory_host`: a file by the host's own path, untranslated,
opened, removed, and an empty folder removed, for
`port/linux/game/overlay_commands.c`.

## port/linux/src/port_config.c

The settings table with the port's two rows: `game.overlay_commands` (under
`HALO_SWITCH_CONSOLE`), with `config_set_text` and `config_boolean_setting`,
for `port/linux/game/overlay_commands.c`; and `game.terminal_output`, for
`source/interface/terminal.c`. Each goes upstream with the override that
reads it. Under `HALO_SWITCH_CONSOLE` too, for the Guide and capture of
`halo_console_features.h` above: `delta.hold_back` on and
`controls.delta_button` off (the Switch keeps HOME, so Minus held opens the
Guide), and the screenshot and clip rows written in the Switch's
config.toml, `controls.capture_buttons` on (Minus and a stick: the Capture
button is the system's). Each of the Switch's rows stands in for one of
the game's alone, so rows the game adds beside them (0.9.2a's
`delta.confirm_button` and `delta.rumble`) reach the Switch as they are;
and `controls.nintendo_menu_buttons`, for `xinput_sdl.c` below, with
`delta.confirm_button` "right" by default on the Switch to match it.

- Base: upstream `25552b2a` (v0.9.2a). The game's `tools/version.py` names
  `port_config.c` among the units built with the version's defines; the
  override gets them too (`port/switch/build.py`).

## port/linux/include/halo_console_features.h

## port/linux/include/halo_port_features.h

The Delta Guide, screenshots and clips, voice chat and MCC maps on the
Switch. The game leaves each out of every console with no way back in (a
console's define sets `HALO_CONSOLE_NO_GUIDE`, `_NO_CAPTURE` and `_NO_VOICE`
unless they are already set, and makes `HALO_MCC` 0), so these add four
capabilities a console opts in with, and the Switch's block sets them:
`HALO_CONSOLE_GUIDE` (`HALO_GUIDE`), `HALO_CONSOLE_CAPTURE` (`HALO_CAPTURE`,
which also lets an Android-built guest have it), `HALO_CONSOLE_VOICE`
(`HALO_PORT_VOICE` and `_AUDIO`) and `HALO_CONSOLE_MCC` (`HALO_MCC`), with
`HALO_CONSOLE_OWN_MCC_TEXTURES` for `mcc_texture_bridge.c`, below. Every
other build reads them as before.

The game includes both from beside `halo_port_limits.h`, where an `-I` never
reaches, so the build reads these two ahead of the prefix header
(`FORCED_HEADER_OVERRIDES`, `port/switch/build.py`) and their include guards
leave the game's copies empty.

- Base: upstream `25552b2a` (v0.9.2a).
- Needs: `port_config.c` below (the Switch's Guide and capture rows), the
  port's guest (`ui_overlay_dk.c`, `d3d8_dk.c`'s screenshots and clips,
  `xbox_textures_dk.c`'s MCC textures, `guest_sdl_switch.c`'s microphone,
  `game_console_gaps.c` gated), Opus and FFmpeg's encoders in the guest
  (`build.py`, `tools/switch_ffmpeg.py`) and the host's microphone, clip
  readback and MCC tag range.
- Upstream: pull request to be opened (the capabilities change nothing for
  a build that does not set them).

## port/linux/src/mcc_texture_bridge.c

MCC maps' textures with the deko3d renderer: the bridge makes OpenGL copies
of the large ones as a map loads (`mcc_texture_bridge_prepare`), which the
Switch, drawing with deko3d and no OpenGL context, cannot; under
`HALO_CONSOLE_OWN_MCC_TEXTURES` it leaves them to the renderer, as it does
for bgfx and Vulkan, and `port/switch/guest/xbox_textures_dk.c` makes its
own from `xgpu_mcc_texture_source`.

- Base: upstream `25552b2a` (v0.9.2a).
- Upstream: with the capabilities above.

## source/saved games/game_state.c

## source/saved games/game_state.h

## source/objects/objects.c

## source/objects/widgets/glow.c

## source/effects/effects.c

## source/hs/hs_runtime.c

## source/cutscene/recorded_animations.c

## source/interface/hud_messaging.c

## source/rasterizer/rasterizer_cinematics.c

## source/structures/structure_detail_objects.c

## port/linux/src/xbox_files.c

Saved games that load wherever the Xbox memory window lies. A saved game is
the game state's memory as it was, its addresses into the window where it
was written, and the Switch places the window wherever 256 MB is free, which
changes from run to run (`port/switch/host/host_memory.c`). Upstream names the
file for the window's address (`savegame-54000000.bin`), so a checkpoint or
Save and Quit was lost whenever the window landed elsewhere, and the card
filled with 21 MB files no run read. Now the header keeps where the game
state was (`layout_address`, one of its unused words), and
`game_state_image_accept` moves the image's addresses by the window's
distance before checking and taking it: `game_state.c` its containers (data
arrays, the objects pool and its blocks, the lruv cache), and each module
what else holds one, through `game_state_relocate`: the object headers, the
glows' particle lists, script threads' stacks and string globals, recorded
animations' event streams, the HUD messages, the video effect's bitmaps. An
effect with an impulse field (none has one) is not moved, and its saved game
not taken. `structure_detail_objects_flush` forgets the second player's cells
too, so they are built again. `xbox_files.c` keeps the game's own name,
`savegame.bin`, and renames an older build's save of this run's address to
it; the host deletes the other address-named ones when the game writes its
own (`port/switch/host/host_syscall.c`).

- From halo-ce-universal's 9b1fe6c77 (tested there with cores of a30, b30
  and c10 taken with the window moved), without its image shift and MCC tag
  shift, which this game does not have: the game's image, Custom Edition's
  and MCC's tags are at the same place in every run.
- Base: upstream `25552b2a` (v0.9.2a).
- Upstream: pull request to be opened; Android's window moves as well.

## port/linux/src/xinput_sdl.c

The menus' A and B as the Switch's own menus have them
(`controls.nintendo_menu_buttons`, on by default): the button marked A (on
the right) chooses and the one marked B (at the bottom) goes back, in the
menus and the carnage report; a game's controls keep them by place. A face
button held as the swap starts or ends counts as up until it is let go of,
so the A that chose a level is not a melee. Not while the Delta Guide has the
input, whose `delta.confirm_button` (the Switch's default "right", in
`port_config.c`) says how its own are pressed. `platform_menu_buttons_swapped`
tells `port/switch/guest/ui_overlay_dk.c`, which draws the Chupathingy
menus' A and B as the buttons that press them; the Xbox menus' pictures are
ui.map's A and B, right as they are.

- From halo-ce-universal's f96c2a204.
- Needs: `port_config.c` (the setting).
- Base: upstream `25552b2a` (v0.9.2a).
- Upstream: pull request to be opened.

The first was `source/memory/data.c` (the data arrays' address under the
moved window, for checkpoints, cutscene skips and the dynamic lights), from
2026-10-23 until the submodule was repinned to a main that carries Milenko's
own fix of it, ChupathingyCE/chupathingyce 73958f4a (`DATA_ARRAY_OWN_ELEMENTS`).
Ten more, of 2026-10-24 (the dynamic light limits, the particle limit and the
once-a-tick particles, the player names' line of sight once a tick, the small
blurs drawn on copies, the LRU caches' walk left out of release builds, a
client's 32 KB reads, the sound mixer's lock, the dynamic vertex buffers' 16
storages), went upstream as ChupathingyCE/chupathingyce#450 to #457, all
merged the same day, and left with the repin to `f5abeb99`. The settings
rows of #450 and #451 were mended here for a few hours of 2026-10-24 until
upstream took the same fix (ChupathingyCE/chupathingyce#458). The Stubbs
"cannot" bits' console build fix (`port/linux/game/stubbs_functions.c` and
`port/linux/include/stubbs_functions.h`, v0.9.1a's files with upstream's
9666c96d in them) was carried from 2026-11-15 until the repin to v0.9.2a,
which has it.
