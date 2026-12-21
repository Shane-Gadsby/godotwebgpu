#!/usr/bin/env bash
# Builds Monado (the open source OpenXR runtime) from its release tarball into its own folder, for run.sh. Nothing is installed
# system wide and nothing is registered as the active OpenXR runtime: run.sh picks it per process with XR_RUNTIME_JSON.
#   build_monado.sh [<folder>]   default /mnt/109313D2109313D2/applications/monado (src/, build/, deps/, install/ go inside it)
# Needs cmake, ninja, a C/C++ compiler, python3, glslang-tools and the dev packages of Vulkan, udev, hidapi, libusb and X11 (the
# runtime's CMake looks for them even though the build below only keeps the "remote" and "simulated" drivers). Eigen is header only
# and missing from most systems, so its release is downloaded and installed into <folder>/deps. About 2 minutes.
set -euo pipefail
monado_version="${MONADO_VERSION:-v25.1.0}"
eigen_version="${EIGEN_VERSION:-3.4.0}"
dest="${1:-/mnt/109313D2109313D2/applications/monado}"
mkdir -p "$dest"
# Each download goes in its own empty folder, is unpacked into another, and is only ever read, never run.
if [ ! -f "$dest/src/CMakeLists.txt" ]; then
	mkdir -p "$dest/dl-monado" "$dest/src"
	curl -sSL -o "$dest/dl-monado/monado.tar.gz" "https://gitlab.freedesktop.org/monado/monado/-/archive/$monado_version/monado-$monado_version.tar.gz"
	tar -xzf "$dest/dl-monado/monado.tar.gz" -C "$dest/src" --strip-components=1
fi
if [ ! -f "$dest/deps/eigen/share/eigen3/cmake/Eigen3Config.cmake" ]; then
	mkdir -p "$dest/dl-eigen" "$dest/deps/eigen-src" "$dest/deps/eigen-build"
	curl -sSL -o "$dest/dl-eigen/eigen.tar.gz" "https://gitlab.com/libeigen/eigen/-/archive/$eigen_version/eigen-$eigen_version.tar.gz"
	tar -xzf "$dest/dl-eigen/eigen.tar.gz" -C "$dest/deps/eigen-src" --strip-components=1
	cmake -G Ninja -S "$dest/deps/eigen-src" -B "$dest/deps/eigen-build" -DCMAKE_INSTALL_PREFIX="$dest/deps/eigen" -DBUILD_TESTING=OFF -DEIGEN_BUILD_DOC=OFF -DEIGEN_BUILD_PKGCONFIG=OFF >/dev/null
	cmake --build "$dest/deps/eigen-build" --target install >/dev/null
fi
drivers=""
for d in ARDUINO BLUBUR_S1 DAYDREAM HDK HYDRA NS PSMV PSSENSE PSVR RIFT RIFT_S SOLARXR STEAMVR_LIGHTHOUSE TWRAP VF VIVE WMR XREAL_AIR QWERTY; do
	drivers="$drivers -DXRT_BUILD_DRIVER_$d=OFF"
done
# In process runtime (no monado-service), no GUI, CLI or SLAM: the app loads libopenxr_monado.so and the devices live in it.
# shellcheck disable=SC2086
cmake -G Ninja -S "$dest/src" -B "$dest/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$dest/install" \
	-DCMAKE_PREFIX_PATH="$dest/deps/eigen" -DBUILD_TESTING=OFF -DXRT_FEATURE_SERVICE=OFF -DXRT_FEATURE_OPENXR=ON \
	-DXRT_FEATURE_CLI=OFF -DXRT_FEATURE_GUI=OFF -DXRT_FEATURE_SLAM=OFF -DXRT_FEATURE_STEAMVR_PLUGIN=OFF -DXRT_FEATURE_DEBUG_GUI=OFF \
	-DXRT_HAVE_SDL2=OFF -DXRT_HAVE_OPENCV=OFF -DXRT_HAVE_LIBUSB=OFF -DXRT_HAVE_LIBUVC=OFF -DXRT_HAVE_V4L2=OFF -DXRT_HAVE_SYSTEMD=OFF \
	-DXRT_HAVE_OPENGL=OFF -DXRT_HAVE_OPENGLES=OFF -DXRT_HAVE_EGL=OFF -DXRT_HAVE_WAYLAND=OFF -DXRT_HAVE_XLIB=OFF -DXRT_HAVE_XCB=OFF \
	-DXRT_BUILD_DRIVER_REMOTE=ON -DXRT_BUILD_DRIVER_SIMULATED=ON $drivers
cmake --build "$dest/build"
cmake --build "$dest/build" --target install
echo "Monado $monado_version installed: $dest/install/share/openxr/1/openxr_monado.json"
