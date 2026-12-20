#!/usr/bin/env bash
# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech.
#
# QElectroTech is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 2 of the License, or
# (at your option) any later version.
#
# QElectroTech is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.

# Builds QElectroTech for WebAssembly (Qt for WebAssembly, multithread).
#
# Needs:
#   - Emscripten active in this shell (source <emsdk>/emsdk_env.sh), at the
#     exact version the Qt below was built with: see the table in
#     "Qt for WebAssembly" of the Qt documentation for that Qt version;
#   - QT_WASM_DIR: the Qt for WebAssembly kit, e.g. ~/Qt/6.12.1/wasm_multithread
#   - QT_HOST_DIR: a desktop Qt of the same version, for moc, rcc, uic and
#     lrelease, e.g. ~/Qt/6.12.1/gcc_64
#   - cmake, ninja, curl.
#
# Multithread, not single-thread: QtConcurrent, used across QElectroTech,
# needs threads. The page must then be served with the COOP/COEP headers
# (see serve.py beside this script); a plain "python3 -m http.server" will
# not run it.
#
# The result is in <build dir>/dist: qelectrotech.html and its .js/.wasm.

set -euo pipefail

: "${QT_WASM_DIR:?set QT_WASM_DIR to the Qt for WebAssembly kit}"
: "${QT_HOST_DIR:?set QT_HOST_DIR to a desktop Qt of the same version}"
command -v emcc >/dev/null || {
	echo "emcc not found: source <emsdk>/emsdk_env.sh first" >&2
	exit 1
}

SRC_DIR=$(cd "$(dirname "$0")/../.." && pwd)
BUILD_DIR=${BUILD_DIR:-$SRC_DIR/build-wasm}
JOBS=${JOBS:-$(nproc)}

# SQLite: Qt for WebAssembly is static, and its QSQLITE driver plugin,
# which QElectroTech needs, carries its own SQLite. A second SQLite would
# define every sqlite3_* symbol twice at link time, so QElectroTech uses
# that one: the plugin archive as the library, and the sqlite3.h of the
# same Qt version from qtbase as the header. Qt builds it without the
# session extension, so CMake finds no sqlite3session_create and defines
# QET_NO_SQLITE_SESSION: saves work, the history of saves records no
# changes (as with the macOS SDK's SQLite).
QT_VERSION=${QT_VERSION:-$(basename "$(dirname "$QT_WASM_DIR")")}
SQLITE_LIBRARY=$QT_WASM_DIR/plugins/sqldrivers/libqsqlite.a
[ -f "$SQLITE_LIBRARY" ] || {
	echo "$SQLITE_LIBRARY not found: the Qt kit has no static QSQLITE plugin" >&2
	exit 1
}
SQLITE_INCLUDE=$BUILD_DIR/sqlite/include
if [ ! -f "$SQLITE_INCLUDE/sqlite3.h" ]; then
	mkdir -p "$SQLITE_INCLUDE"
	curl -fsSL -o "$SQLITE_INCLUDE/sqlite3.h" \
		"https://raw.githubusercontent.com/qt/qtbase/v$QT_VERSION/src/3rdparty/sqlite/sqlite3.h"
fi

# CMAKE_INSTALL_PREFIX=/usr: the data paths compiled into QET, where
# qelectrotech.data puts the collection, title blocks and translations
# (see the EMSCRIPTEN block in CMakeLists.txt). The toolchain's default
# would be a path of this build machine.
# BUILD_WITH_KF=OFF: the KDE Frameworks are what stopped the WebAssembly
# builds of 2019; sources/ui/nokde replaces them.
# Tests off: they are desktop programs, ctest cannot run them here.
# Backtrace and Open CASCADE off: neither exists for WebAssembly, and
# turning the searches off keeps CMake from finding a host copy.
"$QT_WASM_DIR/bin/qt-cmake" -S "$SRC_DIR" -B "$BUILD_DIR" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_PREFIX=/usr \
	-DQT_HOST_PATH="$QT_HOST_DIR" \
	-DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
	-DBUILD_WITH_KF=OFF \
	-DPACKAGE_TESTS=OFF \
	-DCMAKE_DISABLE_FIND_PACKAGE_Backtrace=ON \
	-DCMAKE_DISABLE_FIND_PACKAGE_OpenCASCADE=ON \
	-DSQLite3_INCLUDE_DIR="$SQLITE_INCLUDE" \
	-DSQLite3_LIBRARY="$SQLITE_LIBRARY"

# -k 0: go on after a failed file, so that one run lists every file that
# does not build for WebAssembly yet, not only the first.
cmake --build "$BUILD_DIR" --target qelectrotech --parallel "$JOBS" -- -k 0

DIST=$BUILD_DIR/dist
rm -rf "$DIST"
mkdir -p "$DIST"
for f in qelectrotech.html qelectrotech.js qelectrotech.wasm \
	qelectrotech.data qelectrotech.worker.js qtloader.js qtlogo.svg; do
	[ -f "$BUILD_DIR/$f" ] && cp "$BUILD_DIR/$f" "$DIST/"
done
cp "$SRC_DIR/build-aux/wasm/serve.py" "$DIST/"
ls -la "$DIST"
echo "Done. To try it: python3 $DIST/serve.py, then open http://localhost:8000/qelectrotech.html"
