#!/bin/bash
# Builds the launcher as it's published, without what only tests use, and packs it into dist/, ready for a USB drive.
set -euo pipefail
cd "$(dirname "$0")/.."
CACHE="${XTREME360_CACHE:-$HOME/.cache/xtreme360}"
VERSION=$(sed -n 's/^project(xtreme360 VERSION \([0-9.]*\) .*/\1/p' CMakeLists.txt)-beta
DEV=OFF tools/build.sh

rm -rf dist
mkdir -p dist/Xtreme360/licenses
cp build-xbox/xtreme360.xex dist/Xtreme360/default.xex
sed "s/@VERSION@/$VERSION/" tools/package-readme.txt > dist/Xtreme360/LEIA-ME.txt
L=dist/Xtreme360/licenses
cp LICENSE "$L/Xtreme360-GPL-3.0.txt"
cp THIRD_PARTY_NOTICES.md "$L/"
cp third_party/xsdk/LICENSE "$L/xsdk.txt"
cp third_party/imgui-xenon/LICENSE.txt "$L/imgui-xenon.txt"
cp third_party/open-avatar-lib/LICENSE "$L/open-avatar-lib.txt"
cp assets/fonts/OFL.txt "$L/fonts-OFL.txt"
sed -n '1,/^\*\//p' third_party/cjson/cJSON.c | head -22 > "$L/cJSON.txt"
sed -n '/^This software is available under 2 licenses/,$p' third_party/stb/stb_image.h > "$L/stb_image.txt"
cp "$CACHE"/work/src/newlib-*/COPYING.NEWLIB "$L/newlib.txt"

cd dist
zip -qr -X "Xtreme360-$VERSION.zip" Xtreme360
sha256sum "Xtreme360-$VERSION.zip" > SHA256SUMS.txt
cat SHA256SUMS.txt
