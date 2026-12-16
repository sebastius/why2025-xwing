# dbopl

DOSBox's OPL2/OPL3 emulator (GPL-2.0-or-later), as kept in ScummVM:
`audio/softsynth/opl/dbopl.cpp` and `dbopl.h` from https://github.com/scummvm/scummvm (master, fetched
2026-12-16), unmodified. `common/scummsys.h` is ours: the few ScummVM types the files use.

X-Wing on the WHY2025 badge uses it for the AdLib soundtrack instead of Nuked-OPL3, which needs more than the
ESP32-P4's second core at 49716 Hz (see platform/dbopl/opl3.h).
