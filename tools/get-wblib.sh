#!/bin/sh
# Scarica la workbench.library 40.5 dal sito di Cloanto, che la offre in
# download gratuito (https://www.amigaforever.com/classic/download/), e la
# mette in una cartella LIBS per ami68x. Il file resta di Cloanto: ami68x non
# lo contiene né lo ridistribuisce.
#
#   tools/get-wblib.sh [cartella]        (default ~/.ami68x/libs)
#   ami68x -L workbench.library -A LIBS=~/.ami68x/libs -M DF0=wb.adf DF0:C/LoadWB
set -e
URL=${AMI68X_WBLIB_URL:-https://cdn.cloanto.com/pub/amiga/Workbench-Library-40-5.lha}
SHA=48c627724adf5ffe3ba8373c4b45a7057015980cf82982b0e1b3250b7b3fe7cb   # workbench.library 40.5
DEST=${1:-$HOME/.ami68x/libs}

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
echo "scarico $URL"
curl -fsSL -o "$tmp/wb.lha" "$URL"
cd "$tmp"
if command -v lha >/dev/null; then lha -xq wb.lha
elif command -v 7z >/dev/null; then 7z x -y wb.lha >/dev/null
elif command -v bsdtar >/dev/null; then bsdtar -xf wb.lha
else echo "serve lha, 7z o bsdtar per aprire l'archivio" >&2; exit 1
fi
lib=$(find . -name workbench.library | head -n 1)
[ -n "$lib" ] || { echo "workbench.library non trovata nell'archivio" >&2; exit 1; }
sum=$(sha256sum "$lib" 2>/dev/null || shasum -a 256 "$lib")
[ "${sum%% *}" = "$SHA" ] || echo "attenzione: workbench.library diversa dalla 40.5 attesa" >&2
mkdir -p "$DEST"
cp "$lib" "$DEST/workbench.library"
echo "workbench.library -> $DEST"
