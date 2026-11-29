#!/usr/bin/env bash
set -euo pipefail

format="$1"
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y build-essential cmake ninja-build pkg-config \
    libasound2-dev qt6-base-dev qt6-tools-dev qt6-tools-dev-tools \
    qt6-l10n-tools desktop-file-utils dpkg-dev curl ca-certificates \
    libgl1-mesa-dev file

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr -DQT_DEFAULT_MAJOR_VERSION=6 \
    -DURCONTROL_PACKAGE_VERSION="$PACKAGE_VERSION"
cmake --build build --parallel
desktop-file-validate packaging/urcontrol-qt.desktop

case "$format" in
    deb)
        cpack --config build/CPackConfig.cmake -G DEB -B "$PWD/dist"
        dpkg-deb --info dist/*.deb
        dpkg-deb --contents dist/*.deb
        ;;
    appimage)
        mkdir -p dist
        DESTDIR="$PWD/AppDir" cmake --install build
        curl -fL --retry 3 -o linuxdeploy-x86_64.AppImage \
            https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage
        curl -fL --retry 3 -o linuxdeploy-plugin-qt-x86_64.AppImage \
            https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage
        chmod +x linuxdeploy*.AppImage
        export APPIMAGE_EXTRACT_AND_RUN=1
        export QMAKE=/usr/bin/qmake6
        export LDAI_OUTPUT="$PWD/dist/urcontrol-qt-${PACKAGE_VERSION}-x86_64.AppImage"
        export LDAI_VERSION="$PACKAGE_VERSION"
        ./linuxdeploy-x86_64.AppImage --appdir AppDir \
            --icon-file AppDir/usr/share/pixmaps/urcontrol-qt.png \
            --plugin qt --output appimage
        test -s "$LDAI_OUTPUT"
        ;;
    *)
        echo "Unknown package format: $format" >&2
        exit 1
        ;;
esac
