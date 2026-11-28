#!/usr/bin/env bash
# Build the WebAssembly version and assemble a static site in dist-web/.
# Needs emsdk on PATH (source /opt/emsdk/emsdk_env.sh).
set -euo pipefail
cd "$(dirname "$0")/.."
BUILD=${BUILD:-$(git rev-parse --short HEAD 2>/dev/null || date +%Y%m%d%H%M)}
emcmake cmake -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release -DPLATFORM=Emscripten -DRETRO_SUBSYSTEM=SDL2 -DGAME_STATIC=ON >/dev/null
cmake --build build-web -j"$(nproc)"
rm -rf dist-web && mkdir -p dist-web
cp build-web/dependencies/RSDKv5/RSDKv5U.js build-web/dependencies/RSDKv5/RSDKv5U.wasm dist-web/
cp web/*.js web/*.html web/*.webmanifest web/*.svg dist-web/
sed -i "s/__BUILD__/${BUILD}/g" dist-web/map.html dist-web/map.js
cp controls/layout.json dist-web/layout.json
cp web/object-groups.json dist-web/
sed -i "s/__BUILD__/${BUILD}/g" dist-web/index.html dist-web/boot.js
echo "$BUILD" > dist-web/BUILD
echo "dist-web ready (build $BUILD)"
