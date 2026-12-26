#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
cd "$(dirname "$0")"
bundle=$(python3 metadata.py)
CC=${CC:-cc}
CFLAGS="${CFLAGS:--O3} -std=c11 -Wall -Wextra -Wpedantic -Werror -fPIC -fvisibility=hidden"
if pkg-config --exists cairo x11 2>/dev/null; then
    libs=$(pkg-config --libs cairo x11)
else
    libs="-l:libcairo.so.2 -l:libX11.so.6"
fi
$CC $CFLAGS -shared -Wl,-z,defs processor.c -lm -o "$bundle/processor.so"
$CC $CFLAGS -shared -Wl,-z,defs editor.c -lm $libs -o "$bundle/editor.so"
if [ "${1:-}" = "--preview" ]; then
    $CC $CFLAGS -DPREVIEW editor.c -lm $libs -o "$bundle/../preview-render"
    "$bundle/../preview-render" "$bundle/../Preview.png"
    rm "$bundle/../preview-render"
fi
echo "Built $bundle"
