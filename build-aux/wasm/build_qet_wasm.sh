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
# QET_WASM_LIGHT=ON leaves the manufacturers' parts out of the collection,
# for tablets with little memory (see CMakeLists.txt).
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
# which QElectroTech needs, carries its own SQLite, built without the
# session extension that the history of saves needs. A second SQLite
# beside it defines the same sqlite3_* symbols, and the link fails, even
# when it is given as an object file.
#
# So QElectroTech gets its own copy under other names: the sqlite3.c of
# that Qt version (qtbase's src/3rdparty/sqlite), with the options Qt
# builds it with plus the session extension, every exported symbol
# renamed qet_<name>. The sqlite3.h QElectroTech includes starts with the
# same renames, so its sqlite3_* calls reach that copy. The two copies do
# not meet: QElectroTech opens its own connections with the sqlite3 API
# and never hands a QSQLITE connection to it (see sqlreadonly.cpp).
QT_VERSION=${QT_VERSION:-$(basename "$(dirname "$QT_WASM_DIR")")}
SQLITE_DIR=$BUILD_DIR/sqlite
SQLITE_OBJECT=$SQLITE_DIR/qet_sqlite3.o
if [ ! -f "$SQLITE_OBJECT" ]; then
	mkdir -p "$SQLITE_DIR/include"
	qtbase_sqlite=https://raw.githubusercontent.com/qt/qtbase/v$QT_VERSION/src/3rdparty/sqlite
		# GitHub answers 503 at times: try again for a while
	fetch=(curl -fsSL --retry 6 --retry-all-errors)
	"${fetch[@]}" -o "$SQLITE_DIR/sqlite3.c" "$qtbase_sqlite/sqlite3.c"
	"${fetch[@]}" -o "$SQLITE_DIR/sqlite3_original.h" "$qtbase_sqlite/sqlite3.h"
	sqlite_flags=(-O2 -pthread -DNDEBUG
		-DSQLITE_ENABLE_COLUMN_METADATA
		-DSQLITE_ENABLE_FTS3 -DSQLITE_ENABLE_FTS3_PARENTHESIS
		-DSQLITE_ENABLE_FTS4 -DSQLITE_ENABLE_FTS5
		-DSQLITE_ENABLE_GEOPOLY -DSQLITE_ENABLE_JSON1
		-DSQLITE_ENABLE_MATH_FUNCTIONS -DSQLITE_ENABLE_RTREE
		-DHAVE_LOCALTIME_R=1 -DHAVE_USLEEP=1
		-DSQLITE_ENABLE_SESSION -DSQLITE_ENABLE_PREUPDATE_HOOK)
		# 1. Built once as is, to list the symbols it exports
	emcc "${sqlite_flags[@]}" -c "$SQLITE_DIR/sqlite3.c" -o "$SQLITE_DIR/plain.o"
	emnm --defined-only --extern-only "$SQLITE_DIR/plain.o" \
		| awk 'NF == 3 { print $3 }' | grep -E '^[A-Za-z][A-Za-z0-9_]*$' \
		| sort -u | awk '{ print "#define " $1 " qet_" $1 }' \
		> "$SQLITE_DIR/qet_sqlite_rename.h"
	[ -s "$SQLITE_DIR/qet_sqlite_rename.h" ] || {
		echo "no SQLite symbol found to rename" >&2
		exit 1
	}
		# 2. Built again with every one of them renamed
	emcc "${sqlite_flags[@]}" -include "$SQLITE_DIR/qet_sqlite_rename.h" \
		-c "$SQLITE_DIR/sqlite3.c" -o "$SQLITE_OBJECT"
		# 3. The header QElectroTech includes: the same renames first
	cat "$SQLITE_DIR/qet_sqlite_rename.h" "$SQLITE_DIR/sqlite3_original.h" \
		> "$SQLITE_DIR/include/sqlite3.h"
fi

# CMAKE_INSTALL_PREFIX=/usr: the data paths compiled into QET, where
# qelectrotech.data puts the collection, title blocks and translations
# (see the EMSCRIPTEN block in CMakeLists.txt). The toolchain's default
# would be a path of this build machine.
# BUILD_WITH_KF=OFF: the KDE Frameworks are what stopped the WebAssembly
# builds of 2019; sources/ui/nokde replaces them.
# Tests off: they are desktop programs, ctest cannot run them here.
# QET_EXPORT_PROJECT_DB: the project database export, a download in the
# browser (projectDataBase::exportDb()).
# Backtrace and Open CASCADE off: neither exists for WebAssembly, and
# turning the searches off keeps CMake from finding a host copy.
"$QT_WASM_DIR/bin/qt-cmake" -S "$SRC_DIR" -B "$BUILD_DIR" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_PREFIX=/usr \
	-DQT_HOST_PATH="$QT_HOST_DIR" \
	-DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
	-DBUILD_WITH_KF=OFF \
	-DPACKAGE_TESTS=OFF \
	-DQET_EXPORT_PROJECT_DB=ON \
	-DQET_WASM_LIGHT="${QET_WASM_LIGHT:-OFF}" \
	-DCMAKE_DISABLE_FIND_PACKAGE_Backtrace=ON \
	-DCMAKE_DISABLE_FIND_PACKAGE_OpenCASCADE=ON \
	-DSQLite3_INCLUDE_DIR="$SQLITE_DIR/include" \
	-DSQLite3_LIBRARY="$SQLITE_OBJECT"

# -k 0: go on after a failed file, so that one run lists every file that
# does not build for WebAssembly yet, not only the first.
cmake --build "$BUILD_DIR" --target qelectrotech --parallel "$JOBS" -- -k 0

DIST=$BUILD_DIR/dist
rm -rf "$DIST"
mkdir -p "$DIST"
for f in qelectrotech.js qelectrotech.wasm \
	qelectrotech.data qelectrotech.worker.js qtloader.js; do
	[ -f "$BUILD_DIR/$f" ] && cp "$BUILD_DIR/$f" "$DIST/"
done

# The start page is ours, with a progress bar, not the one Qt makes. That
# one gives the name of the function which starts the program.
ENTRY=$(sed -n 's/.*entryFunction: *window\.\([A-Za-z0-9_]*\).*/\1/p' \
	"$BUILD_DIR/qelectrotech.html" | head -n 1)
[ -n "$ENTRY" ] || {
	echo "no entryFunction found in Qt's qelectrotech.html" >&2
	exit 1
}
sed -e "s/@ENTRY@/$ENTRY/" \
	-e "s/@WASM_SIZE@/$(wc -c < "$DIST/qelectrotech.wasm" | tr -d ' ')/" \
	-e "s/@DATA_SIZE@/$(wc -c < "$DIST/qelectrotech.data" | tr -d ' ')/" \
	"$SRC_DIR/build-aux/wasm/qelectrotech.html" > "$DIST/qelectrotech.html"
cp "$SRC_DIR/ico/app/hicolor/128x128/apps/qelectrotech.png" "$DIST/"
cp "$SRC_DIR/build-aux/wasm/serve.py" "$DIST/"
ls -la "$DIST"
echo "Done. To try it: python3 $DIST/serve.py, then open http://localhost:8000/qelectrotech.html"
