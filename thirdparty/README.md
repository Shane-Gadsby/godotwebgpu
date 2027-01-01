# Third party libraries

Please keep categories (`##` level) listed alphabetically and matching their
respective folder names. Use two empty lines to separate categories for
readability.


## accesskit

- Upstream: https://github.com/AccessKit/accesskit-c
- Version: 0.23.1 (8b6ed37c20ed4c59390e253407983333053662ba, 2026)
- License: MIT

Files extracted from upstream source:

- `include/accesskit.h`
- `LICENSE-MIT`


## amd-fsr

- Upstream: https://github.com/GPUOpen-Effects/FidelityFX-FSR
- Version: 1.0.2 (a21ffb8f6c13233ba336352bdff293894c706575, 2021)
- License: MIT

Files extracted from upstream source:

- `ffx_a.h` and `ffx_fsr1.h` from `ffx-fsr`
- `license.txt`


## amd-fsr2

- Upstream: https://github.com/GPUOpen-Effects/FidelityFX-FSR2
- Version: 2.2.1 (1680d1edd5c034f88ebbbb793d8b88f8842cf804, 2023)
- License: MIT

Files extracted from upstream source:

- `ffx_*.cpp` and `ffx_*.h` from `src/ffx-fsr2-api`
- `shaders` folder from `src/ffx-fsr2-api` with `ffx_*.hlsl` files excluded
- `LICENSE.txt`

Patches:

- `0001-build-fixes.patch` ([GH-81197](https://github.com/godotengine/godot/pull/81197))
- `0002-godot-fsr2-options.patch` ([GH-81197](https://github.com/godotengine/godot/pull/81197))
- `0003-storage-format-fix.patch` ([GH-119342](https://github.com/godotengine/godot/pull/119342))
- `0004-remove-unused-srv-binding.patch` ([GH-84976](https://github.com/godotengine/godot/pull/84976))
- `0005-missing-force16-includes.patch` ([GH-125150](https://github.com/godotengine/godot/pull/125150))
- `0006-webgpu-no-image-atomics.patch` (Godot WebGPU fork only: `NO_IMAGE_ATOMICS`
  storage-buffer forms of the SPD global atomic and the reconstructed previous
  depth, `SPD_NO_WAVE_OPERATIONS`, and a fixed `rgba16f` upscaled output, since
  WGSL has neither texture atomics nor formatless storage textures)
- `0007-godot-reactive-mask-from-alpha.patch` (Godot WebGPU fork only:
  `FFX_FSR2_OPTION_GODOT_REACTIVE_MASK_FROM_ALPHA` makes `LoadReactiveMask()` read the
  reactivity from the alpha of the color buffer Godot binds, instead of `.r` through
  an alpha-swizzled view, since WebGPU texture views cannot swizzle)


## amd-fsr3

- Upstream: https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK
- Version: 1.1.4 (tag v1.1.4, 2025)
- License: MIT

Files extracted from upstream source (the FSR 3 upscaler, frame interpolation and optical flow):

- `sdk/src/components/fsr3upscaler/ffx_fsr3upscaler.cpp` and `ffx_fsr3upscaler_private.h`
- `sdk/src/components/frameinterpolation/ffx_frameinterpolation.cpp` and `ffx_frameinterpolation_private.h`
- `sdk/src/components/opticalflow/ffx_opticalflow.cpp` and `ffx_opticalflow_private.h`
- `sdk/src/shared/ffx_assert.cpp` (not compiled: it is the same file as `amd-fsr2`'s), `ffx_message.cpp`,
  `ffx_object_management.cpp` and `ffx_object_management.h`
- `sdk/include/FidelityFX/host/{ffx_assert,ffx_error,ffx_frameinterpolation,ffx_fsr3upscaler,ffx_interface,ffx_message,ffx_opticalflow,ffx_types,ffx_util}.h`
  into `include/FidelityFX/host`
- `sdk/include/FidelityFX/gpu/*.h` and its `fsr1`, `fsr3upscaler`, `frameinterpolation`, `opticalflow` and `spd`
  folders, flattened into `shaders`, with the Vulkan GLSL passes from `sdk/src/backends/vk/shaders/fsr3upscaler`,
  `frameinterpolation` and `opticalflow`
- `LICENSE.txt`

Patches:

- `0001-flat-shaders-godot-bindings.patch` (the shaders in one folder, since Godot's GLSL builder resolves an include
  relative to the including file; the passes lose their `#version` line, which Godot's own wrappers carry; the samplers
  move from binding 1000 and 1001 to 100 and 101)
- `0002-linux-build-fixes.patch` (`_countof` and `wcscpy_s`, which are MSVC's; a context twice the size, since `wchar_t` is four bytes here; `FFX_UNUSED` in the message helper)
- `0003-godot-reactive-mask-from-alpha.patch` (`FFX_FSR3UPSCALER_OPTION_GODOT_REACTIVE_MASK_FROM_ALPHA`: the reactivity is read
  from the alpha of the colour buffer Godot binds, as in `amd-fsr2`'s 0007)
- `0004-luma-history-format.patch` (`rw_luma_history` is declared `rgba8` and the resource is `R16G16B16A16_FLOAT`; the
  declaration follows the resource)
- `0005-rcas-single-include.patch` (RCAS's pass included `ffx_fsr1.h` in both branches of an `#if`; Godot's GLSL builder
  inlines an include wherever it sits and a file only once, so the branch taken lacked the filter)
- `0006-frame-interpolation-flat-shaders-godot-bindings.patch` (0001 for the frame interpolation and optical flow
  shaders: flat includes, no `#version` line, the linear sampler at binding 101)
- `0007-frame-interpolation-linux-build-fixes.patch` (0002 for the frame interpolation and optical flow host code)
- `0008-jobs-without-whole-struct-copies.patch` (a GPU job description is about 72 KB here, a whole `FfxPipelineState`
  with a 64 character name for every binding slot, and `= {}` zeroed and `=` copied all of it several times for each job;
  the jobs are built in place with only what a backend reads. 0.17 ms of CPU a frame under frame generation)
- `0009-mingw-swprintf.patch` (standard `swprintf` instead of MSVC's `swprintf_s`, which MinGW does not declare)
- `0010-optical-flow-luma-clamp.patch` (the optical flow stores its luma as `uint(luma * 255)` in an `r8ui` image; HDR colour
  above the luminance range given could wrap it, so it is clamped to 0..1 first. Identical for SDR, whose luma never leaves it)

The backend that runs it on `RenderingDevice` is `servers/rendering/renderer_rd/effects/fsr3/fsr3.cpp`, written after the one in
godotengine/godot#111631 (HydrogenC, MIT), which integrates the same SDK version.


## angle

- Upstream: https://chromium.googlesource.com/angle/angle/
- Version: git (chromium/8118, d39da9a2abc47fc5fee3711b18b461feab80d34c, 2026)
- License: BSD-3-Clause

Files extracted from upstream source:

- `include/EGL/` and `include/KHR/`
- `LICENSE`


## astcenc

- Upstream: https://github.com/ARM-software/astc-encoder
- Version: 5.3.0 (30aabb3f42406df45a910d8496f9bee17eeba9bb, 2025)
- License: Apache 2.0

Files extracted from upstream source:

- `astcenc_*` and `astcenc.h` files from `Source`
- `LICENSE.txt`


## basis_universal

- Upstream: https://github.com/BinomialLLC/basis_universal
- Version: git (b1110111d4a93c7dd7de93ce3d9ed8fcdfd114f2, 2025)
- License: Apache 2.0

Files extracted from upstream source:

- `encoder/` and `transcoder/` folders, with the following files removed from `encoder`:
  `3rdparty/{qoi.h,tinydds.h,tinyexr.cpp,tinyexr.h}`
- `LICENSE`

Patches:

- `0001-external-zstd-pr344.patch` ([GH-73441](https://github.com/godotengine/godot/pull/73441))
- `0002-external-tinyexr.patch` ([GH-97582](https://github.com/godotengine/godot/pull/97582))
- `0003-remove-tinydds-qoi.patch` ([GH-97582](https://github.com/godotengine/godot/pull/97582))
- `0004-clang-warning-exclude.patch` ([GH-111346](https://github.com/godotengine/godot/pull/111346))
- `0005-unused-typedef.patch` ([GH-111445](https://github.com/godotengine/godot/pull/111445))
- `0006-explicit-includes.patch` ([GH-111767](https://github.com/godotengine/godot/pull/111767))
- `0007-unused-value.patch` ([GH-125561](https://github.com/godotengine/godot/pull/125561))


## box3d

- Upstream: https://github.com/erincatto/box3d
- Version: git (9e5a4cde862fba95ff19f096b79567f3ea6c01fd, 2026)
- License: MIT

Files extracted from upstream source:

- All `.c`, `.h` and `.inl` files in `src/` (`src/CMakeLists.txt` and `src/box3d.natvis` are not needed)
- All files in `include/box3d/`
- `LICENSE` (as `LICENSE.txt`)


## brotli

- Upstream: https://github.com/google/brotli
- Version: 1.2.1 (db24a98aed38a16de78cc05ca15cdd8dc2a0d92d, 2026)
- License: MIT

Files extracted from upstream source:

- `common/`, `dec/` and `include/` folders from `c/`,
  minus the `dictionary.bin*` files
- `LICENSE`


## certs

- Upstream: https://github.com/bagder/ca-bundle
- Version: git (c4d4f0b9ed23c6ef1d19ad2565598cf0c2b24112, 2026)
- License: MPL 2.0

Files extracted from upstream source:

- `ca-bundle.crt`


## clipper2

- Upstream: https://github.com/AngusJohnson/Clipper2
- Version: 2.0.1 (21ebba05db8894f0c7217ad35ea518080f324946, 2025)
- License: BSL 1.0

Files extracted from upstream source:

- `CPP/Clipper2Lib/` folder
- `LICENSE`

Patches:

- `0001-disable-exceptions.patch` ([GH-80796](https://github.com/godotengine/godot/pull/80796))
- `0002-llvm-21-header.patch` ([GH-113857](https://github.com/godotengine/godot/pull/113857))


## cvtt

- Upstream: https://github.com/elasota/ConvectionKernels
- Version: git (350416daa4e98f1c17ffc273b134d0120a2ef230, 2022)
- License: MIT

Files extracted from upstream source:

- All `.cpp` and `.h` files except the folders `MakeTables` and `etc2packer`
- `LICENSE.txt`

Patches:

- `0001-revert-bc6h-reorg.patch` ([GH-73715](https://github.com/godotengine/godot/pull/73715))


## d3d12ma

- Upstream: https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator
- Version: 3.1.0 (0fa62ed3a0a69b73230a8ec1faa752d4061c8dc8, 2026)
- License: MIT

Files extracted from upstream source:

- `src/D3D12MemAlloc.cpp`, `src/D3D12MemAlloc.natvis`
- `include/D3D12MemAlloc.h`
- `LICENSE.txt`, `NOTICES.txt`

Patches:

- `0001-mingw-support.patch` ([GH-83452](https://github.com/godotengine/godot/pull/83452))


## directx_headers

- Upstream: https://github.com/microsoft/DirectX-Headers
- Version: git (25411c74bb9cc7c416b2ff01b3ad8a306811dfdd, 2025)
- License: MIT

Files extracted from upstream source:

- `include/directx/*.h`
- `include/dxguids/*.h`
- `LICENSE`

Patches:

- `0001-win7-8-dynamic-load.patch` ([GH-88496](https://github.com/godotengine/godot/pull/88496))


## doctest

- Upstream: https://github.com/onqtam/doctest
- Version: 2.5.3 (2d0a9359a60c51affe2a9bebb1be1dca47868151, 2026)
- License: MIT

Files extracted from upstream source:

- `doctest/doctest.h`
- `LICENSE.txt`


## dr_libs

- Upstream: https://github.com/mackron/dr_libs
- Version: mp3-0.7.4 (aec2dd20667f54acfdb66031217df6d240f56c52, 2026)
- License: Public Domain or Unlicense or MIT-0

Files extracted from upstream source:

- `dr_mp3.h`
- `LICENSE`

`dr_bridge.h` is a Godot file and should be preserved on updates.


## embree

- Upstream: https://github.com/embree/embree
- Version: 4.4.0 (ff9381774dc99fea81a932ad276677aad6a3d4dd, 2025)
- License: Apache 2.0

Files extracted from upstream:

- All `.cpp` files listed in `modules/raycast/godot_update_embree.py`
- All header files in the directories listed in `modules/raycast/godot_update_embree.py`
- All config files listed in `modules/raycast/godot_update_embree.py`
- `LICENSE.txt`

Patches:

- `0001-disable-exceptions.patch` ([GH-48050](https://github.com/godotengine/godot/pull/48050))
- `0002-godot-config.patch` ([GH-88783](https://github.com/godotengine/godot/pull/88783))
- `0003-emscripten-nthreads.patch` ([GH-69799](https://github.com/godotengine/godot/pull/69799))
- `0004-mingw-no-cpuidex.patch` ([GH-92488](https://github.com/godotengine/godot/pull/92488))
- `0005-mingw-llvm-arm64.patch` ([GH-93364](https://github.com/godotengine/godot/pull/93364))
- `0006-explicit-includes.patch` ([GH-111767](https://github.com/godotengine/godot/pull/111767))

The `modules/raycast/godot_update_embree.py` script can be used to pull the
relevant files from the latest Embree release and apply patches automatically.


## enet

- Upstream: https://github.com/lsalzman/enet
- Version: 1.3.18 (2662c0de09e36f2a2030ccc2c528a3e4c9e8138a, 2024)
- License: MIT

Files extracted from upstream source:

- All `.c` files in the main directory (except `unix.c` and `win32.c`)
- The `include/enet/` folder (except `unix.h` and `win32.h`)
- `LICENSE` file
- Added 3 files `enet_godot.cpp`, `enet/enet_godot.h`, and `enet/enet_godot_ext.h`,
  providing ENet socket implementation using Godot classes, allowing IPv6 and DTLS.

Patches:

- `0001-godot-socket.patch` ([GH-7985](https://github.com/godotengine/godot/pull/7985))

Important: Building against a system wide ENet is possible, but will limit its
functionality to IPv4 only and no DTLS. We recommend against it.


## etcpak

- Upstream: https://github.com/wolfpld/etcpak
- Version: 2.1 (7f15da4739cc5f8562311bdbb800436986d268ca, 2026)
- License: BSD-3-Clause

Files extracted from upstream source:

- Only the files relevant for compression (i.e. `Process*.cpp` and their deps):
  ```
  Dither.{cpp,hpp} ForceInline.hpp Math.hpp ProcessCommon.hpp ProcessRGB.{cpp,hpp}
  ProcessDxtc.{cpp,hpp} Tables.{cpp,hpp} Vector.hpp
  ```
- The files `DecodeRGB.{cpp,hpp}` are based on the code from the original repository.
- `AUTHORS.txt` and `LICENSE.txt`

Patches:

- `0001-remove-bc7enc.patch` ([GH-101362](https://github.com/godotengine/godot/pull/101362))


## fonts

- `DroidSansFallback.woff2`:
  * Upstream: https://android.googlesource.com/platform/frameworks/base/+/master/data/fonts/
  * Version: 2.31 (97be1549ce65e01584483aec6b0b40537605db4d, 2010)
  * License: Apache 2.0
- `DroidSansJapanese.woff2`:
  * Upstream: https://android.googlesource.com/platform/frameworks/base/+/master/data/fonts/
  * Version: 1.20 (3a084af2e90849aaa8beb3a610189e3399c63ea0, 2012)
  * License: Apache 2.0
- `Inter*.woff2`:
  * Upstream: https://github.com/rsms/inter
  * Version: v4.1 (e3a3d4c57d5ecc01453a575621882a384c1995a3, 2024)
  * License: OFL-1.1
- `JetBrainsMono_Regular.woff2`:
  * Upstream: https://github.com/JetBrains/JetBrainsMono
  * Version: 2.304 (cd5227bd1f61dff3bbd6c814ceaf7ffd95e947d9, 2023)
  * License: OFL-1.1
- `NotoSansBengali*.woff2`:
  * Upstream: https://github.com/notofonts/bengali
  * Version: 3.011 (85d80394cbbbb798ca0a41c983902e6cf77be3a3, 2026)
  * License: OFL-1.1
- `NotoSansDevanagari*.woff2`:
  * Upstream: https://github.com/notofonts/devanagari
  * Version: 2.006 (bb8d2566a1708ef2dcc6396ee2eb261a18967f76, 2024)
  * License: OFL-1.1
- `NotoSansGeorgian*.woff2`:
  * Upstream: https://github.com/notofonts/georgian
  * Version: 2.005 (c02e5483c2dd63c5cf223845010ebd6e6dc56aec, 2024)
  * License: OFL-1.1
- `NotoSansHebrew*.woff2`:
  * Upstream: https://github.com/notofonts/hebrew
  * Version: 3.001 (036f3206f67caac235cf8546a7751d3440771a7e, 2024)
  * License: OFL-1.1
- `NotoSansMalayalam*.woff2`:
  * Upstream: https://github.com/notofonts/malayalam
  * Version: 2.104 (0fd65e553a6af3dc1c09ed39dfe8933e01c17b32, 2023)
  * License: OFL-1.1
- `NotoSansOriya*.woff2`:
  * Upstream: https://github.com/notofonts/oriya
  * Version: 2.006 (97abab82ec512f8a4a98c389352f194a03385ce2, 2024)
  * License: OFL-1.1
- `NotoSansSinhala*.woff2`:
  * Upstream: https://github.com/notofonts/sinhala
  * Version: 3.000 (032355e96de5bac83fd996535af3d13b1fbfeccf, 2025)
  * License: OFL-1.1
- `NotoSansTamil*.woff2`:
  * Upstream: https://github.com/notofonts/tamil
  * Version: 2.004 (f34a08d1ae3fa810581f63410296d971bdcd62dc, 2023)
  * License: OFL-1.1
- `NotoSansTelugu*.woff2`:
  * Upstream: https://github.com/notofonts/telugu
  * Version: 2.005 (e97c3409a8347d68cccd06a82a68b418c315ee0c, 2023)
  * License: OFL-1.1
- `NotoSansThai*.woff2`:
  * Upstream: https://github.com/notofonts/thai
  * Version: 2.002 (f8b482c158650260bba5d5edba9da3e8bb7185b4, 2023)
  * License: OFL-1.1
- `OpenSans_SemiBold.woff2`:
  * Upstream: https://github.com/googlefonts/opensans
  * Version: git (bd7e37632246368c60fdcbd374dbf9bad11969b6, 2023)
  * License: OFL-1.1
- `Vazirmatn*.woff2`:
  * Upstream: https://github.com/rastikerdar/vazirmatn
  * Version: 33.003 (83629f877e8f084cc07b47030b5d3a0ff06c76ec, 2022)
  * License: OFL-1.1

All fonts are converted from the unhinted `.ttf` sources using the
`https://github.com/google/woff2` tool.

Use UI font variant if available, because it has tight vertical metrics and good
for UI.


## freetype

- Upstream: https://gitlab.freedesktop.org/freetype/freetype
- Version: 2.15.0 (37515cf56ba3349656049edbed89ffc6f6466f2d, 2026)
- License: FreeType License (BSD-like)

Files extracted from upstream source:

- `src/` folder, minus the `dlg` and `tools` subfolders
  * These files can be removed: `.cin`, `.dat`, `.diff`, `.hin`, `.mk`, `.rc`, `README*`
  * In `src/gzip/`, keep only `ftgzip.c`
- `include/` folder, minus the `dlg` subfolder
- `LICENSE.TXT` and `docs/FTL.TXT`


## gamepadmotionhelpers

- Upstream: https://github.com/JibbSmart/GamepadMotionHelpers
- Version: git (39b578aacf34c3a1c584d8f7f194adc776f88055, 2023)
- License: MIT

Files extracted from upstream source:

- `GamepadMotion.hpp`
- `LICENSE`

Patches:

- `0001-fix-warnings.patch` ([GH-111679](https://github.com/godotengine/godot/pull/111679))


## glad

- Upstream: https://github.com/Dav1dde/glad
- Version: 2.0.8 (73db193f853e2ee079bf3ca8a64aa2eaf6459043, 2024)
- License: CC0 1.0 and Apache 2.0

Files extracted from upstream source:
- `LICENSE`

Files generated from [upstream web instance](https://gen.glad.sh/):
- `EGL/eglplatform.h`
- `KHR/khrplatform.h`
- `egl.c`
- `glad/egl.h`
- `gl.c`
- `glad/gl.h`
- `glx.c`
- `glad/glx.h`

See the permalinks in `glad/egl.h`, `glad/gl.h` and `glad/glx.h`
to regenerate the files with a new version of the web instance.

Patches:

- `0001-enable-both-gl-and-gles.patch` ([GH-72831](https://github.com/godotengine/godot/pull/72831))
- `0002-revert-egl_static-removal.patch` ([GH-107312](https://github.com/godotengine/godot/pull/107312))


## glslang

- Upstream: https://github.com/KhronosGroup/glslang
- Version: vulkan-sdk-1.4.335.0 (b5782e52ee2f7b3e40bb9c80d15b47016e008bc9, 2025)
- License: glslang

Version should be kept in sync with the one of the used Vulkan SDK (see `vulkan`
section).

Files extracted from upstream source:

- `glslang/` folder (except the `glslang/HLSL` and `glslang/ExtensionHeaders`
  subfolders), `SPIRV/` folder
  * Remove C interface code: `CInterface/` folders, files matching `"*_c[_\.]*"`
  * Remove `glslang/stub.cpp`
  * Remove `SPIRV/spirv.hpp11` (should use copy from `thirdparty/spirv-headers`)
- Run `cmake . && make` and copy generated `include/glslang/build_info.h`
  to `glslang/build_info.h`
- `LICENSE.txt`
- Unnecessary files like `CMakeLists.txt` or `updateGrammar` removed

Patches:

- `0001-apple-disable-absolute-paths.patch` ([GH-92010](https://github.com/godotengine/godot/pull/92010))
- `0002-apple-m1-msaa-fix.patch` ([GH-116225](https://github.com/godotengine/godot/pull/116225))
- `0003-preprocessor-token-name-memcpy.patch` ([GH-123319](https://github.com/godotengine/godot/pull/123319))


## graphite

- Upstream: https://github.com/silnrsi/graphite
- Version: 1.3.15 (ca8d821e60a15b6c24e404c9086992c975d8e1cf, 2026)
- License: MIT

Files extracted from upstream source:

- The `include` folder
- The `src` folder (minus `CMakeLists.txt` and `files.mk`)
- `COPYING`


## grisu2

- Upstream: https://github.com/simdjson/simdjson/blob/master/src/to_chars.cpp
- Version: git (667d0ed3c77f55cbda2082b034168d69898d1f88, 2025)
- License: Apache and MIT

Files extracted from upstream source:

- The `src/to_chars.cpp` file renamed to `grisu2.h` and slightly modified.

`LICENSE` and `README.md` are Godot files and should be preserved on updates.

Patches:

- `0001-godot-changes.patch` ([GH-98750](https://github.com/godotengine/godot/pull/98750))


## harfbuzz

- Upstream: https://github.com/harfbuzz/harfbuzz
- Version: 15.0.0 (35f656a1a2bab548ea7f54a6dd3fba2b09680d14, 2026)
- License: MIT

Files extracted from upstream source:

- `AUTHORS`, `COPYING`, `THANKS`
- From the `src` folder, recursively:
  - All the `.cc`, `.h`, `.hh` files
  - Except `main.cc`, `harfbuzz*.cc`, `harfrust.cc`, `failing-alloc.c`, `test*.cc`, `hb-gpu*.*`, `hb-wasm*.*`, `hb-harfrust.cc`, `wasm/*`, `ms-use/*`, `rust/*`


## icu4c

- Upstream: https://github.com/unicode-org/icu
- Version: 79.1 (ddc6b66926bfac6036144ca9902992a0d6d50af9, 2026)
- License: Unicode

Files extracted from upstream source:

- The `common` folder, except `BUILD.bazel`, `Makefile.in`, `common.rc`,
  `common*.vcxproj*`, `rbbicst.pl`, `rbbirpt.txt` and `sources.txt`
- `scriptset.*`, `ucln_in.*`, `uspoof.cpp` and `uspoof_impl.*` from the `i18n` folder
- `uspoof.h` from the `i18n/unicode` folder
- `LICENSE`

Files generated from upstream source:

- The `icudt_godot.dat` built with the provided `godot_data.json` config file (see
  https://github.com/unicode-org/icu/blob/master/docs/userguide/icu_data/buildtool.md
  for instructions).

1. Download and extract both `icu4c-{version}-src.tgz` and `icu4c-{version}-data.zip`
  (replace `data` subfolder from the main source archive)
2. Build ICU with default options: `./runConfigureICU {PLATFORM} && make`
3. Reconfigure ICU with custom data config:
   `ICU_DATA_FILTER_FILE={GODOT_SOURCE}/thirdparty/icu4c/godot_data.json ./runConfigureICU {PLATFORM} --with-data-packaging=common`
4. Delete `data/out` folder and rebuild data: `cd data && rm -rf ./out && make`
5. Copy `source/data/out/icudt{ICU_VERSION}l.dat` to the `{GODOT_SOURCE}/thirdparty/icu4c/icudt_godot.dat`

Patches:

- `0001-ustr-literals.patch` ([GH-124792](https://github.com/godotengine/godot/pull/124792))
- `0002-tuple-include.patch` ([GH-124792](https://github.com/godotengine/godot/pull/124792))


## jolt_physics

- Upstream: https://github.com/jrouwe/JoltPhysics
- Version: 5.6.0 (e77f175595e64cb44218cc9d9d56fc365ad0e36a, 2026)
- License: MIT

Files extracted from upstream source:

- All files in `Jolt/`, except `Jolt/Jolt.cmake`, any files dependent on `ENABLE_OBJECT_STREAM` as seen in `Jolt/Jolt.cmake` and the `Jolt/Physics/Hair/`, `Jolt/Compute/` and `Jolt/Shaders/` folders.
- `LICENSE`

Patches:

- `0001-backport-upstream-commit-63f2f57.patch` ([GH-121974](https://github.com/godotengine/godot/pull/121974))


## kenney_input_prompts

- Upstream: https://kenney.nl/assets/input-prompts
- Version: 1.5A (2026)
- License: CC0 1.0

Used by `modules/html_ui` for the built-in glyphs of `<godot-input>` (button prompts for the keyboard, mouse and Xbox,
PlayStation and Switch pads), turned into path data at build time by `modules/html_ui/view/input_glyphs/input_glyphs_gen.py`
and drawn as inline SVG in the element's colour. Only the files that script's table names are kept.

Files extracted from upstream source:

- `License.txt`
- `Keyboard & Mouse/Vector/keyboard_*.svg` and `mouse_*.svg` as `keyboard/`, `Xbox Series/Vector/xbox_*.svg` as `xbox/`,
  `PlayStation Series/Vector/playstation*.svg` as `playstation/` and `Nintendo Switch/Vector/switch_*.svg` as `switch/`: the
  filled variants, not the `_outline` ones, unchanged. The folder names in the pack are different, so the build reads the
  short names

Notes:

- The pack was taken from a mirror of Kenney's zip (https://github.com/Maaack/Kenney-Input-Prompts, its `License.txt` intact),
  because the zip on kenney.nl is only served through a signed download link. The files are the ones in his zip

## lexbor

- Upstream: https://github.com/lexbor/lexbor
- Version: 3.0.1 (7e278c0188489bfce6b71ced0cc900cbb31e6244, 2026)
- License: Apache 2.0

Used by `modules/html_ui` to parse HTML (the WHATWG tree builder). Only what the HTML parser needs is extracted.

Files extracted from upstream source:

- `source/lexbor/core/`, `dom/`, `html/`, `ns/` and `tag/` folders as `lexbor/core/` and so on, without the `config.cmake` files
- The headers of `source/lexbor/encoding/` as `lexbor/encoding/` (the parser takes UTF-8 and never calls the module, whose
  tables are 11 MB of source, so no `.c` file of it is built)
- `LICENSE` and `NOTICE`

Added files (not upstream):

- `ports/godot/memory.c`: the portable part of upstream's `source/lexbor/ports/posix/lexbor/core/memory.c` (plain
  malloc/realloc/calloc/free), built on every platform instead of one of upstream's port layers (`perf` and `fs`, which
  need POSIX or Win32 and which the HTML parser never calls, are not built)
- `lexbor/html/source_spans.h`, see the patch below

Patches:

- `patches/0001-source-spans.patch`: records the input positions a node was made from. `lxb_dom_node_t` gets
  `src_begin`, `src_end`, `src_aux_begin` and `src_aux_end` (pointers into the parsed buffer; the tree builder sets them
  for elements, attributes, text and comments made from a token, and `lxb_dom_document_t::user` points at a
  `lxb_html_source_spans_t` that says which token text is being inserted), which `modules/html_ui` turns into source
  spans for its editor. Nothing changes when `user` is NULL, except that positions stay NULL


## libbacktrace

- Upstream: https://github.com/ianlancetaylor/libbacktrace
- Version: git (4d2dd0b172f2c9192f83ba93425f868f2a13c553, 2022)
- License: BSD-3-Clause

Files extracted from upstream source:

- `*.{c,h}` files for Windows platform, i.e. remove the following:
  * `allocfail.c`, `instrumented_alloc.c`, `*test*.{c,h}`
  * `elf.c`, `macho.c`, `mmap.c`, `mmapio.c`, `nounwind.c`, `unknown.c`, `xcoff.c`
- `LICENSE`

Files generated from upstream source:

- `backtrace-supported.h` and `config.h`, generated by running `configure`
  for a MinGW (Windows) target

Patches:

- `0001-big-files-support.patch` ([GH-100281](https://github.com/godotengine/godot/pull/100281))


## libjpeg-turbo

- Upstream: https://github.com/libjpeg-turbo/libjpeg-turbo
- Version: 3.1.3 (af9c1c268520a29adf98cad5138dafe612b3d318, 2025)
- License: BSD-3-Clause and IJG

Files extracted from upstream source:

- `src/*.{c,h}` except for:
  * `cdjpeg.c cjpeg.c djpeg.c example.c jcdiffct.c jclhuff.c jclossls.c jcstest.c jddiffct.c jdlhuff.c jdlossls.c jlossls.h jpegtran.c rdbmp.c rdcolmap.c rdgif.c rdjpgcom.c rdppm.c rdswitch.c rdtarga.c strtest.c tjbench.c tjcomp.c tjdecomp.c tjtran.c tjunittest.c tjutil.c wrbmp.c wrgif.c wrjpgcom.c wrppm.c wrtarga.c`
- `LICENSE.md`
- `README.ijg`

Patches:

- `0001-cmake-generated-headers.patch` ([GH-104347](https://github.com/godotengine/godot/pull/104347))
  * Compare with CMake-generated headers to bump version and added potential new config values.
- `0002-disable-16bitlossless.patch` ([GH-104347](https://github.com/godotengine/godot/pull/104347))
- `0003-remove-bmp-ppm-support.patch` ([GH-104347](https://github.com/godotengine/godot/pull/104347))


## libktx

- Upstream: https://github.com/KhronosGroup/KTX-Software
- Version: 4.4.2 (4d6fc70eaf62ad0558e63e8d97eb9766118327a6, 2025)
- License: Apache 2.0

Files extracted from upstream source:

- `LICENSE.md`
- `include/` minus `.clang-format`
- `external/dfdutils/LICENSE.adoc` as `LICENSE.dfdutils.adoc`
- `external/dfdutils/LICENSES/Apache-2.0.txt`
- `external/dfdutils/{KHR/,dfd.h,colourspaces.c,createdfd.c,interpretdfd.c,printdfd.c,queries.c,dfd2vk.inl,vk2dfd.*}`
- `lib/{basis_sgd.h,formatsize.h,gl_format.h,ktxint.h,uthash.h,vk_format.h,vkformat_enum.h,checkheader.c,swap.c,hashlist.c,vkformat_check*.c,vkformat_typesize.c,basis_transcode.cpp,miniz_wrapper.cpp,filestream.*,memstream.*,texture*}`
- `other_include/KHR/`
- `utils/unused.h`

Patches:

- `0001-external-basisu.patch` ([GH-76572](https://github.com/godotengine/godot/pull/76572))
- `0002-disable-astc-block-ext.patch` ([GH-76572](https://github.com/godotengine/godot/pull/76572))
- `0003-basisu-1.60.patch` ([GH-103968](https://github.com/godotengine/godot/pull/103968))


## libogg

- Upstream: https://github.com/xiph/ogg
- Version: 1.3.6 (be05b13e98b048f0b5a0f5fa8ce514d56db5f822, 2025)
- License: BSD-3-Clause

Files extracted from upstream source:

- `src/*.{c,h}`
- `include/ogg/*.h` in `ogg/` (run `configure` to generate `config_types.h`)
- `COPYING`


## libpng

- Upstream: https://github.com/pnggroup/libpng
- Version: 1.6.59 (cd952f49f95bb27154ae77dbb103032d95f6e580, 2026)
- License: libpng/zlib

Files extracted from upstream source:

- All `.c` and `.h` files of the main directory, apart from `example.c` and `pngtest.c`
- `arm/`, `intel/`, `loongarch/`, and `powerpc/` folders, except `arm/filter_neon.S` and `.editorconfig` files
- `scripts/pnglibconf.h.prebuilt` as `pnglibconf.h`
- `LICENSE`


## libtheora

- Upstream: https://github.com/xiph/theora
- Version: 1.2.0 (8e4808736e9c181b971306cc3f05df9e61354004, 2025)
- License: BSD-3-Clause

Files extracted from upstream source:

- All `.c` and `.h` files in `lib/`, except `arm/` and `c64x/` folders
- `include/theora/` minus `Makefile.am`
- `COPYING` and `LICENSE`


## libvorbis

- Upstream: https://github.com/xiph/vorbis
- Version: 1.3.7 (0657aee69dec8508a0011f47f3b69d7538e9d262, 2020)
- License: BSD-3-Clause

Files extracted from upstream source:

- `lib/*` except from: `CMakeLists.txt`, `lookups.pl`, `Makefile.*`, `misc.c`
- `include/vorbis/` minus `Makefile.am`
- `COPYING`


## libwebp

- Upstream: https://chromium.googlesource.com/webm/libwebp/
- Version: 1.6.0 (4fa21912338357f89e4fd51cf2368325b59e9bd9, 2025)
- License: BSD-3-Clause

Files extracted from upstream source:

- `src/` and `sharpyuv/` except from `.am`, `.rc` and `.in` files
- `AUTHORS`, `COPYING`, `PATENTS`

Patches:

- `0001-msvc-node-debug-rename.patch` ([GH-75769](https://github.com/godotengine/godot/pull/75769))
- `0002-msvc-arm64-fpstrict.patch` ([GH-94655](https://github.com/godotengine/godot/pull/94655))
- `0003-clang-cl-sse2-sse41-avx2.patch` ([GH-92316](https://github.com/godotengine/godot/pull/92316))
- `0004-emscripten-cppdefine.patch` ([GH-122412](https://github.com/godotengine/godot/pull/122412))


## linuxbsd_headers

See `linuxbsd_headers/README.md`.


## manifold

- Upstream: https://github.com/elalish/manifold
- Version: 3.5.2 (11235e6b8ebea2dbed8aec4285685aafd3d95667, 2026)
- License: Apache 2.0

File extracted from upstream source:

- `src/` and `include/`, except from `CMakeLists.txt`, `cross_section.h`
- `AUTHORS`, `LICENSE`

Patches:

- `0001-missing-include.patch` ([GH-120018](https://github.com/godotengine/godot/pull/120018))


## mbedtls

- Upstream: https://github.com/Mbed-TLS/mbedtls
- Version: 4.1.2 (8808d31cdffb1a2c82645a531a96a0f26dd3e8c3, 2026)
- License: Apache 2.0

Update instructions:

- If you are updating from git sources and not an official release tarball you must first
  run the following scripts from the mbedTLS source directory:
  - `scripts/make_generated_files.py`
  - `tf-psa-crypto/scripts/generate_config_checks.py`
  - `tf-psa-crypto/scripts/generate_driver_wrappers.py`

File extracted from upstream release tarball:

- Relevant headers and library files via the script in `thirdparty/mbedtls/extract_mbedtls_sources.py`
- `LICENSE` (edited to keep only the Apache 2.0 variant)
- Added 3 headers `godot_mbedtls_config.h`, `godot_psa_config.h` and `threading_alt.h` in `thirdparty/mbedtls/godot` for build configuration
- Added `thirdparty/mbedtls/godot/godot_mbedtls_platform.cpp` to implement some mbedTLS platform functions using Godot-native APIs

Patches:

- `0001-fix-msvc-light.patch` ([GH-124014](https://github.com/godotengine/godot/pull/124014))


## meshoptimizer

- Upstream: https://github.com/zeux/meshoptimizer
- Version: 1.3 (9e1f07b159d3cb777f1c67ed31fc11fd117986f4, 2026)
- License: MIT

Files extracted from upstream repository:

- All files in `src/`
- `LICENSE.md`


## metal-cpp

- Upstream: https://developer.apple.com/metal/cpp/ (mirrored at https://github.com/apple/metal-cpp)
- Version: 26.0 (f567ed836e4cbb85788c42115a2682bbe68097ee, 2025)
- License: Apache 2.0

Update instructions:

- Download latest metal-cpp ZIP from https://developer.apple.com/metal/cpp/
- Run `update-metal-cpp.sh <path to the downloaded zip>` to extract the relevant files and apply patches.

Files extracted from upstream source:

- `Foundation/`, `Metal/`, `MetalFX/` and `QuartzCore/` folders
- `LICENSE.txt`

`metal_cpp.cpp` is a Godot file and should be preserved on updates.

Patches:

- `0001-add-missing-apis.patch` ([GH-114484](https://github.com/godotengine/godot/pull/114484))
- `0002-sharedptr-nil-safe-retain-release.patch` ([GH-123439](https://github.com/godotengine/godot/pull/123439))


## mingw-std-threads

- Upstream: https://github.com/meganz/mingw-std-threads
- Version: git (c931bac289dd431f1dd30fc4a5d1a7be36668073, 2023)
- License: BSD-2-clause

Files extracted from upstream repository:

- `LICENSE`
- `mingw.condition_variable.h`
- `mingw.invoke.h`
- `mingw.mutex.h`
- `mingw.shared_mutex.h`
- `mingw.thread.h`

Patches:

- `0001-disable-exceptions.patch` ([GH-85039](https://github.com/godotengine/godot/pull/85039))
- `0002-clang-std-replacements-leak.patch` ([GH-85208](https://github.com/godotengine/godot/pull/85208))
- `0003-explicit-includes.patch` ([GH-111767](https://github.com/godotengine/godot/pull/111767))


## miniupnpc

- Upstream: https://github.com/miniupnp/miniupnp
- Version: 2.3.3 (bf4215a7574f88aa55859db9db00e3ae58cf42d6, 2025)
- License: BSD-3-Clause

Files extracted from upstream source:

- `miniupnpc/src/`
- `miniupnpc/include/` as `include/miniupnpc/`
- Remove the following test or sample files:
  `listdevices.c,minihttptestserver.c,miniupnpcmodule.c,upnpc.c,upnperrors.*,test*`
- `LICENSE`
- `src/miniupnpcstrings.h` was created manually for Godot (it is usually generated
  by CMake). Bump the version number for miniupnpc in that file when upgrading.

Patches:

- `0001-minixml-fix-buffer-read-overflow.patch` ([GH-124962](https://github.com/godotengine/godot/pull/124962))
- `0002-minixml-fix-buffer-overrun-after-namespace-separator.patch` ([GH-124962](https://github.com/godotengine/godot/pull/124962))
- `0003-minixml-fix-1-byte-out-of-bounds-read.patch` ([GH-124962](https://github.com/godotengine/godot/pull/124962))


## minizip

- Upstream: https://github.com/madler/zlib
- Version: 1.3.2 (da607da739fa6047df13e66a2af6b8bec7c2a498, 2026)
- License: zlib

Files extracted from the upstream source:

- From `contrib/minizip`:
  `{crypt.h,ints.h,ioapi.{c,h},skipset.h,unzip.{c,h},zip.{c,h}}`
  `MiniZip64_info.txt`

Patches:

- `0001-godot-seek.patch` ([GH-10428](https://github.com/godotengine/godot/pull/10428))


## misc

Collection of single-file libraries used in Godot components.

- `bcdec.h`
  * Upstream: https://github.com/iOrange/bcdec
  * Version: git (80859ed3b7afb1c527a2a99d70c61457bea72d0c, 2026)
  * License: MIT or Unlicense
- `cubemap_coeffs.h`
  * Upstream: https://research.activision.com/publications/archives/fast-filtering-of-reflection-probes
    Files https://www.activision.com/cdn/research/coeffs_const_8.txt (`low_quality_coeffs`)
    and https://www.activision.com/cdn/research/coeffs_quad_32.txt (`high_quality_coeffs`)
    (retrieved February 2020)
  * Modifications: HLSL `float4` arrays converted to C++ `float` arrays.
  * License: MIT
- `fastlz.{c,h}`
  * Upstream: https://github.com/ariya/FastLZ
  * Version: 0.5.0 (4f20f54d46f5a6dd4fae4def134933369b7602d2, 2020)
  * License: MIT
- `FastNoiseLite.h`
  * Upstream: https://github.com/Auburn/FastNoiseLite
  * Version: 1.1.0 (ee2f4eaeaffeaa599342544b22e62cb2f9cea570, 2023)
  * License: MIT
  * Patches:
    - `FastNoiseLite-0001-namespace-warnings.patch` ([GH-88526](https://github.com/godotengine/godot/pull/88526))
- `ifaddrs-android.{cc,h}`
  * Upstream: https://chromium.googlesource.com/external/webrtc/stable/talk/+/master/base/ifaddrs-android.h
  * Version: git (fbb1efa61417540336cf52976d4ff4394bfa795b, 2013)
  * License: BSD-3-Clause
  * Patches:
    - `ifaddrs-android-0001-godot-changes.patch` ([GH-24499](https://github.com/godotengine/godot/pull/24499))
    - `ifaddrs-android-0002-complete-struct.patch` ([GH-34101](https://github.com/godotengine/godot/pull/34101))
- `nvapi_minimal.h`
  * Upstream: https://download.nvidia.com/XFree86/nvapi-open-source-sdk (`R525-OpenSource.tar`),
    newer releases at https://github.com/NVIDIA/nvapi
  * Version: R525
  * License: MIT
  * Modifications: Created from upstream `nvapi.h` by removing unnecessary code.
- `ok_color.h`
  * Upstream: https://github.com/bottosson/bottosson.github.io/blob/master/misc/ok_color.h
  * Version: git (7561fbab5c8b982020ed212aebb0b8620c44b228, 2025)
  * License: MIT
  * Patches:
    - `ok_color-0001-godot-changes.patch` ([GH-59786](https://github.com/godotengine/godot/pull/59786), [GH-77036](https://github.com/godotengine/godot/pull/77036))
    - `ok_color-0002-srgb_to_okhsl_precision.patch` ([GH-104112](https://github.com/godotengine/godot/pull/104112))
- `ok_color_shader.h`
  * https://www.shadertoy.com/view/7sK3D1
  * Version: 2021-09-13
  * License: MIT
- `pcg.{cpp,h}`
  * Upstream: https://www.pcg-random.org/download.html (minimal C implementation)
    and https://github.com/imneme/pcg-c-basic
  * Version: git (bc39cd76ac3d541e618606bcc6e1e5ba5e5e6aa3, 2014)
  * License: Apache 2.0
  * Modifications: `pcg32_random_r` from the minimal C implementation, `pcg32_srandom_r`
    and `pcg32_boundedrand_r` from `pcg_basic.c`, Godot-specific header guard and includes.
- `polypartition.{cpp,h}`
  * Upstream: https://github.com/ivanfratric/polypartition
  * Version: git (7bdffb428b2b19ad1c43aa44c714dcc104177e84, 2021)
  * License: MIT
  * Patches:
    - `polypartition-0001-godot-types.patch` (2185c018f)
    - `polypartition-0002-shadow-warning.patch` ([GH-66808](https://github.com/godotengine/godot/pull/66808))
- `qoa.{c,h}`
  * Upstream: https://github.com/phoboslab/qoa
  * Version: git (1bf9bc04673df55dc554021b768006836f69d53a, 2026)
  * License: MIT
  * Modifications: Added implementation through `qoa.c`.
- `r128.{c,h}`
  * Upstream: https://github.com/fahickman/r128
  * Version: 1.6.2 (69ba68f1ea666c9136cf56e0105b0cbbe9cd1534, 2026)
  * License: Public Domain or Unlicense
  * Modifications: Added implementation through `r128.c`.
  * Patches:
    - `r128-0001-uint32-overflow.patch` ([GH-125958](https://github.com/godotengine/godot/pull/125958))
- `smaz.{c,h}`
  * Upstream: https://github.com/antirez/smaz
  * Version: git (2f625846a775501fb69456567409a8b12f10ea25, 2012)
  * License: BSD-3-Clause
  * Modifications: License included in header.
  * Patches:
    - `smaz-0001-write-string-warning.patch` ([GH-8572](https://github.com/godotengine/godot/pull/8572))
    - `smaz-0002-decompress-input-bounds.patch` ([GH-124701](https://github.com/godotengine/godot/pull/124701))
- `smolv.{cpp,h}`
  * Upstream: https://github.com/aras-p/smol-v
  * Version: git (9dd54c379ac29fa148cb1b829bb939ba7381d8f4, 2024)
  * License: Public Domain or MIT
- `stb_rect_pack.h`
  * Upstream: https://github.com/nothings/stb
  * Version: 1.01 (d14d46f6b44456eb88beac58cba833a4135d4c89, 2026)
  * License: Public Domain or Unlicense or MIT
- `yuv2rgb.h`
  * Upstream: http://wss.co.uk/pinknoise/yuv2rgb/ (`yuv2rgb003.zip`)
  * Version: 003 (2011)
  * License: BSD
  * Modifications: Table from `yuv2rgb16tab.c` and C implementations from
    `yuv4*rgb8888c.c` combined in a single header, with byte-wise pixel stores.


## msdfgen

- Upstream: https://github.com/Chlumsky/msdfgen
- Version: 1.13 (1874bcf7d9624ccc85b4bc9a85d78116f690f35b, 2025)
- License: MIT

Files extracted from the upstream source:

- `msdfgen.h`
- Files in `core/` folder, minus `export-svg.*` and `save-*.*` files
- `LICENSE.txt`

Patches:

- `0001-remove-unused-save-features.patch` ([GH-113965](https://github.com/godotengine/godot/pull/113965))


## offset_allocator

- Upstream: https://github.com/sebbbi/OffsetAllocator
- Version: git (3610a7377088b1e8c8f1525f458c96038a4e6fc0, 2023)
- License: MIT

Files extracted from upstream source:

- `offsetAllocator.cpp`, `offsetAllocator.hpp`
- `LICENSE`

`apply-patches.sh` is a Godot file to apply the patches below, and should be
preserved on updates.

Patches:

- `0001-fix-allocation-count-tracking.patch` ([GH-121392](https://github.com/godotengine/godot/pull/121392))
- `0002-fix-16-bit-node-indices.patch` ([GH-121392](https://github.com/godotengine/godot/pull/121392))
- `0003-fix-maximum-allocation-size.patch` ([GH-121392](https://github.com/godotengine/godot/pull/121392))
- `0004-add-header-guard.patch` ([GH-121392](https://github.com/godotengine/godot/pull/121392))


## openriglogic

- Upstream: https://github.com/EpicGames/openriglogic
- Version: 5.8 branch (55756aca0c4c55adc56ad68a796bcc1c0bf6fa5a, 2026)
- License: MIT

Files extracted from upstream repository:

- All files in `include/` and `src/`
- `LICENSE`

Patches:

- `0001-scopedptr-type-traits.patch` (`pma/ScopedPtr.h` uses `std::remove_pointer` without including
  `<type_traits>`; Emscripten's libc++ does not pull it in through `<utility>`)


## openxr

- Upstream: https://github.com/KhronosGroup/OpenXR-SDK
- Version: 1.1.63 (f2448a8797c85814aa892efc1ab8707900fbcc78, 2026)
- License: Apache 2.0

Files extracted from upstream source:

- `include/`
- `src/common/`
- `src/loader/`
- `src/*.{c,h}`
- `src/external/jsoncpp/include/`
- `src/external/jsoncpp/src/lib_json/`
- `src/external/jsoncpp/{AUTHORS,LICENSE}`
- `LICENSE` and `COPYING.adoc`

Exclude:

- `src/external/android-jni-wrappers` and `src/external/jnipp` (not used yet)
- Obsolete `src/xr_generated_dispatch_table.{c,h}`
- All CMake stuff: `cmake/`, `CMakeLists.txt` and `*.cmake`
- All Gradle stuff: `*gradle*`, `AndroidManifest.xml`
- All following files (and their `.license` files):
  `*.{def,expsym,in,json,map,pom,rc,txt}`
- All dotfiles

Additional:
- Update `openxrLoaderVersion` in `platform/android/java/app/config.gradle`

Patches:

- `0001-remove-try-catch.patch` ([GH-123123](https://github.com/godotengine/godot/pull/123123))


## pcre2

- Upstream: https://github.com/PCRE2Project/pcre2
- Version: 10.49 (6f9d7c1373262c541324a16a358785b33ef116cf, 2026)
- License: BSD-3-Clause WITH PCRE2-exception

Files extracted from upstream source:

- Files listed in the file `NON-AUTOTOOLS-BUILD` steps 1-4
- All `.h` files in `src/` apart from `pcre2posix.h`, `pcre2_printint_inc.h`, `pcre2test_inc.h`
- `src/pcre2_compile_cgroup.c`
- `src/pcre2_match_next.c`
- `src/pcre2_{jit_char,jit_match,jit_misc,jit_simd,ucptables}_inc.h`
- `deps/sljit/sljit_src`
- `AUTHORS.md` and `LICENCE.md`


## recastnavigation

- Upstream: https://github.com/recastnavigation/recastnavigation
- Version: 1.6.0 (6dc1667f580357e8a2154c28b7867bea7e8ad3a7, 2023)
- License: zlib

Files extracted from upstream source:

- `Recast/` folder without `CMakeLists.txt`
- `License.txt`


## re-spirv

- Upstream: https://github.com/renderbag/re-spirv
- Version: git (29a77fca357567d00aa37b8ffde19c19cfe477c4, 2026)
- License: MIT

Files extracted from upstream source:

- `re-spirv.cpp`
- `re-spirv.h`
- `LICENSE`

Patches:

- `0001-inlined-variables-without-own-variables.patch` (this fork: a crash when the entry point has no local variable)


## rvo2

For 2D in `rvo2_2d` folder

- Upstream: https://github.com/snape/RVO2
- Version: git (f7c5380235f6c9ac8d19cbf71fc94e2d4758b0a3, 2021)
- License: Apache 2.0

For 3D in `rvo2_3d` folder

- Upstream: https://github.com/snape/RVO2-3D
- Version: git (bfc048670a4e85066e86a1f923d8ea92e3add3b2, 2021)
- License: Apache 2.0

Files extracted from upstream source:

- All `.cpp` and `.h` files in the `src/` folder except for `Export.h` and `RVO.h`
- `LICENSE`

Important: Nearly all files have Godot-made changes and renames
to make the 2D and 3D rvo libraries compatible with each other
and solve conflicts and also enrich the feature set originally
proposed by these libraries and better integrate them with Godot.


## sadie_ii

- Upstream: https://www.york.ac.uk/sadie-project/database.html
- Version: SADIE II V2-2 (2024-06-18), https://zenodo.org/records/12092466 (DOI 10.5281/zenodo.12092466), subject D1
  (Neumann KU100 dummy head), `D1_48K_24bit_256tap_FIR_SOFA.sofa` from `D1_HRIR_SOFA.zip`
  (SHA-256 `9af7cb19531e52fb7ae8ec92621e6ab62b1d5fe584b3742be36699a0ddb0ccd4`)
- License: Apache 2.0

Notice that goes with every copy of the data (also in `COPYRIGHT.txt` and `NOTICE.txt`):

> SADIE Database Copyright 2018 The University of York
> This product includes data developed at The Audio Lab, University of York, UK (Cal Armstrong, Lewis Thresh, Gavin Kearney)
> as part of the SADIE Project.

**The data was modified.** `sadie_d1_hrtf.h` is not the measurement: `misc/scripts/build_hrtf_table.py` turned
the 8802 measured head-related impulse responses into minimum-phase filters with separate interaural delays, resampled
them onto a 412-direction grid, cut them to 128 taps, rescaled and quantised them to 16 bits. The script lists every
step and rebuilds the file from the downloaded SOFA file (`python3 misc/scripts/build_hrtf_table.py <file>.sofa`).

Files extracted from upstream source:

- Nothing is copied: `sadie_d1_hrtf.h` is generated from the SOFA file as above, `LICENSE.txt` is the Apache
  License 2.0 text from https://www.apache.org/licenses/LICENSE-2.0.txt and `NOTICE.txt` is the notice above
  (the download carries no separate `NOTICE` file; the SOFA file's own `License` attribute is the licence text above).


## sdl

- Upstream: https://github.com/libsdl-org/SDL
- Version: 3.4.20 (f00dc919ca35b9756316e86c4777392de442f9b2, 2026)
- License: Zlib
- Vendored: hidapi 0.14.0, license BSD-3-Clause

Files extracted from upstream source:

- See `thirdparty/sdl/update-sdl.sh`

Patches:

- `0001-remove-unnecessary-subsystems.patch` ([GH-106218](https://github.com/godotengine/godot/pull/106218))
- `0002-fix-libudev-dbus.patch` ([GH-108373](https://github.com/godotengine/godot/pull/108373))
- `0003-fix-cs-environ.patch` ([GH-109283](https://github.com/godotengine/godot/pull/109283))
- `0004-ios-accelerometer.patch` ([GH-120373](https://github.com/godotengine/godot/pull/120373))
- `0005-ios-link.patch` ([GH-123903](https://github.com/godotengine/godot/pull/123903))
- `0006-ios-iostream-no-prefpath.patch` ([GH-123899](https://github.com/godotengine/godot/pull/123899))
- `0007-fix-linux-getenv-unsafe.patch` ([GH-124017](https://github.com/godotengine/godot/pull/124017))


## smaa

- Upstream: https://github.com/iryoku/smaa
- Version: git (71c806a838bdd7d517df19192a20f0c61b3ca29d, 2013)
- License: MIT

Files extracted from upstream source:

- `LICENSE.txt`
- Textures generated using the Python scripts in the `Scripts` folder


## spirv-cross

- Upstream: https://github.com/KhronosGroup/SPIRV-Cross
- Version: vulkan-sdk-1.4.335.0 (fb0c1a307cca4b4a9d891837bf4c44d17fe2d324, 2025)
- License: Apache 2.0

Files extracted from upstream source:

- All `.cpp`, `.hpp` and `.h` files, minus `main.cpp`, `spirv.h*`, `spirv_cross_c.*`, `spirv_hlsl.*`, `spirv_cpp.*`
- `include/` folder
- `LICENSE` and `LICENSES/` folder, minus `CC-BY-4.0.txt`

Versions of this SDK do not have to match the `vulkan` section, as this SDK is required
to generate Metal source from Vulkan SPIR-V.


## spirv-cross-wgsl

- Upstream: https://github.com/Ludicon/spirv-cross-wgsl (branch `wgsl`: KhronosGroup/SPIRV-Cross plus a WGSL backend)
- Version: git (bad70810418b10064d9ea91e51c78935f112ba5c, 2026)
- License: Apache 2.0 (`spirv_wgsl.*`: Apache 2.0 OR MIT)

Separate from `spirv-cross` above (Metal's), compiled only into the WebGPU driver and `wgsl_convert_cli`, in the
namespace `spirv_cross_wgsl` (`SPIRV_CROSS_NAMESPACE_OVERRIDE`) so both can link into one macOS editor.
It is the only SPIR-V → WGSL converter since 2026-10-25, when it replaced Tint (`webgpu_notes/TASKS.md` §2.35,
§4.36). Its translation units are the only engine code built with `-fwasm-exceptions` (it throws on unsupported
shaders; `drivers/webgpu/spirv_cross_wrapper.cpp` catches).

Files extracted from upstream source:

- `spirv_cfg.*`, `spirv_cross.*`, `spirv_cross_parsed_ir.*`, `spirv_cross_util.*`, `spirv_glsl.*`, `spirv_parser.*`,
  `spirv_wgsl.*`, `spirv_common.hpp`, `spirv_cross_containers.hpp`, `spirv_cross_error_handling.hpp`
- `spirv.hpp`, `GLSL.std.450.h`, `NonSemanticShaderDebugInfo100.h` (this version needs a newer `spirv.hpp` than
  `thirdparty/spirv-headers` has)
- `include/` folder
- `LICENSE` and `LICENSES/` folder, minus `CC-BY-4.0.txt`

Patches (in `patches/`, never upstreamed):

- `0001-workgroup-uniform-load.patch` — a workgroup `OpControlBarrier`, an `OpLoad` of a scalar/vector workgroup
  variable and the same barrier again (the GLSL broadcast idiom) become `workgroupUniformLoad(&var)`, which is that
  exact sequence. A plain workgroup load is non-uniform to WGSL's analysis, so an early return on it before further
  barriers (FSR2's luminance pyramid, `SpdExitWorkgroup`) failed barrier uniformity. Tint, the converter before SPIRV-Cross, did the same.
- `0006-wgsl-16bit-norm-storage-formats.patch` — the 16-bit normalized storage image formats (`R16`, `R16Snorm`,
  `Rg16`, `Rg16Snorm`, `Rgba16`, `Rgba16Snorm` → `r16unorm` ... `rgba16snorm`); `CanvasSdfShaderRD` writes R16Snorm and
  failed to convert without it.
- `0015-uniform-compute-builtins-as-parameters.patch` — a compute shader's entry point takes each builtin as its own
  parameter (no input struct), and passes `workgroup_id` / `num_workgroups` to the inner entry point as parameters that
  shadow their `var<private>` copies. WGSL's uniformity analysis treats every `var<private>` read as non-uniform, so a
  barrier after an early return on the workgroup id (screen-space contact shadows) failed; Tint passed builtins as
  parameters and never hit it.
- `0019-no-for-statements.patch` — no WGSL `for` statement is ever emitted (`ControlFlowSyntax::support_for_loop`,
  false for WGSL): both `ForLoop` cases of `attempt_emit_loop_header()` fall back to the generic
  `loop { if (!c) { break; } ... }` form, the shape Tint always emitted. On the Razr 60 (Mali-G615, Chrome 155) a counted
  loop starting below zero, `for (var i = -3; i <= 3; i++)` in volumetric fog's filter pass, ran zero times and the fog
  lost its density (12.6 mean abs diff from native Vulkan; the same loop as `loop`/`while`, or counted from 0, renders
  correctly).


## spirv-headers

- Upstream: https://github.com/KhronosGroup/SPIRV-Headers
- Version: `spirv.h`/`spirv.hpp` at vulkan-sdk-1.4.335.0 (b824a462d4256d720bebb40e78b9eb8f78bbb305, 2025);
  `spirv.hpp11` updated separately to git (ad9184e76a66b1001c29db9b0a3e87f646c64de0, 2026) — a strict superset
  with newer SPIR-V enum/extension entries required by spirv-tools (Tint, which needed them too, is gone; whether
  `spirv.hpp11` can return to the pin has not been tried). Re-sync `spirv.hpp11` to the
  vulkan-sdk pin above once it carries an equivalent enum set.
- License: MIT

Files extracted from upstream source:

- `include/spirv/unified1` folder (broader than the `spirv.{h,hpp,hpp11}` trio upstream Godot extracts,
  to cover the additional debug-info/OpenCL/NonSemantic headers spirv-tools needs)
- `LICENSE`

Note: Additional headers beyond upstream's minimal extraction are required by the `spirv-tools` dependency
used for SPIR-V validation in the WebGPU rendering backend.


## spirv-reflect

- Upstream: https://github.com/KhronosGroup/SPIRV-Reflect
- Version: vulkan-sdk-1.4.335.0 (ef913b3ab3da1becca3cf46b15a10667c67bebe5, 2025)
- License: Apache 2.0

Version should be kept in sync with the one of the used Vulkan SDK (see `vulkan`
section).

Files extracted from upstream source:

- `spirv_reflect.h`, `spirv_reflect.c`
- `LICENSE`

Patches:

- `0001-zero-size-for-sc-sized-arrays.patch` ([GH-94985](https://github.com/godotengine/godot/pull/94985))
- `0002-spirv-headers.patch` ([GH-111452](https://github.com/godotengine/godot/pull/111452))
- `0003-findnode-id-lookup-table.patch` ([GH-121835](https://github.com/godotengine/godot/pull/121835))


## spirv-tools

- Upstream: https://github.com/KhronosGroup/SPIRV-Tools
- Version: git (3605cce5b11f6a085107fd400f1721cd2a59c49e, 2026)
- License: Apache 2.0

Files extracted from upstream source:

- `source/` folder
- `include/` folder
- `generated/` folder (pre-generated from upstream build)
- `LICENSE`

Required by the WebGPU backend's SPIR-V preprocessing passes (`drivers/webgpu/spirv_preprocess.cpp`,
`spirv_opt_passes.cpp`): input validation (`run_pipeline()` rejects malformed modules with SPIRV-Tools' validator),
and the optimizer-based passes such as `inline_opaque_functions` (`spvtools::Optimizer` +
`CreateInlineOpaquePass()`, first written to work around a Tint SPIR-V reader bug — `webgpu_notes/TASKS.md`
Task 8.2), `expand_binding_arrays` and `eliminate_local_single_block_vars`. Originally vendored for Tint's SPIR-V
reader, and its version was pinned by Dawn DEPS; since Tint was removed (2026-10-25) it has no Dawn tie.


## swappy-frame-pacing

- Upstream: https://android.googlesource.com/platform/frameworks/opt/gamesdk/ via https://github.com/godotengine/godot-swappy
- Version: git (1198bb06b041e2df5d42cc5cf18fac81fcefa03f, 2025)
- License: Apache 2.0

Files extracted from upstream source:

- `include/common/`
- `include/swappy/{swappy_common.h,swappyVk.h}`
- `LICENSE`



## thorvg

- Upstream: https://github.com/thorvg/thorvg
- Version: 1.1.3 (589bc4120f2097fb1b135e552c2ef39f6581612b, 2026)
- License: MIT

Files extracted from upstream source:

- See `thorvg/update-thorvg.sh` for extraction instructions.
  Set the version number and run the script.

Patches:

- `0001-let-delete-be-delete.patch` ([GH-116024](https://github.com/godotengine/godot/pull/116024))
- `0002-lottie-no-external-image-files.patch` (this fork: a Lottie animation never reads an image file by path, so a page cannot
  make one show a file outside its sandbox; embedded base64 images work. Define `THORVG_LOTTIE_EXTERNAL_ASSETS` to undo it.)
- `0003-lottie-glyph-children-checked.patch` (this fork: a text layer's glyph outline ("chars") that holds anything but groups of
  paths, a fill for one, crashed `LottieBuilder::textShape()` on an unchecked `static_cast`; such a child is skipped now.)
- `0004-lottie-no-external-font-files.patch` (this fork: a Lottie font list entry that names a font file by path no longer loads it from
  disk, so a page cannot make ThorVG open a file of its own choosing; the application supplies such a font through the asset resolver
  (`modules/svg/lottie_renderer.cpp`, a dotLottie's f/ folder). Embedded base64 fonts work. Define `THORVG_LOTTIE_EXTERNAL_ASSETS` to undo it.)
- `0005-lottie-merge-paths.patch` (this fork: Lottie merge paths (`mm`), which ThorVG skips as "not supported yet". The parser reads the
  mode, the builder collects the group's paths after the item as sub paths and hands them to `LottieAnimation::mergePaths()`'s function,
  which `modules/svg/lottie_renderer.cpp` implements with Clipper2.)
- `0006-lottie-parser-stays-in-step-and-keeps-one-string.patch` (this fork: `getInterpolatorPoint()` skipped no unknown key, so an easing key
  of a malformed file left its value unread, the parser fell out of step and read a second `nm` into a layer that had one, leaking the
  first name. It skips now, and each name, version, font and glyph string frees the one it replaces. Glyphs read before a file turned out
  malformed are freed too, and so is one that has no character code.)
- `0007-lottie-precomp-children-checked.patch` (this fork: a precomp layer that has no asset keeps its own `shapes`, and
  `LottieBuilder::updatePrecomp()` cast every child to a layer, reading past the end of a shape (heap-buffer-overflow) and updating a
  shape as a layer. A child that is not a layer is skipped now; a precomp whose `refId` names an image or audio asset is no longer read as a
  composition.)
- `0008-lottie-garbled-font-names.patch` (this fork: a font or a text document whose name a malformed file leaves out is a null pointer that
  `LottieBuilder::updateURLFont()`, `_attachFont()` and `LottieParser::postProcess()` passed to `strlen()` and `strcmp()` (a crash); a
  missing name matches nothing now, and text with no font name uses the fallback font. A font with no name no longer leaves its data
  unowned, a second `fPath` frees the first, and a text document's `f` and `t` keys free the string they replace.)
- `0009-lottie-mask-end-value-freed.patch` (this fork: the old keyframe form's end value (`e`) is read into the slot after the last frame, and
  when no frame follows (a file cut short, or one whose last keyframe has an `e`) nothing owned that path: `getPathSet()` frees it now.)
- `0010-lottie-slots-wait-for-the-loader.patch` (this fork: the loading task publishes the composition before it has applied the slot values
  the file carries, so a slot set from the main thread in between was overwritten by them for good, by chance: a dotLottie theme that did
  not show. `LottieLoader::gen()`, `apply()` and `del()` wait for the task now, unless the task itself calls them.)

`src/loaders/sfnt` (the TrueType reader, `tvgSfntLoader`, `tvgSfntReader`, `tvgTtfReader`, no OpenType) is copied from the upstream tag
as well, for text layers in a font held in the file; `update-thorvg.sh` copies it and `modules/svg/SCsub` builds it with the `lottie` option.

The Lottie loader (`src/loaders/lottie`, `inc/thorvg_lottie.h`, this fork) is extracted without `jerryscript`, so there is no
expression engine and `THORVG_LOTTIE_EXPRESSIONS_SUPPORT` stays undefined: a layer that uses an expression renders its
static value. `modules/svg` builds it unless `lottie=no`. After a ThorVG update re-apply the patches (the script does not).


## tinyexr

- Upstream: https://github.com/syoyo/tinyexr
- Version: 3.2.0 (6f470c9ab24bf3992bc512ce07e8ecb00d9bf105, 2026)
- License: BSD-3-Clause

Files extracted from upstream source:

- `exr_reader.hh`
- `streamreader.hh`
- `tinyexr.{cc,h}`
- `LICENSE`

Patches:

- `0001-external-zlib.patch` ([GH-55115](https://github.com/godotengine/godot/pull/55115))
- `0002-fix-multipart-header-stale-size.patch` ([GH-124638](https://github.com/godotengine/godot/pull/124638))


## ufbx

- Upstream: https://github.com/ufbx/ufbx
- Version: 0.23.1 (26a482ae66871d7de36eb722aa060bce95bce274, 2026)
- License: MIT

Files extracted from upstream source:

- `ufbx.{c,h}`
- `LICENSE`


## vhacd

- Upstream: https://github.com/kmammou/v-hacd
- Version: git (1a49edf29c69039df15286181f2f27e17ceb9aef, 2020)
- License: BSD-3-Clause

Files extracted from upstream source:

- From `src/VHACD_Lib/`: `inc`, `public` and `src`
- `LICENSE`

Patches:

- `0001-bullet-namespace.patch` ([GH-27929](https://github.com/godotengine/godot/pull/27929))
- `0002-fpermissive-fix.patch` ([GH-27929](https://github.com/godotengine/godot/pull/27929))
- `0003-fix-musl-build.patch` ([GH-34250](https://github.com/godotengine/godot/pull/34250))
- `0004-fix-msvc-arm-build.patch` ([GH-34331](https://github.com/godotengine/godot/pull/34331))
- `0005-gcc13-include-fix.patch` ([GH-61310](https://github.com/godotengine/godot/pull/61310), [GH-77949](https://github.com/godotengine/godot/pull/77949))


## volk

- Upstream: https://github.com/zeux/volk
- Version: vulkan-sdk-1.4.335.0 (4f3bcee79618a9abe79f4c717c50379197c77512, 2025)
- License: MIT

Version should be kept in sync with the one of the used Vulkan SDK (see `vulkan`
section).

Files extracted from upstream source:

- `volk.h`, `volk.c`
- `LICENSE.md`


## vulkan

- Upstream: https://github.com/KhronosGroup/Vulkan-Headers
- Version: vulkan-sdk-1.4.335.0 (2fa203425eb4af9dfc6b03f97ef72b0b5bcb8350, 2025)
- License: Apache 2.0

Unless there is a specific reason to package a more recent version, please stick
to tagged SDK releases. All Vulkan libraries and headers should be kept in sync so:

- Update Vulkan SDK components to the matching tag (see "vulkan")
- Update volk (see "volk")
- Update glslang (see "glslang")
- Update spirv-headers (see "spirv-headers")
- Update spirv-cross (see "spirv-cross")
- Update spirv-reflect (see "spirv-reflect")

Files extracted from upstream source:

- `include/`
- `LICENSE.md`

`vk_enum_string_helper.h` is taken from the matching `Vulkan-Utility-Libraries`
SDK release: https://github.com/KhronosGroup/Vulkan-Utility-Libraries/blob/main/include/vulkan/vk_enum_string_helper.h

`vk_mem_alloc.h` is taken from https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator
Version: 3.3.0 (1d8f600fd424278486eade7ed3e877c99f0846b1, 2025)
`vk_mem_alloc.cpp` is a Godot file and should be preserved on updates.

Patches:

- `0001-VKEnumStringHelper-godot-vulkan.patch` ([GH-97510](https://github.com/godotengine/godot/pull/97510))
- `0002-VMA-godot-vulkan.patch` ([GH-97510](https://github.com/godotengine/godot/pull/97510))
- `0003-VMA-add-vmaCalculateLazilyAllocatedBytes.patch` ([GH-99257](https://github.com/godotengine/godot/pull/99257))
- `0004-VMA-ignore-maxMemoryAllocationCount.patch` ([GH-125146](https://github.com/godotengine/godot/pull/125146))


## wayland

- Upstream: https://gitlab.freedesktop.org/wayland/wayland
- Version: 1.24.0 (736d12ac67c20c60dc406dc49bb06be878501f86, 2025)
- License: MIT

Files extracted from upstream source:

- `protocol/wayland.xml`
- `COPYING`


## wayland-protocols

- Upstream: https://gitlab.freedesktop.org/wayland/wayland-protocols
- Version: 1.47 (88223018d1b578d0d8869866da66d9608e05f928, 2025)
- License: MIT

Files extracted from upstream source:

- `stable/linux-dmabuf/README`
- `stable/linux-dmabuf/feedback.rst`
- `stable/linux-dmabuf/linux-dmabuf-v1.xml`
- `stable/tablet/README`
- `stable/tablet/tablet-v2.xml`
- `stable/viewporter/README`
- `stable/viewporter/viewporter.xml`
- `stable/xdg-shell/README`
- `stable/xdg-shell/xdg-shell.xml`
- `staging/color-management/README`
- `staging/color-management/color-management-v1.xml`
- `staging/commit-timing/README`
- `staging/commit-timing/commit-timing-v1.xml`
- `staging/cursor-shape/README`
- `staging/cursor-shape/cursor-shape-v1.xml`
- `staging/fifo/README`
- `staging/fifo/fifo-v1.xml`
- `staging/fractional-scale/README`
- `staging/fractional-scale/fractional-scale-v1.xml`
- `staging/linux-drm-syncobj/README`
- `staging/linux-drm-syncobj/linux-drm-syncobj-v1.xml`
- `staging/pointer-warp/README`
- `staging/pointer-warp/pointer-warp-v1.xml`
- `staging/tearing-control/README`
- `staging/tearing-control/tearing-control-v1.xml`
- `staging/xdg-activation/README`
- `staging/xdg-activation/xdg-activation-v1.xml`
- `staging/xdg-system-bell/README`
- `staging/xdg-system-bell/xdg-system-bell-v1.xml`
- `staging/xdg-toplevel-icon/README`
- `staging/xdg-toplevel-icon/xdg-toplevel-icon-v1.xml`
- `unstable/idle-inhibit/README`
- `unstable/idle-inhibit/idle-inhibit-unstable-v1.xml`
- `unstable/linux-explicit-synchronization/README`
- `unstable/linux-explicit-synchronization/linux-explicit-synchronization-unstable-v1.xml`
- `unstable/pointer-constraints/README`
- `unstable/pointer-constraints/pointer-constraints-unstable-v1.xml`
- `unstable/pointer-gestures/README`
- `unstable/pointer-gestures/pointer-gestures-unstable-v1.xml`
- `unstable/primary-selection/README`
- `unstable/primary-selection/primary-selection-unstable-v1.xml`
- `unstable/relative-pointer/README`
- `unstable/relative-pointer/relative-pointer-unstable-v1.xml`
- `unstable/text-input/README`
- `unstable/text-input/text-input-unstable-v3.xml`
- `unstable/xdg-decoration/README`
- `unstable/xdg-decoration/xdg-decoration-unstable-v1.xml`
- `unstable/xdg-foreign/README`
- `unstable/xdg-foreign/xdg-foreign-unstable-v1.xml`
- `unstable/xdg-foreign/xdg-foreign-unstable-v2.xml`
- `COPYING`

The following files are extracted from thirdparty sources:

- `mesa/wayland-drm.xml`: https://gitlab.freedesktop.org/mesa/mesa/-/blob/mesa-25.3.0/src/egl/wayland/wayland-drm/wayland-drm.xml


## wslay

- Upstream: https://github.com/tatsuhiro-t/wslay
- Version: git (0e7d106ff89ad6638090fd811a9b2e4c5dda8d40, 2022)
- License: MIT

Files extracted from upstream source:

- Run `cmake .` to generate `config.h` and `wslayver.h`
  Contents might need tweaking for Godot, review diff
- All `.c` and `.h` files from `lib/`
- `lib/includes/wslay/wslay.h` as `wslay/wslay.h`
- `COPYING`

Patches:

- `0001-msvc-build-fix.patch` ([GH-30263](https://github.com/godotengine/godot/pull/30263))


## xatlas

- Upstream: https://github.com/jpcy/xatlas
- Version: git (f700c7790aaa030e794b52ba7791a05c085faf0c, 2022)
- License: MIT

Files extracted from upstream source:

- `source/xatlas/xatlas.{cpp,h}`
- `LICENSE`

Patches:

- `0001-missing-stdlib-include.patch` ([GH-126238](https://github.com/godotengine/godot/pull/126238))


## zlib

- Upstream: https://github.com/madler/zlib
- Version: 1.3.2 (da607da739fa6047df13e66a2af6b8bec7c2a498, 2026)
- License: zlib

Files extracted from upstream source:

- All `.c` and `.h` files, except `gz*.c` and `infback.c`
- `LICENSE`


## zstd

- Upstream: https://github.com/facebook/zstd
- Version: 1.5.7 (f8745da6ff1ad1e7bab384bd1f9d742439278e99, 2025)
- License: BSD-3-Clause

Files extracted from upstream source:

- `lib/{common/,compress/,decompress/,zstd.h,zstd_errors.h}`
- `LICENSE`
