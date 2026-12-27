#!/bin/sh
set -e
cd "$(dirname "$0")"
CC="${CC:-aarch64-linux-gnu-gcc}"
STRIP="${STRIP:-aarch64-linux-gnu-strip}"
OUT="../module/bin/scene-fg"
$CC -static -O2 -Wall -Wextra -o "$OUT" scene-fg.c
$STRIP -s "$OUT"
echo "built $OUT"
