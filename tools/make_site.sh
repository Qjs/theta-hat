#!/bin/sh
# Collect the web build into one folder for any static host: tools/make_site.sh build-web site
set -eu
[ $# -eq 2 ] || { echo "Usage: $0 BUILD_FOLDER NEW_FOLDER" >&2; exit 2; }
build=$1 site=$2
[ ! -e "$site" ] || { echo "$site exists already. Name a new folder." >&2; exit 1; }
sdl=$(ls "$(em-config CACHE)"/ports/sdl3/SDL-release-*/LICENSE.txt)
[ -f "$sdl" ] || { echo "Expected one SDL licence, found: $sdl" >&2; exit 1; }
mkdir -p "$site"
cp "$build/theta-hat.html" "$site/index.html"
for file in theta-hat.js theta-hat.wasm theta-hat-worker.js theta-hat-worker.wasm; do cp "$build/$file" "$site/"; done
cp -R "$build/mcp/licences" "$site/licences"
cp "$sdl" "$site/licences/SDL.txt"
