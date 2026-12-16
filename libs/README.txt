Amiga disk libraries, included for convenience. Neither of them is part of
ami68x or covered by its licence: they belong to their authors.

workbench.library 40.5 (24.5.93) from AmigaOS 3.1
-------------------------------------------------
The rights belong to Cloanto, which offers it as a free download here:

  https://www.amigaforever.com/classic/download/
  (Workbench-Library-40-5.lha, "needed on disk if not included in 3.1 ROM")

It is included as is. tools/get-wblib.sh downloads it again from Cloanto's site.

SHA-256: 48c627724adf5ffe3ba8373c4b45a7057015980cf82982b0e1b3250b7b3fe7cb

icon.library 46.4 (IconLib 46.4.605) by Peter Keunecke
------------------------------------------------------
A replacement icon.library, freeware, written from scratch and independent
of the AmigaOS copyright (from its documentation: "This program is
freeware. ... This icon.library is completely independent and free of the
AmigaOS copyright."). Copyright 2007-2026 Peter Keunecke. Distributed on
Aminet (util/libs/IconLib_46.4.lha); this is Libs/icon.library from the
archive, the version for 68020 and higher, as is.

It also reads colour icons (NewIcons, GlowIcons/OS 3.5, PNG). ami68x has
its own icon.library: this one is used only if requested with -L.

SHA-256: 16dd0e0fa1ef32d7215ffe79225daffd9a8a4861e8b183dd16802789dc30aff7

Usage
-----
  ami68x -L workbench.library -A LIBS=libs -M DF0=wb.adf DF0:C/LoadWB

with the IconLib icon.library (experimental: some GlowIcons on an 8-colour
screen still come out empty; the ami68x one shows them in colour):

  ami68x -L workbench.library -L icon.library -A LIBS=libs -M DF0=wb.adf DF0:C/LoadWB
