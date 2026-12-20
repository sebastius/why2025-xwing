#!/usr/bin/env bash
# Get the sources that are not in this repository, at the exact commits of this port, and apply patches/.
# Existing folders are left alone: remove openxw/ or components/sdl3/SDL/ to fetch them again.
set -e
cd "$(dirname "$0")"

get() {  # folder, repository, commit
  mkdir -p "$1"
  git -C "$1" init -q
  git -C "$1" fetch -q --depth 1 "$2" "$3"
  git -C "$1" checkout -q FETCH_HEAD
}

if [ ! -e openxw ]; then
  get openxw https://github.com/elyosh/OpenXW.git f9c98bdc05ca688f3736db24e59bfae4b717dac1
  get openxw/aeron https://github.com/elyosh/Aeron.git 97176c9f5e8732ad0647da9131063f78adcea986
  get openxw/src/landru https://github.com/elyosh/landru.git bbc73c360f7ccf97b87687c3201abab2af0b0fac
  get openxw/src/imuse https://github.com/elyosh/imuse.git b420cbc5ca0a9c6a5d8bdd628a625f43b595d351
  git -C openxw apply "$PWD/patches/openxw.patch"
  git -C openxw/aeron apply "$PWD/patches/aeron.patch"
  git -C openxw/src/imuse apply "$PWD/patches/imuse.patch"
fi
if [ ! -e components/sdl3/SDL ]; then
  get components/sdl3/SDL https://github.com/libsdl-org/SDL.git 4efb4a0d95e8187a77f2574d197e6843e483c5bf
fi
echo "sources ready"
