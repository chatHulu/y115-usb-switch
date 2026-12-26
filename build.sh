#!/bin/sh
# Offline only. No device handles, reset or flash operations.
set -eu
cd "$(dirname "$0")"
mkdir -p build
: "${CC:=clang}"
: "${PY:=python3}"
"$CC" -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -fno-omit-frame-pointer test/bench.c -o build/bench
./build/bench
case "${1:-all}" in
  host) exit 0 ;;
  all) ;;
  *) echo 'Usage: ./build.sh [host|all]' >&2; exit 2 ;;
esac
sdcc --version | head -1
mkdir -p build/repeat release
for dir in build build/repeat; do
  sdcc -mmcs51 --model-small --xram-loc 0x0140 --xram-size 0x02c0 \
    --code-size 0x3800 -o "$dir/y115.ihx" main.c
done
cmp build/y115.ihx build/repeat/y115.ihx
dest=release/y115-r1-ctl500-0.4.0
makebin -p build/y115.ihx "$dest.bin"
packihx <build/y115.ihx >"$dest.hex"
"$PY" -I -B test/verify_image.py
"$PY" -I -B test/ucsim.py
