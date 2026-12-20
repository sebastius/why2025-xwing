# X-Wing for the WHY2025 badge

A native port of OpenXW (the 1994 DOS X-Wing, reimplemented; https://github.com/elyosh/OpenXW) to the WHY2025
badge (ESP32-P4), with its Aeron engine on a small SDL 3 subset and a CPU compositor instead of the GPU renderer.

An unofficial fan port; not affiliated with or endorsed by Lucasfilm, Disney or the authors of OpenXW. No game data is
included: you need your own copy of X-Wing.

The game data is your own copy of X-Wing (1994 CD, e.g. GOG's game.ins + game.gog) in `/sd/xwing/xw94`;
OpenXW's `resources/` go to `/sd/xwing/resources` (badge default: AdLib soundtrack, see below).

## Sources

| Folder | Source | Commit |
|---|---|---|
| `openxw/` | https://github.com/elyosh/OpenXW | f9c98bd (submodules aeron 97176c9, src/landru bbc73c3, src/imuse b420cbc) |
| `components/sdl3/SDL/` | https://github.com/libsdl-org/SDL | release-3.4.22 (4efb4a0), unmodified |
| `third_party/dbopl/` | ScummVM's copy of DOSBox's dbopl (GPL-2.0-or-later) | in this repository |

`./fetch.sh` gets the first two at these commits and applies `patches/` (44.1 kHz mixer fast path; OPL3 state in internal
RAM; music profiling log; the HUD's work buffer off the stack).

## Build

Clone this repository into `apps/` of [why2025-tanmatsu](https://github.com/sebastius/why2025-tanmatsu) (it has the
badge's BSP and says how to get ESP-IDF v6.0.2), then:

    ./fetch.sh          # OpenXW, Aeron, landru, iMUSE and SDL
    ./build.sh          # build/why2025/application.bin
    ./sd_resources.py   # build/why2025/resources.zip, for /sd/xwing/resources

`host/` is a PC test build (SDL 3 built locally in host/third_party).

## Notes

- Music: Nuked-OPL3 is too slow for the badge; the AdLib backend runs on dbopl (`platform/dbopl/opl3.h`),
  `-DXW_OPL_NUKED=ON` keeps Nuked. The General MIDI soundtrack (fm4, Nuked) does not reach real time.
- The game runs in a pthread on core 0; SDL's audio thread and the iMUSE worker run on core 1.
- Arrow keys steer (a virtual gamepad), Ctrl fires; no mouse support yet. Other keys as in OpenXW's `config.yaml`.
- Log: `/sd/xwing/log.txt`. Fn + Esc goes back to the launcher.

## License

GPL-3.0, like OpenXW, Aeron, landru and iMUSE: see [LICENSE](LICENSE). Compiled in are also SDL 3 (zlib), DOSBox's dbopl
(GPL-2.0-or-later), Nuked-OPL3 (LGPL-2.1-or-later), libyaml and stb (MIT), with their licenses in their own folders.
