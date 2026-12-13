#!/bin/bash -e

VERSION=1.1.3
# Uncomment and set a git hash to use specific commit instead of tag.
#GIT_COMMIT=

pushd "$(dirname "$0")"
rm -rf CONTRIBUTORS.md LICENSE inc/ src/ *.zip *.tar.gz tmp/

mkdir tmp/ && pushd tmp/

# Release
if [ ! -z "$GIT_COMMIT" ]; then
    echo "Updating ThorVG to commit:" $GIT_COMMIT
    curl -L -O https://github.com/thorvg/thorvg/archive/$GIT_COMMIT.tar.gz
else
    echo "Updating ThorVG to tagged release:" $VERSION
    curl -L -O https://github.com/thorvg/thorvg/archive/v$VERSION.tar.gz
fi

tar --strip-components=1 -xvf *.tar.gz
rm *.tar.gz

# Install from local git checkout "thorvg-git" in the same directory
# as godot git checkout.
#d="../../../../thorvg-git"
#cp -r ${d}/CONTRIBUTORS.md ${d}/inc ${d}/LICENSE ${d}/src .

find . -type f -name 'meson.build' -delete

# Fix newline at end of file.
for source in $(find ./ -type f \( -iname \*.h -o -iname \*.cpp \)); do
    sed -i -e '$a\' $source
done

cp -v CONTRIBUTORS.md LICENSE ..
cp -rv inc ../

cat << EOF > ../inc/config.h
#ifndef THORVG_CONFIG_H
#define THORVG_CONFIG_H

#define THORVG_CPU_ENGINE_SUPPORT
#define THORVG_SVG_LOADER_SUPPORT
#define THORVG_PNG_LOADER_SUPPORT
#ifndef WEB_ENABLED
#define THORVG_THREAD_SUPPORT
#endif

// Added conditionally if respective modules are enabled.
//#define THORVG_WEBP_LOADER_SUPPORT
//#define THORVG_JPG_LOADER_SUPPORT
//#define THORVG_LOTTIE_LOADER_SUPPORT

// For internal debugging:
//#define THORVG_LOG_ENABLED

#define THORVG_VERSION_STRING "$VERSION"
#endif
EOF

mkdir ../src
cp -rv src/common ../src
cp -rv src/renderer ../src/

# Only cpu_engine is enabled.
rm -rfv ../src/renderer/gpu_engine

# Enabled embedded loaders: raw, JPEG, PNG, WebP.
mkdir ../src/loaders
cp -rv src/loaders/svg src/loaders/raw  ../src/loaders/
cp -rv src/loaders/external_png ../src/loaders/
cp -rv src/loaders/external_webp ../src/loaders/
cp -rv src/loaders/external_jpg ../src/loaders/

# Lottie loader (modules/svg builds it only with the `lottie` option, `lottie=no` leaves it out). Without the expression
# engine: jerryscript is a 5 MB script interpreter, and a layer that uses an expression renders its static value, so it
# is not copied and THORVG_LOTTIE_EXPRESSIONS_SUPPORT stays undefined. The public header goes next to thorvg.h.
mkdir ../src/loaders/lottie
cp -v src/loaders/lottie/*.cpp src/loaders/lottie/*.h ../src/loaders/lottie/
rm -v ../src/loaders/lottie/thorvg_lottie.h
cp -v src/loaders/lottie/thorvg_lottie.h ../inc/
cp -rv src/loaders/lottie/rapidjson ../src/loaders/lottie/

# TrueType reader for text layers in a font held in the file (no OpenType).
mkdir ../src/loaders/sfnt
cp -v src/loaders/sfnt/tvgSfntLoader.* src/loaders/sfnt/tvgSfntReader.* src/loaders/sfnt/tvgTtfReader.* ../src/loaders/sfnt/

popd
rm -rf tmp
popd
