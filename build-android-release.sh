#!/usr/bin/env bash
#
# build-android-release.sh - configure, build and package the Mesh25 Android
# station as a SIGNED RELEASE APK (Qt for Android, arm64). Produces Mesh25.apk
# signed with your own keystore, debuggable OFF - the one you publish.
# Author : Sylvain Deguire (VA2OPS)
#
set -e
export ANDROID_SDK_ROOT="$HOME/Android/Sdk"
export ANDROID_NDK_ROOT="$HOME/Android/Sdk/ndk/26.1.10909125"
export JAVA_HOME="/usr/lib/jvm/java-21-openjdk-amd64"

QTA="$HOME/LiaisonOS/android/Qt/6.8.2/android_arm64_v8a"
HOSTQT="$HOME/LiaisonOS/android/Qt/6.8.2/gcc_64"
SRC="$HOME/LiaisonOS/android/Mesh25"
BUILD="$HOME/LiaisonOS/android/Mesh25-build-release"
BT="$ANDROID_SDK_ROOT/build-tools/36.0.0"

# --- keystore (override with env vars if you like) ---
KS_PATH="${KS_PATH:-$HOME/LiaisonOS/android/keystores/liaisonos-release.jks}"
KS_ALIAS="${KS_ALIAS:-liaisonos}"
# Passwords: taken from env KS_PASS / KEY_PASS, else apksigner prompts you.
OUT="$BUILD/Mesh25.apk"

if [ ! -f "$KS_PATH" ]; then
  echo "!! keystore not found: $KS_PATH"
  echo "   create it once with:"
  echo "   keytool -genkeypair -v -keystore \"$KS_PATH\" -alias \"$KS_ALIAS\" \\"
  echo "     -keyalg RSA -keysize 2048 -validity 10000 \\"
  echo "     -dname \"CN=LiaisonOS, O=LiaisonOS, C=CA\""
  exit 1
fi

echo "== configure (Release) =="
"$QTA/bin/qt-cmake" -S "$SRC" -B "$BUILD" -G Ninja \
  -DQT_HOST_PATH="$HOSTQT" -DCMAKE_BUILD_TYPE=Release

echo "== build + package release APK (unsigned) =="
cmake --build "$BUILD" --target apk

# Qt/gradle drops the unsigned release APK under build/outputs/apk/release/.
UNSIGNED=$(find "$BUILD" -path "*apk/release/*" -name "*release*.apk" | head -1)
if [ -z "$UNSIGNED" ]; then echo "!! no release APK found under $BUILD"; find "$BUILD" -name "*.apk"; exit 1; fi
echo "   unsigned: $UNSIGNED"

echo "== zipalign + sign =="
ALIGNED="$BUILD/Mesh25-aligned.apk"
"$BT/zipalign" -f -p 4 "$UNSIGNED" "$ALIGNED"
# --ks-pass/--key-pass: if KS_PASS/KEY_PASS are unset, apksigner prompts.
SIGN_ARGS=(sign --ks "$KS_PATH" --ks-key-alias "$KS_ALIAS" --out "$OUT")
[ -n "$KS_PASS" ]  && SIGN_ARGS+=(--ks-pass "pass:$KS_PASS")
[ -n "$KEY_PASS" ] && SIGN_ARGS+=(--key-pass "pass:$KEY_PASS")
"$BT/apksigner" "${SIGN_ARGS[@]}" "$ALIGNED"
rm -f "$ALIGNED"

echo
echo "== verify =="
"$BT/apksigner" verify --print-certs "$OUT"
echo
"$BT/aapt" dump badging "$OUT" | grep -E "^package|application-debuggable" || true
echo
echo "== DONE =="
echo "Signed release APK: $OUT"
echo "Upload this to releases.liaisonos.com/APK/Mesh25.apk"
