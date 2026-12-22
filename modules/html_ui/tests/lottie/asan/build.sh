#!/bin/bash
# Standalone ASan build of the fork's ThorVG Lottie loader (no scons, no engine, clang). Usage: ./build.sh [thorvg dir] [output dir]; then
#   ASAN_OPTIONS=detect_leaks=1 <out>/sweep <file.json> '#"{}[],:0a' [stride [shard shards]]   (cuts at every byte, then breaks every byte with each char; stops at the first leak or error; try_<shard>.txt in the working directory names the input)
#   ASAN_OPTIONS=detect_leaks=1 <out>/drv 1 <file.json>   (one file: 0 load only, 1 load+render, 2 resize, 3 theme, 4 no canvas, 5 tween)
# run.sh drives both over the samples.
set -e
here="$(cd "$(dirname "$0")" && pwd)"
cd "$here"
T=${1:-$here/../../../../../thirdparty/thorvg}
OUT=${2:-$here}
mkdir -p "$OUT"
SRCS="src/common/tvgCompressor.cpp src/common/tvgMath.cpp src/common/tvgStr.cpp src/loaders/raw/tvgRawLoader.cpp src/renderer/tvgAccessor.cpp src/renderer/tvgAnimation.cpp src/renderer/tvgCanvas.cpp src/renderer/tvgFill.cpp src/renderer/tvgInitializer.cpp src/renderer/tvgLoaderMgr.cpp src/renderer/tvgPaint.cpp src/renderer/tvgPicture.cpp src/renderer/tvgRender.cpp src/renderer/tvgScene.cpp src/renderer/tvgShape.cpp src/renderer/tvgTaskScheduler.cpp src/renderer/tvgText.cpp src/renderer/cpu_engine/tvgSwBlendOp.cpp src/renderer/cpu_engine/tvgSwFill.cpp src/renderer/cpu_engine/tvgSwImage.cpp src/renderer/cpu_engine/tvgSwMemPool.cpp src/renderer/cpu_engine/tvgSwPostEffect.cpp src/renderer/cpu_engine/tvgSwRaster.cpp src/renderer/cpu_engine/tvgSwRasterCore.cpp src/renderer/cpu_engine/tvgSwRenderer.cpp src/renderer/cpu_engine/tvgSwRle.cpp src/renderer/cpu_engine/tvgSwShape.cpp src/renderer/cpu_engine/tvgSwStroke.cpp src/renderer/cpu_engine/tvgSwUtil.cpp src/loaders/lottie/tvgLottieAnimation.cpp src/loaders/lottie/tvgLottieBuilder.cpp src/loaders/lottie/tvgLottieInterpolator.cpp src/loaders/lottie/tvgLottieLoader.cpp src/loaders/lottie/tvgLottieModel.cpp src/loaders/lottie/tvgLottieModifier.cpp src/loaders/lottie/tvgLottieParser.cpp src/loaders/lottie/tvgLottieParserHandler.cpp src/loaders/lottie/tvgLottieProperty.cpp src/loaders/sfnt/tvgSfntLoader.cpp src/loaders/sfnt/tvgSfntReader.cpp src/loaders/sfnt/tvgTtfReader.cpp src/loaders/external_png/tvgPngLoader.cpp"
S=""; for s in $SRCS; do S="$S $T/$s"; done
I=""; for d in inc src/common src/renderer src/renderer/cpu_engine src/loaders/raw src/loaders/lottie src/loaders/sfnt src/loaders/external_png; do I="$I -I$T/$d"; done
F="-std=c++17 -O1 -g -fsanitize=address -fno-omit-frame-pointer -w -DTVG_STATIC -DTHORVG_LOTTIE_LOADER_SUPPORT -DLOTTIE_ENABLED -DTHORVG_SFNT_LOADER_SUPPORT -DTHORVG_TTF_LOADER_SUPPORT -DTHORVG_FILE_IO_SUPPORT -I$here/cfg"
clang++ $F $I sweep.cpp $S -o "$OUT/sweep" -lpthread -lpng
clang++ $F $I drv.cpp $S -o "$OUT/drv" -lpthread -lpng
