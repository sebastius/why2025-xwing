# X-Wing for the WHY2025 badge

A native port of OpenXW (the 1994 DOS X-Wing, reimplemented; https://github.com/elyosh/OpenXW) to the WHY2025
badge (ESP32-P4), with its Aeron engine on a small SDL 3 subset and a CPU compositor instead of the GPU renderer.

**Local only, not published:** OpenXW has no license yet (asked in https://github.com/elyosh/OpenXW/issues/11).
Do not push this repository or share builds until that is settled.

The game data is your own copy of X-Wing (1994 CD, e.g. GOG's game.ins + game.gog) in `/sd/xwing/xw94`;
OpenXW's `resources/` go to `/sd/xwing/resources` (badge default: AdLib soundtrack, see below).

## Sources

| Folder | Source | Commit |
|---|---|---|
| `openxw/` | https://github.com/elyosh/OpenXW | d487487 (submodules aeron 97176c9, src/landru bbc73c3, src/imuse b420cbc) |
| `components/sdl3/SDL/` | https://github.com/libsdl-org/SDL | release-3.4.22 (4efb4a0), unmodified |
| `third_party/dbopl/` | ScummVM's copy of DOSBox's dbopl (GPL-2.0-or-later) | in this repository |

After cloning, apply `patches/aeron.patch` in `openxw/aeron`, `patches/imuse.patch` in `openxw/src/imuse` and `patches/openxw.patch` in `openxw`
(44.1 kHz mixer fast path; OPL3 state in internal RAM; music profiling log).

## Build

`./build.sh` (ESP-IDF v6.0.2 in ../../esp-idf). `host/` is a PC test build (SDL 3 built locally in
host/third_party).

## Notes

- Music: Nuked-OPL3 is too slow for the badge; the AdLib backend runs on dbopl (`platform/dbopl/opl3.h`),
  `-DXW_OPL_NUKED=ON` keeps Nuked. The General MIDI soundtrack (fm4, Nuked) does not reach real time.
- The game runs in a pthread on core 0; SDL's audio thread and the iMUSE worker run on core 1.
- Log: `/sd/xwing/log.txt`. Fn + Esc goes back to the launcher.
