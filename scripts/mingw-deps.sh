#!/usr/bin/env bash
# Compila x264 + FFmpeg + qtbase para Windows x64 desde Ubuntu 24.04 con MinGW-w64.
# Uso: scripts/mingw-deps.sh <dir-trabajo>   (deja todo en <dir-trabajo>/out)
set -euo pipefail
W=$(realpath -m "$1"); mkdir -p "$W/src" "$W/out"; OUT="$W/out"; J=$(nproc)
T=x86_64-w64-mingw32
cd "$W"
[ -d src/ffmpeg-6.1.1 ] || {   # requiere deb-src habilitado en apt
  apt-get source --download-only qt6-base ffmpeg x264
  tar xf ffmpeg_*.orig.tar.xz -C src; tar xf x264*.orig.tar.gz -C src; tar xf qt6-base*.orig.tar.xz -C src; }

if [ ! -f "$OUT/lib/libx264.a" ]; then
  cd "$W"/src/x264-*; ./configure --host=$T --cross-prefix=$T- --prefix="$OUT" --enable-static --disable-cli --disable-opencl
  make -j$J; make install; fi

if [ ! -f "$OUT/.ffmpeg-zlib" ]; then
  # NVENC/NVDEC solo necesita cabeceras (carga nvEncodeAPI64.dll en ejecución).
  mkdir -p "$OUT/include" "$OUT/lib/pkgconfig"; cp -r /usr/include/ffnvcodec "$OUT/include/"
  sed "s#^prefix=.*#prefix=$OUT#" "$(find /usr/lib /usr/share -name ffnvcodec.pc | head -1)" > "$OUT/lib/pkgconfig/ffnvcodec.pc"
  cd "$W"/src/ffmpeg-6.1.1
  # --enable-gpl por x264. Para distribución cerrada: quite ambos (ver README, Licencias).
  PKG_CONFIG_LIBDIR="$OUT/lib/pkgconfig" ./configure --prefix="$OUT" --arch=x86_64 --target-os=mingw32 \
    --cross-prefix=$T- --pkg-config=pkg-config --enable-shared --disable-static --disable-doc --disable-debug \
    --enable-gpl --enable-zlib --enable-libx264 --enable-ffnvcodec --enable-nvenc --enable-nvdec --enable-cuvid \
    --enable-d3d11va --enable-dxva2 --enable-mediafoundation --disable-network \
    --extra-ldflags="-static-libgcc" --extra-cflags="-I$OUT/include"
  make -j$J; make install; touch "$OUT/.ffmpeg-zlib"; fi

if [ ! -f "$OUT/qt/bin/Qt6Widgets.dll" ]; then
  cat > "$W/toolchain.cmake" <<TC
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER $T-gcc-posix)
set(CMAKE_CXX_COMPILER $T-g++-posix)
set(CMAKE_RC_COMPILER $T-windres)
set(CMAKE_FIND_ROOT_PATH /usr/$T $OUT $OUT/qt)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
TC
  # El tarball de Debian/Ubuntu no trae wintab.h (no libre): se omite WinTab y el lápiz funciona por Windows Ink.
  P="$W/src/qtbase-everywhere-src-6.4.2/src/plugins/platforms/windows"
  sed -i 's/QT_CONFIG(tabletevent)/0/' "$P/qwindowscontext.cpp"
  sed -i '/#  *include "qwindowstabletsupport.h"/d' "$P/qwindowspointerhandler.cpp"
  sed -i 's/QT_CONFIG(dynamicgl)/0/' "$P"/*.cpp        # Qt 6.4 no compila sin OpenGL tal cual; Qt Widgets no lo usa
  sed -i 's/CONDITION QT_FEATURE_tabletevent/CONDITION FALSE/' "$P/CMakeLists.txt"
  sed -i 's/if(QT_FEATURE_direct2d1_1)/if(FALSE)/; s/^ *add_subdirectory(direct2d)/    # direct2d omitido/' "$P/../CMakeLists.txt"
  cmake -S "$W"/src/qtbase-everywhere-src-6.4.2 -B "$W/build-qt" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$W/toolchain.cmake" -DQT_HOST_PATH=/usr -DQT_HOST_PATH_CMAKE_DIR=/usr/lib/x86_64-linux-gnu/cmake \
    -DQT_FORCE_BUILD_TOOLS=OFF -DCMAKE_INSTALL_PREFIX="$OUT/qt" -DQT_QMAKE_TARGET_MKSPEC=win32-g++ \
    -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF -DFEATURE_sql=OFF -DFEATURE_network=OFF -DFEATURE_dbus=OFF \
    -DFEATURE_testlib=OFF -DFEATURE_printsupport=OFF -DFEATURE_opengl=OFF -DFEATURE_vulkan=OFF -DFEATURE_sessionmanager=OFF \
    -DFEATURE_pkg_config=OFF -DFEATURE_precompile_header=OFF
  cmake --build "$W/build-qt" -j$J; cmake --install "$W/build-qt"; fi
echo DEPS-OK
