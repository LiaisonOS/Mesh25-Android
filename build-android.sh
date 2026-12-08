#!/usr/bin/env bash
#
# build-android.sh - configure, build and package the Mesh25 Android station
# (Qt for Android, arm64). Produces a debug APK you install with adb.
# Author : Sylvain Deguire (VA2OPS)
#
set -e
export ANDROID_SDK_ROOT="$HOME/Android/Sdk"
export ANDROID_NDK_ROOT="$HOME/Android/Sdk/ndk/26.1.10909125"
# System JDK 21 — Android Studio's bundled jbr is Java 25, too new for the
# Gradle (8.10) that Qt's Android packaging runs ("major version 69").
export JAVA_HOME="/usr/lib/jvm/java-21-openjdk-amd64"

QTA="$HOME/LiaisonOS/android/Qt/6.8.2/android_arm64_v8a"
HOSTQT="$HOME/LiaisonOS/android/Qt/6.8.2/gcc_64"
SRC="$HOME/LiaisonOS/android/Mesh25"
BUILD="$HOME/LiaisonOS/android/Mesh25-build"

echo "== configure =="
"$QTA/bin/qt-cmake" -S "$SRC" -B "$BUILD" -G Ninja -DQT_HOST_PATH="$HOSTQT"

echo "== build + package APK =="
cmake --build "$BUILD" --target apk

echo
echo "== APK(s) produced =="
find "$BUILD" -name "*.apk"
echo
echo "To install on the phone (USB debugging on):"
echo "  \"$HOME/Android/Sdk/platform-tools/adb\" install -r <apk-path-above>"
