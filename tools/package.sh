#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the launcher as it's published, without what only tests use, and packs it into dist/, ready for a USB drive.
set -euo pipefail
cd "$(dirname "$0")/.."
CACHE="${XTREME360_CACHE:-$HOME/.cache/xtreme360}"
VERSION=$(sed -n 's/^project(xtreme360 VERSION \([0-9.]*\) .*/\1/p' CMakeLists.txt)-beta
# What's published can be made again from a commit, by anyone. Nothing else can.
unchanged() {
	local changes library
	changes=$(git status --porcelain
		for library in third_party/*/; do
			[ ! -e "$library/.git" ] || changed_in "${library%/}"
		done)
	[ -z "$changes" ] || { printf '%s\n%s\n' "$1" "$changes" >&2; exit 1; }
}
# What a library has that's neither its own nor of our patches, which tools/build.sh puts in it.
changed_in() {
	local index patch
	index=$(mktemp -u)
	GIT_INDEX_FILE=$index git -C "$1" read-tree HEAD
	if ! git -C "$1" diff --quiet HEAD; then
		for patch in third_party/patches/*.patch; do
			case "$patch" in */imgui-*) [ "$1" = third_party/imgui-xenon ] ;; *) [ "$1" = third_party/xsdk ] ;; esac || continue
			GIT_INDEX_FILE=$index git -C "$1" apply --cached "$PWD/$patch"
		done
	fi
	GIT_INDEX_FILE=$index git -C "$1" status --porcelain --untracked-files=all | grep -v '^[^? ] ' | sed "s|^|$1: |" || true
	rm -f "$index"
}
unchanged "There are changes that aren't committed, so nobody could make this release again. Commit them first:"
# What this version keeps of the user's. Every later one is tested to read it whole.
if [ ! -d "tests/kept/${VERSION%-beta}" ]; then
	echo "First make tests/kept/${VERSION%-beta}, run build-host/test_core --keep with it, and commit it" >&2
	exit 1
fi
DEV=OFF tools/build.sh
unchanged "The files changed while it was built. Commit them and begin again:"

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
cp third_party/curl-xenon/COPYING "$L/curl.txt"
cp third_party/mbedtls-xenon/LICENSE "$L/mbedtls.txt"
cp "$CACHE"/work/src/newlib-*/COPYING.NEWLIB "$L/newlib.txt"

# It goes over the one that's there, so nothing in it may take the place of what the user has.
if [ -n "$(find dist/Xtreme360 -name '*.json')" ]; then
	echo "The package has files the user keeps" >&2
	exit 1
fi

cd dist
zip -qr -X "Xtreme360-$VERSION.zip" Xtreme360
# What the launcher updates itself from. It only takes what this key signed, so the key never leaves its owner's computer.
KEY="${XTREME360_KEY:-$HOME/.config/xtreme360/update-key.pem}"
FILES=("Xtreme360-$VERSION.zip")
if [ -f "$KEY" ]; then
	cp Xtreme360/default.xex Xtreme360.xex
	printf '{"app":"xtreme360","version":"%s","file":"Xtreme360.xex","size":%s,"sha256":"%s"}\n' "${VERSION%-beta}" "$(stat -c %s Xtreme360.xex)" \
		"$(sha256sum Xtreme360.xex | cut -d' ' -f1)" > update.json
	openssl dgst -sha256 -sign "$KEY" -out update.json.sig update.json
	openssl dgst -sha256 -verify ../keys/update.pub.pem -signature update.json.sig update.json
	FILES+=(Xtreme360.xex update.json update.json.sig)
else
	echo "No key at $KEY: packed without what the launcher updates itself from."
fi
sha256sum "${FILES[@]}" > SHA256SUMS.txt
cat SHA256SUMS.txt
echo "Made from $(git rev-parse HEAD)"
