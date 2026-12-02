#!/bin/sh
# ---------------------------------------------------------------------------
# Сборка maidhax в двух бекендах из одной кодовой базы:
#   ./build.sh internal  → build/libmaidhax.so        (интернал-библиотека)
#   ./build.sh external  → build/maidhax-external.zip (zygisk-модуль для Magisk)
# ---------------------------------------------------------------------------
set -e

NDK=/home/kernelthemaid/ndk/android-ndk-r30

if [ ! -f libs/quirrel/CMakeLists.txt ]; then
    git clone https://github.com/GaijinEntertainment/quirrel libs/quirrel
fi

mkdir -p build
cd build

cmake .. \
    -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a \
    -DANDROID_PLATFORM=android-26 \
    -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DMAIDHAX_BACKEND="$BACKEND"

cmake --build . -j$(nproc)

if [ "$BACKEND" = "external" ]; then
    # --- упаковка magisk-модуля: module.prop + customize.sh + zygisk/arm64-v8a.so
    rm -rf module maidhax-external.zip
    mkdir -p module/zygisk
    cp ../external/module/module.prop module/
    cp ../external/module/customize.sh module/
    cp libmaidhax.so module/zygisk/arm64-v8a.so
    (cd module && zip -r9 ../maidhax-external.zip .)
    echo "=> build/maidhax-external.zip готов"
fi
