Bitcoin Purity GUI uses the Qt framework. The Qt 6.8.4 runtime modules
Qt Core, Gui, Widgets, Network and, where enabled, Qt D-Bus are
available under the GNU Lesser
General Public License version 3. The accompanying LGPL-3.0.txt and
GPL-3.0.txt contain the license texts.

The other notices in this directory cover third-party code bundled with
Qt Base, including double-conversion, HarfBuzz, libpng, PCRE2 (including
SLJIT) and zlib. Each notice retains the upstream copyright and terms.

When Qt's JPEG image plugin uses bundled libjpeg-turbo, the following
acknowledgment applies: This software is based in part on the work of the
Independent JPEG Group. The license terms and copyrights are included in
libjpeg-turbo.txt, libjpeg-ijg.txt and libjpeg-copyright.txt.

Qt Core also includes TinyCBOR (Copyright (C) 2015-2021 Intel Corporation)
and Robert Penner's easing equations. Qt Gui includes the smooth scaling
algorithm derived from Imlib2 and X11 region code. See tinycbor.txt,
easing.txt, image-scaling.txt and x-region.txt for their license terms.

On Unix, Qt Core can use forkfd to monitor child processes. Qt Gui builds
with Markdown reading enabled can include the MD4C parser. Their MIT
copyright and license notices are in forkfd.txt and md4c.txt.

Qt Network can use Chromium's lookup code from libpsl and an embedded
copy of the Mozilla Public Suffix List. See libpsl.txt for the BSD terms
and public-suffix-list.txt for the Mozilla Public License 2.0. The list
was originally provided by Jo Hermans and is maintained by the Public
Suffix List project. The corresponding code and data are included under
src/3rdparty/libpsl in the matching Qt Base sources.

Portions of this software are copyright (C) 2000-2016 The FreeType Project
(www.freetype.org). All rights reserved. Qt Gui uses the FreeType gray
rasterizer under the FreeType Project License in freetype-raster.txt.

Qt D-Bus uses definitions from libdbus-1 headers. Their upstream notice
is in libdbus-headers.txt and the Academic Free License is in AFL-2.1.txt.
The Qt XCB platform plugin can include XCB-XInput under the MIT terms in
xcb-xinput.txt. Copyright (C) 2001-2006 Bart Massey, Jamey Sharp and Josh
Triplett; Copyright (C) 2006 Peter Hutterer; Copyright (C) 2013 Daniel
Martin.
The Linux Depends XCB platform plugin links xcb-util-cursor. Its copyright
notices and permission terms are in xcb-util-cursor.txt.

Camera-enabled GUI builds use Qt Multimedia, available under LGPLv3.
The native macOS build uses Qt's Darwin media plugin and uses the qsb
tool from Qt Shader Tools to compile multimedia shaders during the build.

The Linux Depends GUI uses the Qt OpenSSL backend and statically links
OpenSSL 3.5.10 (libssl and libcrypto). The accompanying openssl.txt
contains the OpenSSL project's Apache License, Version 2.0.

Windows Qt builds may use D3D12 Memory Allocator, the Wintab API headers
and the IAccessible2 IDL specification. Their terms appear in
d3d12-memory-allocator.txt, wintab.txt and iaccessible2.txt. The IAccessible2
specification credits Sun Microsystems, Inc. (2000, 2006), IBM Corporation
(2006) and the Linux Foundation (2007, 2010, 2012, 2013). IAccessible2 is a
trademark of the Linux Foundation.

For GitHub Linux release builds, bitcoin-purity-<version>-linux-qt-sources.tar
contains the pinned Qt inputs for x86_64 and ARM64. Verify it against the
release SHA256SUMS, then extract it into depends/sources in the matching
Bitcoin Purity source tree. Its Qt recipe lists the build options and patches,
including the shared INI compatibility patch in depends/vcpkg-ports/purity-qt6.

To rebuild a GitHub Linux GUI with a modified Qt, add the target Qt patch
to the Depends recipe as described in steps 1 and 2 below. Use the native
architecture and build prerequisites of the matching Linux job in
.github/workflows/release.yml. From the project root, run:

    make -C depends -j4 NO_USDT=1
    prefix=$(make --no-print-directory -s -C depends NO_USDT=1 print-host_prefix)
    export DEPENDS_TOOLCHAIN="${prefix#host_prefix=}/toolchain.cmake"
    export BUILD_TYPE=Release

Run that job's Configure command in a fresh build directory, then run
"cmake --build build --target bitcoin-qt". The executable is build/bin/bitcoin-qt.
Use a fresh regtest data directory to verify the behavior changed by your patch.

For native GitHub macOS builds, verify bitcoin-purity-<version>-macos-qt-sources.tar
against SHA256SUMS. It contains separate Git source archives for Qt Base,
Tools, Translations, Shader Tools and Multimedia. Their pinned commits and
build commands are in .github/scripts/build-macos-qt.sh in the matching
Bitcoin Purity source tree.

Rebuilding the statically linked GUI with modified Qt (Guix packages)

Start with the Bitcoin Purity source revision matching the identifier on
the binary package. The application source, Depends recipes, Qt patches and
Guix build scripts must all come from that revision. See contrib/guix/README.md
in that source tree for host prerequisites, disk space and target SDKs.
depends/packages/qt_details.mk lists the upstream source files and SHA256
digests. depends/packages/qt.mk describes the target build and applies the
patches from depends/patches/qt.

If starting from the Guix dist-archive source tarball, verify it against
the matching SHA256SUMS.part first. Extract it in a fresh directory and
enter its top-level bitcoinpurity-* directory. The Guix build helper reads
Git HEAD. Before building or changing any files, create a local baseline:

    git init
    git add --force -- .
    git commit -m "Import verified Bitcoin Purity source archive"

Run those commands only in the freshly extracted tree. Keep the original
archive and its checksum to identify the release; the import has a new
local commit ID. The companion dist-archive/<distname>-qt-sources.tar contains the six
pinned Qt downloads. Verify it against the same SHA256SUMS.part. From the
application source root, create depends/sources and extract that tar into
it before running the build. If using SOURCES_PATH, extract it there
instead. Depends verifies each Qt input against its recipe digest.

For example, to rebuild the x86_64 Linux GUI with a local change to Qt Base:

1. Work in a separate Git checkout of the matching revision. Put your patch
   in depends/patches/qt. Use the same paths relative to the unpacked Qt tree
   as the existing patches (for example, qtbase/src/...).
2. In depends/packages/qt.mk add the filename to $(package)_patches and
   apply it in $(package)_preprocess_cmds after the existing target patches.
   This includes your patch in the Depends cache key. Commit the patch and
   recipe changes locally so the Guix source archive includes both.
3. From the checkout root, run:
       env HOSTS=x86_64-linux-gnu ./contrib/guix/guix-build
   For another Guix target, substitute the target triplet for that package.
   This recompiles and links the application against your modified Qt.
4. Locate the new archive in the output directory printed by guix-build.
   Extract it to a fresh directory and use its bin/bitcoin-qt on a machine
   supporting that target. For an observable Qt change, check the changed
   behavior there using a fresh regtest data directory.

For the Guix Windows package, use HOSTS=x86_64-w64-mingw32 in step 3.
Copy the resulting <distname>-win64-pgpverifiable.zip to Windows and
extract it. Open PowerShell in the extracted directory containing bin.
For example, to check a change to the string returned by qVersion():

    $data = Join-Path $env:TEMP ("purity-regtest-" + [guid]::NewGuid())
    New-Item -ItemType Directory -Path $data | Out-Null
    & .\bin\bitcoin-qt.exe -regtest "-datadir=$data" -listen=0 -networkactive=0

Complete GUI startup, then close it normally. In the same shell, run:

    Select-String -LiteralPath "$data\regtest\debug.log" -SimpleMatch '(static), plugin=windows'

Check that the Qt version in the matching line includes your change.

Rebuilding the native Windows static GUI (MSVC packages)

Use the matching Bitcoin Purity source tree and the VS 2022 prerequisites
in doc/build-windows-msvc.md, including the host icon tools. This build
uses depends/vcpkg-ports/purity-qt6/portfile.cmake and the adjacent
qt-sources.cmake. For GitHub Windows releases, verify
bitcoin-purity-<version>-windows-qt-sources.tar against SHA256SUMS.
Extract the four module archives into the directory named by
VCPKG_DOWNLOADS. Leave the inner .tar.gz files intact so vcpkg can use
them directly. They contain Qt Base, Tools, Translations and the Qt
top-level build files at the commits listed in qt-sources.cmake.

To change Qt Base, place your patch beside portfile.cmake. Use paths
relative to the Qt Base repository (for example, src/corelib/...), and
append its filename to the patch list in the fetch_qt_module(qtbase ...) call
in qt-sources.cmake. Keep the pinned revision and existing patches. From the project root in a VS 2022 x64 developer shell, choose
fresh, short, writable build paths. For example:

    cmake --preset vs2022-static -B b-relink -DVCPKG_INSTALL_OPTIONS="--x-buildtrees-root=C:\qt-bld"
    cmake --build b-relink --config Release --target bitcoin-qt

The preset selects x64-windows-static. Run b-relink\bin\Release\bitcoin-qt.exe
with an isolated regtest data directory and check the behavior changed by
your patch. For a qVersion() change, check the Qt line in regtest\debug.log.
