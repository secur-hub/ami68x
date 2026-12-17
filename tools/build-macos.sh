#!/bin/sh
# Builds ami68x-macos.zip (ami68x, libs/workbench.library, libs/icon.library, NewIcons46.lha, LEGGIMI.txt, README.txt)
# on a Mac with the Xcode command line tools and cmake. SDL2 and libpng are
# downloaded (checked by SHA-256) into build-mac-deps/ and built as static
# libraries, so the ami68x binary needs nothing else installed.
#
# The binary is x86-64, because the JIT writes x86-64 code: it runs natively
# on Intel Macs and through Rosetta 2 on Apple Silicon (M1 and later), where
# it is still much faster than interpreting 68k code on the ARM side.
#
#   tools/build-macos.sh            -> ami68x-macos.zip
set -e
cd "$(dirname "$0")/.."
DEPS=$PWD/build-mac-deps
P=$DEPS/prefix
ARCH="-arch x86_64 -mmacosx-version-min=10.15"
mkdir -p "$DEPS"

fetch() {   # url file sha256
    [ -f "$DEPS/$2" ] || curl -fsSL -o "$DEPS/$2" "$1"
    echo "$3  $DEPS/$2" | shasum -a 256 -c --quiet - || { rm -f "$DEPS/$2"; echo "$2: wrong checksum" >&2; exit 1; }
}
fetch https://github.com/libsdl-org/SDL/releases/download/release-2.30.9/SDL2-2.30.9.tar.gz \
      sdl2.tar.gz 24b574f71c87a763f50704bbb630cbe38298d544a1f890f099a4696b1d6beba4
fetch http://archive.ubuntu.com/ubuntu/pool/main/libp/libpng1.6/libpng1.6_1.6.43.orig.tar.gz \
      libpng.tar.gz fecc95b46cf05e8e3fc8a414750e0ba5aad00d89e9fdf175e94ff041caf1a03a

if [ ! -f "$P/lib/libSDL2.a" ]; then
    tar -xzf "$DEPS/sdl2.tar.gz" -C "$DEPS"
    cmake -S "$DEPS/SDL2-2.30.9" -B "$DEPS/sdl-build" -DCMAKE_BUILD_TYPE=Release \
          -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_DEPLOYMENT_TARGET=10.15 \
          -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST=OFF -DCMAKE_INSTALL_PREFIX="$P" >/dev/null
    cmake --build "$DEPS/sdl-build" -j4 >/dev/null
    cmake --install "$DEPS/sdl-build" >/dev/null
fi
if [ ! -f "$P/lib/libpng16.a" ]; then
    tar -xzf "$DEPS/libpng.tar.gz" -C "$DEPS"
    (cd "$DEPS/libpng-1.6.43" &&
     ./configure --host=x86_64-apple-darwin --prefix="$P" --disable-shared --enable-static \
         CC="clang $ARCH" >/dev/null &&
     make -j4 >/dev/null && make install >/dev/null)
fi

# only static libraries in $P/lib: -lSDL2 is libSDL2.a
SDL_LIBS=$("$P/bin/sdl2-config" --static-libs)
export PKG_CONFIG_PATH="$P/lib/pkgconfig"
rm -rf build ami68x
make -j4 CC="clang $ARCH" \
     SDL_CFLAGS="-I$P/include -I$P/include/SDL2 -D_THREAD_SAFE" SDL_LIBS="$SDL_LIBS" \
     PNG_LIBS="$P/lib/libpng16.a -lz"
file ami68x
otool -L ami68x

OUT=$DEPS/zip/ami68x-macos
rm -rf "$DEPS/zip"
mkdir -p "$OUT/libs" "$OUT/tools"
cp ami68x "$OUT/"
cp libs/workbench.library libs/icon.library libs/LEGGIMI.txt libs/README.txt "$OUT/libs/"
cp tools/crea-hdf-wb31.py tools/mkadf.py "$OUT/tools/"
tools/fetch-newicons.sh "$OUT"                  # the icon set for -I, intact
cp dist/logo/ami68x-sfondo.png "$OUT/"         # the Workbench wallpaper crea-hdf-wb31.py puts in the HDF
cp dist/macos/LEGGIMI.txt "$OUT/LEGGIMI.txt"
cp dist/macos/README.txt "$OUT/README.txt"
cp dist/NOTICES.txt "$OUT/NOTICES.txt"
cp dist/logo/ami68x.png "$OUT/"                # the logo, for Finder (Get Info)
rm -f ami68x-macos.zip
(cd "$DEPS/zip" && zip -qry ../../ami68x-macos.zip ami68x-macos)
echo "ami68x-macos.zip"
