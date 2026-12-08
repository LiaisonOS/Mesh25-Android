cmake_minimum_required(VERSION 3.21)
project(Mesh25 VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick Bluetooth Positioning Network)
qt_standard_project_setup(REQUIRES 6.5)

# Prebuilt OpenSSL for Android (KDAB). The engine's Crypto/Keystore use
# libcrypto for Ed25519 signing (EVP_*). libssl is NOT needed by the engine.
set(ANDROID_OPENSSL_ROOT /home/va2ops/LiaisonOS/android/android_openssl)
include(${ANDROID_OPENSSL_ROOT}/android_openssl.cmake)

qt_add_executable(Mesh25
    src/main.cpp
    src/Station.h
    src/Station.cpp
    src/TileProvider.h
    src/TileProvider.cpp
    src/Notify.h
    src/Notify.cpp
    src/CotBridge.h
    src/CotBridge.cpp
    src/TakIdentity.cpp
    src/UsbSerial.h
    src/UsbSerial.cpp
    # Reused C++ engine (plain copy — see feedback_mesh25_android_copy_not_share).
    # QtCore-only; MapTiles/TileFetcher/ScenarioRunner/CallsignDb excluded
    # (unused by the engine). KissTnc here is the Bluetooth fork.
    engine/MeshEngine.cpp
    engine/Keystore.cpp
    engine/Crypto.cpp
    engine/Packet.cpp
    engine/Compression.cpp
    engine/Ax25.cpp
    engine/KissFraming.cpp
    engine/KissTnc.cpp
)

target_include_directories(Mesh25 PRIVATE
    engine src
    ${ANDROID_OPENSSL_ROOT}/ssl_3/include
    ${ANDROID_OPENSSL_ROOT}/ssl_3/${ANDROID_ABI}/include
)

qt_add_qml_module(Mesh25
    URI Mesh25App
    VERSION 1.0
    QML_FILES qml/Main.qml qml/MapView.qml qml/KeysView.qml qml/MailView.qml
)

find_library(ANDROID_Z z)
target_link_libraries(Mesh25 PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Bluetooth Qt6::Positioning Qt6::Network
    ${ANDROID_OPENSSL_ROOT}/ssl_3/${ANDROID_ABI}/libcrypto_3.so
    ${ANDROID_Z})

# Package libcrypto_3.so (+ libssl_3.so) into the APK.
add_android_openssl_libraries(Mesh25)

set_target_properties(Mesh25 PROPERTIES
    # Our manifest adds windowSoftInputMode=adjustResize (bottom input stays
    # above the soft keyboard). It is Qt's own generated manifest + that one
    # attribute, so nothing drifts.
    QT_ANDROID_PACKAGE_SOURCE_DIR ${CMAKE_SOURCE_DIR}/android
    # Target 34 (not 35) so Android 15 does NOT force edge-to-edge: the system
    # reserves the status/navigation bar space and the UI no longer slides
    # under them. Qt 6.8 lacks the SafeArea QML type (6.9) for proper
    # edge-to-edge; revisit when we move to Qt 6.9.
    QT_ANDROID_TARGET_SDK_VERSION 34
    QT_ANDROID_MIN_SDK_VERSION 26
    QT_ANDROID_VERSION_NAME "1.1"
    QT_ANDROID_VERSION_CODE 2
)
