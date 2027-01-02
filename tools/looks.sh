#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Draws Home in each of the launcher's colors for the site's picker (site/public/looks), with the covers of free games in a
# folder: ucity.png, ucity-wide.jpg, and the same for herun and miniplanets. Needs the container of tools/build.sh and ImageMagick.
#   tools/looks.sh <folder>
set -euo pipefail
art=$(realpath "$1")
cd "$(dirname "$0")/.."
drawn=$(mktemp -d)
trap 'rm -rf "$drawn"' EXIT
mkdir "$drawn/art" && cp "$art"/* "$drawn/art"
podman run --rm -v "$PWD:/src:z" -v "$drawn:/drawn:z" -w /src -e ART=/drawn/art localhost/xtreme360-build bash -euo pipefail -c '
	cmake -S . -B build-host >/dev/null 2>&1
	cmake --build build-host -j "$(nproc)" --target ui_preview >/dev/null
	mkdir -p /drawn/en /drawn/pt-BR
	for language in "en --en" pt-BR; do for accent in {0..5}; do for ground in {0..3}; do echo "/drawn/$language look-$accent-$ground"; done; done; done |
		xargs -P "$(($(nproc) / 2 + 1))" -L1 sh -c '\''cd "$(mktemp -d)" && exec /src/build-host/ui_preview "$@"'\'' picture'
for language in en pt-BR; do
	mkdir -p "site/public/looks/$language"
	for picture in "$drawn/$language"/*.tga; do echo "$picture" "site/public/looks/$language/$(basename "$picture" .tga).webp"; done
done | xargs -P "$(($(nproc) / 2 + 1))" -L1 sh -c 'magick "$0" -resize 1280x -strip -quality 88 "$1"'
