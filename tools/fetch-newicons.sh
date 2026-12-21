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
    # Aminet and its mirrors are sometimes down (503, a transfer cut off):
    # several mirrors, several rounds a while apart. Plain http is fine, the
    # archive is checked against its SHA-256 below
    for round in 1 2 3 4; do
        for url in https://aminet.net/util/wb/NewIcons46.lha http://aminet.net/util/wb/NewIcons46.lha \
                   http://de.aminet.net/util/wb/NewIcons46.lha http://uk.aminet.net/util/wb/NewIcons46.lha \
                   http://us.aminet.net/util/wb/NewIcons46.lha; do
            curl -fsSL --retry 3 --retry-all-errors --connect-timeout 20 -A ami68x-build -o "$CACHE.part" "$url" \
                && [ "$(sha "$CACHE.part")" = "$SUM" ] && mv "$CACHE.part" "$CACHE" && break 2
            rm -f "$CACHE.part"
        done
        if [ $round -lt 4 ]; then sleep 60; fi
    done
fi
[ -f "$CACHE" ] || { echo "NewIcons46.lha: download failed" >&2; exit 1; }
[ "$(sha "$CACHE")" = "$SUM" ] || { echo "NewIcons46.lha: not the Aminet archive (SHA-256)" >&2; rm -f "$CACHE"; exit 1; }
cp "$CACHE" "$DIR/NewIcons46.lha"
