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
#   - cmake, ninja, curl, unzip.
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

# SQLite: no system library to link for WebAssembly, so build the
# amalgamation with emcc. -pthread because every object of a multithread
# build must be built with it. The session extension is what the history
# of saves needs (see QET_NO_SQLITE_SESSION in CMakeLists.txt).
SQLITE_VERSION=${SQLITE_VERSION:-3470200}
SQLITE_YEAR=${SQLITE_YEAR:-2024}
SQLITE_DIR=$BUILD_DIR/sqlite
if [ ! -f "$SQLITE_DIR/lib/libsqlite3.a" ]; then
	mkdir -p "$SQLITE_DIR/src" "$SQLITE_DIR/include" "$SQLITE_DIR/lib"
	curl -fsSL -o "$SQLITE_DIR/src/sqlite.zip" \
		"https://www.sqlite.org/$SQLITE_YEAR/sqlite-amalgamation-$SQLITE_VERSION.zip"
	unzip -q -o "$SQLITE_DIR/src/sqlite.zip" -d "$SQLITE_DIR/src"
	amalg=$SQLITE_DIR/src/sqlite-amalgamation-$SQLITE_VERSION
	emcc -O2 -pthread \
		-DSQLITE_ENABLE_SESSION -DSQLITE_ENABLE_PREUPDATE_HOOK \
		-DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION \
		-c "$amalg/sqlite3.c" -o "$SQLITE_DIR/src/sqlite3.o"
	emar rcs "$SQLITE_DIR/lib/libsqlite3.a" "$SQLITE_DIR/src/sqlite3.o"
	cp "$amalg/sqlite3.h" "$amalg/sqlite3ext.h" "$SQLITE_DIR/include/"
fi

# BUILD_WITH_KF=OFF: the KDE Frameworks are what stopped the WebAssembly
# builds of 2019; sources/ui/nokde replaces them.
# Tests off: they are desktop programs, ctest cannot run them here.
# Backtrace and Open CASCADE off: neither exists for WebAssembly, and
# turning the searches off keeps CMake from finding a host copy.
"$QT_WASM_DIR/bin/qt-cmake" -S "$SRC_DIR" -B "$BUILD_DIR" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-DQT_HOST_PATH="$QT_HOST_DIR" \
	-DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
	-DBUILD_WITH_KF=OFF \
	-DPACKAGE_TESTS=OFF \
	-DCMAKE_DISABLE_FIND_PACKAGE_Backtrace=ON \
	-DCMAKE_DISABLE_FIND_PACKAGE_OpenCASCADE=ON \
	-DSQLite3_INCLUDE_DIR="$SQLITE_DIR/include" \
	-DSQLite3_LIBRARY="$SQLITE_DIR/lib/libsqlite3.a"

# -k 0: go on after a failed file, so that one run lists every file that
# does not build for WebAssembly yet, not only the first.
cmake --build "$BUILD_DIR" --target qelectrotech --parallel "$JOBS" -- -k 0

DIST=$BUILD_DIR/dist
rm -rf "$DIST"
mkdir -p "$DIST"
for f in qelectrotech.html qelectrotech.js qelectrotech.wasm \
	qelectrotech.worker.js qtloader.js qtlogo.svg; do
	[ -f "$BUILD_DIR/$f" ] && cp "$BUILD_DIR/$f" "$DIST/"
done
cp "$SRC_DIR/build-aux/wasm/serve.py" "$DIST/"
ls -la "$DIST"
echo "Done. To try it: python3 $DIST/serve.py, then open http://localhost:8000/qelectrotech.html"
