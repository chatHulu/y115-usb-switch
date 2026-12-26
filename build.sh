#!/bin/sh
# Offline only. No device handles, reset or flash operations.
set -eu
cd "$(dirname "$0")"
unit=${Y115_UNIT-2}
case "$unit" in
  [1-9]|[1-9][0-9]) ;;
  *) echo 'Y115_UNIT must be 1..99 without a leading zero' >&2; exit 2 ;;
esac
mkdir -p build
: "${CC:=clang}"
: "${PY:=python3}"
"$CC" -DY115_UNIT="$unit" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -fno-omit-frame-pointer test/bench.c -o build/bench
./build/bench
case "${1:-all}" in
  host) exit 0 ;;
  all) ;;
  *) echo 'Usage: ./build.sh [host|all]' >&2; exit 2 ;;
esac
sdcc --version | head -1
unit=${Y115_UNIT-2}
case "$unit" in
  [1-9]|[1-9][0-9]) ;;
  *) echo 'Y115_UNIT must be 1..99 without a leading zero' >&2; exit 2 ;;
esac
mkdir -p build/repeat release
for dir in build build/repeat; do
  sdcc -DY115_UNIT="$unit" -mmcs51 --model-small --xram-loc 0x0140 --xram-size 0x02c0 \
    --code-size 0x3800 -o "$dir/y115.ihx" main.c
done
cmp build/y115.ihx build/repeat/y115.ihx
dest=$(printf "release/y115-r1-ctl500-0.4.0-%02d" "$unit")
makebin -p build/y115.ihx "$dest.bin"
packihx <build/y115.ihx >"$dest.hex"
"$PY" -I -B test/verify_image.py "$unit"
"$PY" -I -B test/ucsim.py
