#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Build the WebAssembly version and assemble a static site in dist-web/.
# Needs emsdk on PATH (source /opt/emsdk/emsdk_env.sh).
set -euo pipefail
cd "$(dirname "$0")/.."
BUILD=${BUILD:-$(git rev-parse --short HEAD 2>/dev/null || date +%Y%m%d%H%M)}
emcmake cmake -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release -DPLATFORM=Emscripten -DRETRO_SUBSYSTEM=SDL2 -DGAME_STATIC=ON >/dev/null
cmake --build build-web -j"$(nproc)" --target SonicMania
# the engine link does not depend on libGame.a, so force a re-link to pick up game-code changes
rm -f build-web/dependencies/RSDKv5/RSDKv5U.wasm build-web/dependencies/RSDKv5/RSDKv5U.js
cmake --build build-web -j"$(nproc)"
rm -rf dist-web && mkdir -p dist-web
cp build-web/dependencies/RSDKv5/RSDKv5U.js build-web/dependencies/RSDKv5/RSDKv5U.wasm dist-web/
cp web/*.js web/*.html web/*.webmanifest web/*.svg dist-web/
sed -i "s/__BUILD__/${BUILD}/g" dist-web/map.html dist-web/map.js
cp controls/layout.json dist-web/layout.json
cp web/object-groups.json dist-web/
sed -i "s/__BUILD__/${BUILD}/g" dist-web/index.html dist-web/boot.js
# game data: DATA_URL = where the page downloads Data.rsdk from (a copy you are allowed to share);
# empty (the default) = each player picks their own file
DATA_URL=${DATA_URL-}
sed -i "s|__DATA_URL__|${DATA_URL}|g" dist-web/boot.js
# /mobile/ = same page, touch layout; assets resolve from the site root
mkdir -p dist-web/mobile
sed 's|<!--SM_MOBILE-->|<base href="../"><script>window.SM_MOBILE = true;</script>|' dist-web/index.html > dist-web/mobile/index.html
echo "$BUILD" > dist-web/BUILD
echo "dist-web ready (build $BUILD)"
