#!/bin/bash
# Draws the screens the READMEs and the site show, in English (docs/screens) and in Portuguese (docs/screens/pt-BR), and
# the site's color choices (site/public/looks). Needs what tools/test.sh needs (or its container) and ImageMagick.
set -euo pipefail
cd "$(dirname "$0")/.."
declare -A PAGES
SCREENS=(home details menu games games-platforms list mosaic showcase panel games-search games-servers games-offer-there transfers apps files folders
	plugins plugin-details pad-test pad-map look picker languages general covers-list network system search-typed)
# Each on the page of what it shows.
PAGES=([pad-map]=controllers [assistants]=assistants)
LOOKS=()
for accent in 0 1 2 3 4 5; do for ground in 0 1 2 3; do LOOKS+=("look-$accent-$ground"); done; done

drawn=$(mktemp -d)
trap 'rm -rf "$drawn"' EXIT
# Without cmake here, the container tools/build.sh makes has it.
here() { "$@"; }
command -v cmake >/dev/null || here() { podman run --rm -v "$PWD:/src:z" -v "$drawn:$drawn:z" -w /src localhost/xtreme360-build "$@"; }
here cmake -S . -B build-host >/dev/null
here cmake --build build-host -j --target ui_preview >/dev/null
jobs=$(nproc)

for language in en pt-BR; do
	mkdir -p "$drawn/$language" "site/public/looks/$language" "site/public/plugins/$language"
	option=(); screens=docs/screens/pt-BR
	[ "$language" = en ] && option=(--en) && screens=docs/screens
	here bash -c 'printf "%s\n" "${@:3}" | xargs -P "$(nproc)" -I{} build-host/ui_preview $1 $2 {}' _ "$drawn/$language" "${option[*]}" \
		"${SCREENS[@]}" "${!PAGES[@]}" "${LOOKS[@]}"
	printf '%s\n' "${SCREENS[@]}" | xargs -P "$jobs" -I{} magick "$drawn/$language/{}.tga" -resize 1280x -strip -colors 256 "PNG8:$screens/{}.png"
	printf '%s\n' "${LOOKS[@]}" | xargs -P "$jobs" -I{} magick "$drawn/$language/{}.tga" -strip -quality 88 "site/public/looks/$language/{}.webp"
	for screen in "${!PAGES[@]}"; do
		magick "$drawn/$language/$screen.tga" -resize 1280x -strip -quality 88 "site/public/plugins/$language/${PAGES[$screen]}.webp"
	done
done
