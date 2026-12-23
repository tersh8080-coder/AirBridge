#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_DIR="$(cd "$ROOT_DIR/.." && pwd)"
DIST_DIR="$ROOT_DIR/dist"
RELEASE_DIR="$REPO_DIR/releases"

mkdir -p "$DIST_DIR" "$RELEASE_DIR"
cd "$ROOT_DIR"

echo "================================================="
echo "       Building AirBridge PC (Windows x64)       "
echo "================================================="

echo "[1/6] Running native C protocol & parser unit tests..."
gcc -std=c11 -Wall -Wextra -Werror -O2 \
    src/ab_common.c tests/test_common.c \
    -o "$DIST_DIR/test_common"
"$DIST_DIR/test_common"
rm -f "$DIST_DIR/test_common"

echo "[2/6] Packing UI assets into src/assets_data.h..."
python3 pack_assets.py

echo "[3/6] Compiling Windows resource & icon..."
x86_64-w64-mingw32-windres resource.rc -O coff -o resource.res

echo "[4/6] Cross-compiling AirBridge_Portable.exe..."
x86_64-w64-mingw32-gcc -std=c11 -Wall -Wextra -Werror -O2 -mwindows \
    src/ab_common.c src/ab_win_sys.c src/ab_net.c src/ab_rdp.c src/main_win.c resource.res \
    -o "$DIST_DIR/AirBridge_Portable.exe" \
    -lws2_32 -liphlpapi -lshell32 -ladvapi32 -luser32 -lole32 -lgdi32 -lgdiplus

x86_64-w64-mingw32-strip --strip-unneeded "$DIST_DIR/AirBridge_Portable.exe"

echo "[5/6] Building NSIS Installer (AirBridge_Setup.exe)..."
makensis installer.nsi

echo "[6/6] Packaging ZIP & copying release artifacts..."
rm -f "$DIST_DIR/AirBridge_PC_v1.1.0.zip"
zip -j "$DIST_DIR/AirBridge_PC_v1.1.0.zip" \
    "$DIST_DIR/AirBridge_Portable.exe" \
    "$ROOT_DIR/README_WINDOWS.txt" \
    "$ROOT_DIR/airbridge.ico"

cp -f "$DIST_DIR/AirBridge_Portable.exe" "$RELEASE_DIR/AirBridge_Portable.exe"
cp -f "$DIST_DIR/AirBridge_Setup.exe" "$RELEASE_DIR/AirBridge_Setup.exe"
cp -f "$DIST_DIR/AirBridge_PC_v1.1.0.zip" "$RELEASE_DIR/AirBridge_PC_v1.1.0.zip"

rm -f resource.res
ls -lh "$RELEASE_DIR"
echo "================================================="
echo "AIRBRIDGE PC BUILD COMPLETE!"
echo "================================================="
