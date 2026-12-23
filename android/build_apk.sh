#!/usr/bin/env bash
set -euo pipefail

APP_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_DIR="$(cd "$APP_DIR/.." && pwd)"
RELEASE_DIR="$REPO_DIR/releases"
BUILD_DIR="$APP_DIR/build"
BIN_DIR="$BUILD_DIR/bin"
OBJ_DIR="$BUILD_DIR/obj"
GEN_DIR="$BUILD_DIR/gen"
SRC_DIR="$APP_DIR/src"
RES_DIR="$APP_DIR/res"
MANIFEST="$APP_DIR/AndroidManifest.xml"

SDK_ROOT="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Android/Sdk}}"
LIB_JAR="${ANDROID_JAR:-$SDK_ROOT/platforms/android-34/android.jar}"

if [ ! -f "$LIB_JAR" ]; then
    echo "Error: android-34 platform jar not found at: $LIB_JAR" >&2
    echo "Set ANDROID_SDK_ROOT or ANDROID_JAR and re-run." >&2
    exit 1
fi

KEYSTORE="${AIRBRIDGE_KEYSTORE:-$BUILD_DIR/debug.keystore}"
KS_PASS="${AIRBRIDGE_KS_PASS:-android}"
KEY_PASS="${AIRBRIDGE_KEY_PASS:-android}"
KEY_ALIAS="${AIRBRIDGE_KEY_ALIAS:-androiddebugkey}"

echo "============================================="
echo "       Building AirBridge Android APK        "
echo "============================================="

rm -rf "$BIN_DIR" "$OBJ_DIR" "$GEN_DIR"
mkdir -p "$BIN_DIR" "$OBJ_DIR" "$GEN_DIR" "$RELEASE_DIR"

echo "[1/6] Generating R.java with aapt..."
aapt package -f -m \
    -J "$GEN_DIR" \
    -M "$MANIFEST" \
    -S "$RES_DIR" \
    -I "$LIB_JAR"

echo "[2/6] Compiling Java source files..."
mapfile -d '' JAVA_FILES < <(find "$SRC_DIR" "$GEN_DIR" -name "*.java" -print0)
javac --release 8 -cp "$LIB_JAR" -d "$OBJ_DIR" "${JAVA_FILES[@]}"

echo "[3/6] Compiling bytecode to classes.dex with d8..."
mapfile -d '' CLASS_FILES < <(find "$OBJ_DIR" -name "*.class" -print0)
d8 --min-api 24 --lib "$LIB_JAR" --output "$BIN_DIR" "${CLASS_FILES[@]}"

echo "[4/6] Packaging APK..."
aapt package -f -0 arsc \
    -M "$MANIFEST" \
    -S "$RES_DIR" \
    -I "$LIB_JAR" \
    -F "$BIN_DIR/app-unsigned.apk"

(cd "$BIN_DIR" && aapt add app-unsigned.apk classes.dex)

echo "[5/6] Aligning APK with zipalign..."
zipalign -f -p 4 "$BIN_DIR/app-unsigned.apk" "$BIN_DIR/app-aligned.apk"

echo "[6/6] Signing & verifying APK..."
if [ ! -f "$KEYSTORE" ]; then
    keytool -genkeypair -v -keystore "$KEYSTORE" \
        -alias "$KEY_ALIAS" \
        -keyalg RSA -keysize 2048 -validity 10000 \
        -storepass "$KS_PASS" -keypass "$KEY_PASS" \
        -dname "CN=AirBridge,O=AirBridge,C=US"
fi

FINAL_APK="$RELEASE_DIR/AirBridge.apk"
apksigner sign --ks "$KEYSTORE" \
    --ks-pass "pass:$KS_PASS" \
    --key-pass "pass:$KEY_PASS" \
    --out "$FINAL_APK" \
    "$BIN_DIR/app-aligned.apk"

rm -f "$FINAL_APK.idsig"
apksigner verify --verbose "$FINAL_APK"

echo "============================================="
echo "AIRBRIDGE APK BUILT & VERIFIED: $FINAL_APK"
echo "============================================="
