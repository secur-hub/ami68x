#!/bin/sh
# Builds ami68x-windows.zip (ami68x.exe, ami68xw.exe, libs/workbench.library, libs/icon.library, NewIcons46.lha, LEGGIMI.txt, README.txt)
# on Linux: needs gcc-mingw-w64-x86-64, curl, make, python3. SDL2's mingw
# package, zlib and libpng are downloaded (checked by SHA-256) into
# build-win-deps/ and the last two built for mingw.
#
#   tools/build-windows.sh            -> ami68x-windows.zip
set -e
cd "$(dirname "$0")/.."
DEPS=$PWD/build-win-deps
mkdir -p "$DEPS"

fetch() {   # url file sha256
    [ -f "$DEPS/$2" ] || curl -fsSL -o "$DEPS/$2" "$1"
    echo "$3  $DEPS/$2" | sha256sum -c --quiet - || { rm -f "$DEPS/$2"; echo "$2: wrong checksum" >&2; exit 1; }
}
fetch https://github.com/libsdl-org/SDL/releases/download/release-2.30.9/SDL2-devel-2.30.9-mingw.tar.gz \
      sdl2.tar.gz b188d165dc4a0372042bff3d0c18e9bb90772581e92a7b8b47b521b47714f75c
fetch https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz \
      zlib.tar.gz 9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
fetch http://archive.ubuntu.com/ubuntu/pool/main/libp/libpng1.6/libpng1.6_1.6.43.orig.tar.gz \
      libpng.tar.gz fecc95b46cf05e8e3fc8a414750e0ba5aad00d89e9fdf175e94ff041caf1a03a

SDL2=$DEPS/SDL2-2.30.9/x86_64-w64-mingw32
[ -d "$SDL2" ] || tar -xzf "$DEPS/sdl2.tar.gz" -C "$DEPS"

PNG=$DEPS/png
if [ ! -f "$PNG/lib/libpng16.a" ]; then
    mkdir -p "$PNG/lib" "$PNG/include"
    tar -xzf "$DEPS/zlib.tar.gz" -C "$DEPS"
    (cd "$DEPS/zlib-1.3.1" && make -f win32/Makefile.gcc PREFIX=x86_64-w64-mingw32- libz.a >/dev/null &&
     cp libz.a "$PNG/lib/" && cp zlib.h zconf.h "$PNG/include/")
    tar -xzf "$DEPS/libpng.tar.gz" -C "$DEPS"
    (cd "$DEPS/libpng-1.6.43" &&
     ./configure --host=x86_64-w64-mingw32 --prefix="$PNG" --disable-shared --enable-static \
         CPPFLAGS="-I$PNG/include" LDFLAGS="-L$PNG/lib" >/dev/null &&
     make -j4 >/dev/null && make install >/dev/null)
fi

make windows SDL2_WIN="$SDL2" PNG_WIN="$PNG" -j4

OUT=$PWD/build-win-deps/zip/ami68x-windows
rm -rf "$PWD/build-win-deps/zip"
mkdir -p "$OUT/libs" "$OUT/tools"
cp ami68x.exe ami68xw.exe "$OUT/"
cp libs/workbench.library libs/icon.library libs/LEGGIMI.txt libs/README.txt "$OUT/libs/"
cp tools/crea-hdf-wb31.py tools/mkadf.py "$OUT/tools/"
tools/fetch-newicons.sh "$OUT"                  # the icon set for -I, intact
cp dist/logo/ami68x-sfondo.png "$OUT/"         # the Workbench wallpaper crea-hdf-wb31.py puts in the HDF
sed 's/$/\r/' dist/windows/LEGGIMI.txt > "$OUT/LEGGIMI.txt"
sed 's/$/\r/' dist/windows/README.txt > "$OUT/README.txt"
sed 's/$/\r/' dist/NOTICES.txt > "$OUT/NOTICES.txt"
rm -f ami68x-windows.zip
(cd "$PWD/build-win-deps/zip" && python3 -c "
import zipfile, os
with zipfile.ZipFile('../../ami68x-windows.zip', 'w', zipfile.ZIP_DEFLATED) as z:
    for root, _, files in os.walk('ami68x-windows'):
        for f in sorted(files): z.write(os.path.join(root, f))
")
echo "ami68x-windows.zip"
