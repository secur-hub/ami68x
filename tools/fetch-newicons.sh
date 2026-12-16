#!/bin/sh
# Copies NewIcons46.lha, as Aminet has it, into the directory given (the
# release zip's): NewIcons 4.6 is freeware, freely distributable as long as
# the archive remains intact, so it is checked against its SHA-256 and put
# there unchanged. Downloaded once into build-icons/ (not in the repository).
#   tools/fetch-newicons.sh <dir>
set -e
DIR=$1
SUM=143250aa4e5066efb77444f26f1e147b309855611a22574bdcdbf64ac2b4fcea
CACHE=build-icons/NewIcons46.lha
mkdir -p build-icons
sha() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
if [ ! -f "$CACHE" ] || [ "$(sha "$CACHE")" != "$SUM" ]; then
    rm -f "$CACHE"
    for url in https://aminet.net/util/wb/NewIcons46.lha https://de.aminet.net/util/wb/NewIcons46.lha; do
        curl -fsSL --retry 3 -A ami68x-build -o "$CACHE.part" "$url" && mv "$CACHE.part" "$CACHE" && break
    done
fi
[ -f "$CACHE" ] || { echo "NewIcons46.lha: download failed" >&2; exit 1; }
[ "$(sha "$CACHE")" = "$SUM" ] || { echo "NewIcons46.lha: not the Aminet archive (SHA-256)" >&2; rm -f "$CACHE"; exit 1; }
cp "$CACHE" "$DIR/NewIcons46.lha"
