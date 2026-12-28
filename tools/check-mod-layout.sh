#!/usr/bin/env bash
# Compare every field, alignment and size seen by a native Android mod.
set -eu
: "${ANDROID_HOME:?Set ANDROID_HOME}"
clang="$ANDROID_HOME/ndk/26.3.11579264/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android21-clang"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
if [ "$#" = 0 ]; then
    git archive 1eb1766 SonicMania | tar -x -C "$work"
    set -- "$work"
fi
dump() (
    cd "$1/SonicMania"
    echo '#include "Game.h"' | "$clang" -x c -I. -IObjects -DRETRO_REVISION=3 -DRETRO_USE_MOD_LOADER=1 \
        -DRETRO_MOD_LOADER_VER=2 -DGAME_INCLUDE_EDITOR=1 -Xclang -fdump-record-layouts-complete -fsyntax-only -
)
dump "$1" > "$work/base.txt"
dump . > "$work/build.txt"
diff -u "$work/base.txt" "$work/build.txt"
grep -c 'Dumping AST Record Layout' "$work/build.txt"
