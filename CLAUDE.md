# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

This is [Godot WebGPU](https://github.com/Shane-Gadsby/godotwebgpu) (started as [dwalter/godotwebgpu](https://github.com/dwalter/godotwebgpu)): a fork of Godot Engine that adds a WebGPU rendering driver (`drivers/webgpu/`) as a browser export target, implementing the same `RenderingDeviceDriver` / `RenderingContextDriver` / `RenderingShaderContainerFormat` interfaces as the built-in Vulkan, Metal, and D3D12 backends. It targets the **Forward+ (Clustered)** renderer via Emscripten + the `emdawnwebgpu` port (Dawn). Note that `RendererCompositorRD::initialize()` silently falls back to Forward Mobile when the device reports fewer than 48 textures per shader stage, which on WebGPU is the adapter's `maxSampledTexturesPerShaderStage`, so a **software adapter (swiftshader, e.g. a `CI=1` test run) runs Forward Mobile, not Forward+**. `platform/web/js/engine/engine.js` requests that limit at the adapter's own max so real hardware takes the Forward+ branch. This distinction matters whenever a result depends on the scene renderer; see `webgpu_notes/TASKS.md` §1 and §3 trap 1 for the wrong conclusions this has already caused. See `README.md` for the project pitch/demos and `GODOT_README.md` for the original upstream Godot README.

`origin` is `Shane-Gadsby/godotwebgpu` (this fork, where its releases are published); `upstream` is `godotengine/godot`. Base branch for this fork's own work is `webgpu-4.7.2`, now superseded by `webgpu-4.8` (the 4.8 port, `webgpu_notes/TASKS.md` §4.17); `sync/*` branches track merges of newer upstream Godot releases (see §4.3 for the 4.7.2 sync and §4.17 for 4.8).

This fork's history was detached from upstream's by a past rewrite and has since been **repaired** (`webgpu_notes/TASKS.md` §4.18): `webgpu-4.8`, `webgpu-4.7.2` and `main` are grafted back onto upstream's real lineage, so `git merge-base` against `godotengine/godot` is correct and an upstream sync replays the ~2,800 commits it should rather than ~85,000. Nothing special is needed any more: merge upstream normally. Before a sync, run `misc/scripts/upstream_sync_report.py` and follow the playbook in `webgpu_notes/TASKS.md` §3 trap 114. The pre-repair tips are kept on `origin` as `backup/pre-lineage-repair/*`, alongside the `backup/pre-claude-author-strip*` branches that made the repair possible; **do not delete either set.**

## Keep the docs current (standing rule)

A change a user could notice (feature, setting, default, API, export option, build flag, command line argument, removal) is not
done until the docs that describe it say so. Update them as part of the same piece of work, and put this in every worker brief:

- **Class XML** (`doc/classes`, `modules/*/doc_classes`): in the same commit; every new entry gets a description.
- **The documentation site** (`../godotwebgpu-docs`): the manual page it belongs to, plus the migration and differences pages when
  it differs from official Godot. Commit there locally (never push: its remote is upstream's), then run
  `./godot-webgpu-site.sh all` there once the class XML is committed, which rebuilds and publishes the site.
- **The wiki** (`../godotwebgpu.wiki`): Braced GDScript, Box3D, engine additions, HTML and CSS UI.
- **The HTML UI agent guide** (`modules/html_ui/docs/HTML-UI-Agent-Guide.md`): any `modules/html_ui` change, in the same commit.

Details of each are under "HTML + CSS UI" and "Where to look first".

## Build Commands

Two build targets matter here: the **native editor** (fast, no Emscripten needed: use this to validate that changes to shared engine code compile, since it exercises everything except the actual WebGPU driver) and the **web WebGPU template** (the real target, requires Emscripten).

```bash
# ccache for any scons run by hand (the build scripts do it themselves); again after emsdk_env.sh. Never set CCACHE_DIR:
source misc/scripts/ccache_env.sh

# Native editor: fast iteration, validates shared RenderingDevice/servers code:
scons platform=linuxbsd target=editor dev_build=yes -j$(nproc)   # Linux
scons platform=macos target=editor dev_build=yes -j$(nproc)      # macOS

# Web WebGPU export template: the real target, requires Emscripten 4.0.10+ with emdawnwebgpu (this fork pins 6.0.12):
source ~/emsdk/emsdk_env.sh && source misc/scripts/ccache_env.sh
scons platform=web target=template_release dlink_enabled=yes webgpu=yes opengl3=no threads=no -j$(nproc)
```

**On the pinned Emscripten 6.0.12, `dlink_enabled=yes` needs no toolchain patch.** `0002` was fixed upstream and deleted; `0001`, for an `ASM_CONSTS` initialisation race in Emscripten's dylink+pthread glue, is retired but **kept** in `misc/emsdk_patches/` with `fixed_upstream_in` set, so the tooling skips it. Unpatched 6.0.9 never boots a threads+GDExtension export and unpatched 6.0.12 always does, for a reason not yet known (`webgpu_notes/TASKS.md` §4.112), and `detect.py` refuses dlink+threads below 6.0.12. Should that crash return after an Emscripten bump (WebRTC's `threads_dlink` variant in `local_ci.sh` is the alarm; GitHub CI does not run it), delete that one line: every build helper (`build.sh`, `build-linux.sh`, `build-macos.sh`, `build-windows.ps1`) and both web CI workflows already run `./misc/emsdk_patches/apply.sh --apply`, right after setting up Emscripten. `misc/emsdk_patches/README.md` has the steps. The toolchain's JS glue is hashed into the link's dependencies (`get_toolchain_js_fingerprint()` in `platform/web/detect.py`, consumed in `platform/web/SCsub`), so applying or reverting a patch relinks on its own: no need to delete the target `.js`/`.wasm`/`.zip` by hand. That hash reads `misc/emsdk_patches/emsdk_patch.py`'s own table, so a newly added patch is covered without touching `detect.py`. Before the fingerprint existed, scons did not relink and a stale `bin/godot*.js` silently survived, which is how the `ASM_CONSTS` crash reappeared in the *debug* template hours after the patch had fixed the release one. Threaded builds also need the page served with COOP/COEP cross-origin-isolation headers. A thread-enabled export (`variant/thread_support`) can render on its own pthread (own WebGPU device, canvas as an OffscreenCanvas (`webgpu_notes/TASKS.md` §2.5)) through the `variant/separate_render_thread` export option, which passes `--render-thread separate`. It is **off by default** because it needs thread support's COOP/COEP headers; on a CPU-bound scene it is faster than Safe (§2.91). Off, the project setting `rendering/driver/threads/thread_model` decides as on other platforms. `threads=no` templates and the Safe model are unaffected.

**WebGL 2 templates.** The Web preset's `variant/renderer` (WebGPU, WebGL 2 (Compatibility), WebGPU with WebGL 2 fallback;
`platform/web/export/web_renderer.h`, `webgpu_notes/TASKS.md` §4.133) needs a second template family built from this tree:
`scons platform=web target=template_release webgpu=no opengl3=yes threads=no` (the `.webgl` suffix on `bin/`'s names keeps it
beside the WebGPU variant's, installed as `web_webgl[_dlink][_nothreads]_{debug,release}.zip`). The build scripts build it after
each WebGPU pair (`build-linux.sh --skip-webgl` / `--web-renderers`, `build.sh` and `build-macos.sh --skip-webgl`,
`build-windows.ps1 -SkipWebGL`). A fallback export carries both engines and one pck; the shell picks at load
(`Engine.chooseRenderer()` in `platform/web/js/engine/engine.js`) and the WebGL half runs with `--rendering-method
gl_compatibility --rendering-driver opengl3`. Check engine JS changes with Closure (`use_closure_compiler=yes`, trap 138). What each fork module adds to a web template (html_ui 1.7 MB gzipped, raycast 0.26, Box3D 0.25, MetaHuman 0.22) and how to build without it: `webgpu_notes/TASKS.md` §4.149.

`webgpu=yes` is a SConstruct option (`SConstruct:201`) that only takes effect combined with `platform=web`: `drivers/webgpu/` isn't compiled into non-web builds at all, so a native build never touches WebGPU driver code.

`bin/wgsl_convert_cli` (the standalone host tool that does build-time SPIR-V→WGSL precompilation (our passes + SPIRV-Cross's WGSL backend)) is a **separate native build**, independent of Emscripten and of the two builds above:

```bash
./drivers/webgpu/wgsl_cli/build.sh           # incremental
./drivers/webgpu/wgsl_cli/build.sh --clean   # full rebuild
```

On Windows, run it from Git Bash with LLVM's `clang++` (auto-detected, or set `CXX`); it produces `bin/wgsl_convert_cli.exe`. Objects go in a per-OS `.build/<os>/` directory, so a checkout shared with WSL doesn't mix ELF and COFF objects. A native editor built with `webgpu=yes` (`WEBGPU_SHADER_BAKER_ENABLED`: export-time WGSL baking) runs `wgsl_convert_cli` from its own executable's directory, so the CI editor artifacts ship it next to the editor (inside `Contents/MacOS` for the macOS `.app`).

Rebuild it directly (rather than through scons) when iterating on `drivers/webgpu/spirv_preprocess.cpp`, `spirv_cross_wrapper.cpp`, or anything under `thirdparty/spirv-cross-wgsl`/`thirdparty/spirv-tools`: it's much faster than a full web build and is what `webgpu_tests/shader_corpus` and `drivers/webgpu/wgsl_precompile.py` (the build-time precompiler, invoked automatically by `scons ... webgpu=yes`) both drive. The precompiled table `drivers/webgpu/wgsl_precompiled.gen.h` is dependency-tracked: `drivers/webgpu/SCsub` fingerprints the vendored SPIRV-Cross/SPIRV-Tools/`wgsl_cli` sources, `bin/wgsl_convert_cli` and glslang's version, so a web build re-bakes on its own after any of them change and skips the bake otherwise (`webgpu_notes/TASKS.md` §4.22).

The **export-time** bake (`ShaderBakerExportPlugin` with the WebGPU platform, `webgpu_notes/TASKS.md` §4.23) runs `wgsl_convert_cli --batch` over all stages at once, in parallel chunks spawned with `posix_spawn`, not one serialised subprocess per stage, which used to be 24 of a 27 s export. Converted WGSL is cached by SPIR-V hash under the tool's own hash at `~/.cache/godot/webgpu_wgsl_bake/` (survives engine rebuilds, invalidated by a converter rebuild; `WEBGPU_BAKE_CACHE=0` / `WEBGPU_BAKE_CACHE_DIR` / `WEBGPU_BAKE_JOBS`), so a warm export is ~4 s against ~8 s cold. Baked shaders are keyed on their source and `GODOT_SHADER_TOOLCHAIN_ID`, a build-time hash of the files listed in `servers/rendering/shader_toolchain.py` (glslang, ShaderRD, the shader containers, the WGSL converter, the baker), **not the commit**: templates from another commit load an editor's bake unless one of those files changed between them, and the web export check (`get_template_bake_match()`) compares that id. A new file that shapes what a bake produces must be added to that list (`webgpu_notes/TASKS.md` §4.117, §3 trap 118). Web presets ship the baked cache as `<name>.shaders.pck` (`shader_baker/separate_pack`), which the shell preloads and the engine mounts beside the main pack; **a template built before that change silently loads no shaders at all**, so rebuild the templates with the editor. `shader_baker/variant_pruning` (Automatic by default) leaves out shader groups the target can never select and moves the ones nothing in the project was found to use (Forward+'s advanced group, unless the project uses TAA, FSR 2, LightmapGI, VoxelGI, SDFGI, SSS or a motion-vector compositor effect) into `<name>.shaders_extra.bin`, which the shell fetches as the engine starts and `ShaderRD` reads on a cache miss (`webgpu_notes/TASKS.md` §2.27). With both VRAM compression families exported, `vram_texture_compression/separate_packs` puts each in its own `<name>.textures_*.pck` and the shell fetches only the one the device samples (§2.18). Stale `.godot/exported/<hash>` directories (7 days) and shader-cache group directories from other engine builds are pruned automatically. While a WebGPU bake runs, `RenderingDevice::has_feature()` answers as the target only inside the baker's own callbacks (`RD::ShaderBakeFeatureOverrideScope`, per thread); the editor's own frames in between keep its device's answers (§3 trap 73). A shader whose variants depend on a capability must make them **groups with bake requirements** (fog.cpp, fsr2.cpp) or refresh their text in `ShaderRD::add_general_defines_refresh_callback()` (fsr.cpp), never build a `has_feature()`-dependent variant list once at construction: the baker then bakes the editor's flavour under a cache key the target never asks for.

`misc/scripts/install_accesskit.py` (run by every build helper unless `--skip-install`) downloads AccessKit only when `bin/build_deps/accesskit/version` does not name the version it pins; `--force` reinstalls (§4.32).

**NVIDIA DLSS** (native Linux Vulkan, Forward+) is `dlss=yes`, off by default and never part of a web build or a release: NVIDIA's licence forbids the fork shipping its SDK. `python misc/scripts/install_dlss.py --accept-nvidia-license` fetches it into `bin/build_deps/dlss`, and `build-linux.sh` then builds the editor with it (`--no-dlss` opts out). The engine side (`Viewport.SCALING_3D_MODE_DLSS`, `dlss_quality`, `RenderingServer.is_dlss_supported()`) exists without it and falls back to FSR 2; the NGX code is `drivers/vulkan/dlss_vulkan.*` behind `DLSS_ENABLED`. Reasoning, measurements and the Ray Reconstruction and Frame Generation plans: `webgpu_notes/TASKS.md` §2.70.

**AMD FSR 3** (the FidelityFX SDK 1.1.4 upscaler, MIT) is `Viewport.SCALING_3D_MODE_FSR3` with `fsr3_quality` and `RenderingServer.is_fsr3_supported()`, and unlike DLSS it is vendored (`thirdparty/amd-fsr3`) and in every native build and release (a web build compiles `fsr3/fsr3_web_stub.cpp` in place of the SDK, which saves 0.64 MB gzipped: `webgpu_notes/TASKS.md` §4.149); it runs on any native Forward+ device with 32 bit image atomics and falls back to FSR 2 elsewhere (WebGPU, XR). The SDK's host code runs on a `RenderingDevice` backend in `servers/rendering/renderer_rd/effects/fsr3/fsr3.cpp`, and only that file may include the SDK's headers (they redefine FSR 2's types: a container of one is the same template instantiation as the other's, and the linker merges them). Intel XeSS has no Linux library and is not built. **FSR 3 frame generation** (the same SDK's frame interpolation and optical flow, vendored beside it) is `Viewport.fsr3_frame_generation` (2x), `RenderingServer.is_fsr3_frame_generation_supported()` and `get_fsr3_frame_generation_statistics()`; it works with any 3D scaling mode on Vulkan Forward+ and presents through DLSS frame generation's presenter, now `drivers/vulkan/frame_presenter_vulkan.*` (built with Vulkan whatever `dlss=` says). `webgpu_notes/TASKS.md` §2.87.

`./build-linux.sh` is the full local build: editor, then the **no-threads, no-dlink web pair** (debug + release), installed into `builds/<version>/templates/` at once with a "Ready to export" line (also in the timing table), then the Linux templates and the other six web variants, one SCons run after another in this tree, so every template's baked WGSL matches the editor's baker. Every template of every platform goes into that one `builds/<version>/templates/` folder. The fork's version is upstream's with `.webgpu` after the status (`4.8.stable.webgpu`: `version_fork.py`, which every build script and workflow asks for the version), so its editors look for templates in `export_templates/4.8.stable.webgpu`, never official Godot's `4.8.stable`; like `.mono`, it is in the version string only, not in binary names. On this PC (`/mnt/109313D2109313D2/applications` present, no `BUILDS_DIR`) `build-linux.sh` first makes `~/.local/share/godot/export_templates/<version>` a symlink to `builds/<version>/templates/`, so each template can be exported with as soon as it lands; `--no-template-link` or `LINK_EDITOR_TEMPLATES=no` skips it, and a non-empty real folder there is left alone with a warning. `build.sh`, `build-macos.sh` and `build-windows.ps1` build that pair first too, then their `dlink_enabled=yes threads=no` pair (§2.50). `--help` lists the flags: `--skip-install`, `--skip-web`, `--skip-native-templates`, `--skip-wgsl-cli` (`--skip-tint-cli` still accepted), `--force-shader-rebake`, `--linker`, `--jobs`, `--web-targets`/`--web-threads`/`--web-dlink` to narrow the matrix while iterating (a narrowed run cannot guarantee the editor/template match), `--no-ccache`, `--no-web-raycast` (web templates without Embree, so no occlusion culling; it is in them by default, §2.45), `--no-gdscript-braces` (a standard editor and templates, `gdscript_braces=no`; every build in the run gets the same value, so an editor never exports `.gdb` scripts for templates that cannot load them) `--skip-editor-plugins`, and `--plugins-only` (just the plugins: no prerequisites and no SCons, so it is safe while another build runs). `EDITORS_DIR` / `TPZ_COPY_DIR` override the two installs outside the tree (`godot-editors/editors`, `godot-editors/templates`; a missing folder is skipped), so a test run from a worker's worktree does not replace the user's editor. A run that gets to the end installs the editor as this machine's app last: `APP_DIR` (default `/mnt/109313D2109313D2/applications/godot-webgpu`, skipped when its parent is missing) gets `godot-webgpu`, `wgsl_convert_cli` and the icon, replacing the previous run's, and `~/.local/share/applications/godot-webgpu.desktop` points at it (`StartupWMClass=Godot`, the X11 class of the editor's windows). Unless skipped, it ends by building the braced GDScript Rider plugin and VS Code `.vsix` from `../godot-gdb-rider` and `../godot-gdb-vscode` into `builds/<version>/editor_plugins/` (a failure there only warns; Gradle gets a JDK 21 found by the script, not whatever `JAVA_HOME` says). **Every release template, native and web, is built with LTO** (`production=yes`, plus `lto=full` on MSVC and `lto=thin` on macOS, iOS, visionOS and Android, which `production=yes` leaves off; in the four build helpers and every workflow that builds one, and `--no-lto` skips it while iterating); debug templates and the editor are not, and the cost is a link of minutes (board task 529). **ccache is on by default** (§4.26, §4.143; one cache for every build, set up by `misc/scripts/ccache_env.sh` and configured only in `~/.config/ccache/ccache.conf`, on this PC in `/mnt/109313D2109313D2/temp/ccache`): SCons signs every object with the resolved compiler path, so only the first run after that default changed recompiles every variant. `--no-ccache` leaves the ccache symlink directory on `PATH` and sets `CCACHE_DISABLE=1` rather than removing it, so the signed path never changes and opting out (or back in) is free. Use `ccache -C` to discard the cache itself. It prints a per-step timing table at the end. **Never start a `scons` run (not even a no-op read or a timing probe) while another is running in this tree** (`pgrep -ax scons` first): the runs share `.sconsign5.dblite`, so an overlap can lose a run's recorded signatures. The worse half of this is fixed: each variant now writes its own copy of the option-dependent generated sources (`modules/modules_enabled.gen.h` and five others) under `gen/<variant>/`, prepended to `CPPPATH`, so no build can compile against another's copy and look up to date forever (`webgpu_notes/TASKS.md` §4.25, §3 trap 24). A generated source must therefore spell its own includes from the project root, not relative to where it used to live.

## Testing

**Standing rule: test only what must be tested, run the full suites once at the end.** While work is being built (and
above all in a large build-out with several workers), each change runs only the tests it adds and the existing tests and
fixtures its change can affect, and proves once that each new test can fail. No full suite, full parity run, full matrix
or extra `werror`/`dev_mode` build per change or per merge; benchmarks likewise run only the rows a change can move. After
everything is merged: one `werror` build, the full suites and the full benchmarks, then rerun only what failed. Put this
in every worker brief from the start.

See `webgpu_tests/README.md` for full detail. In order of speed/cost:

```bash
# Shader corpus: fastest, no engine build needed, just wgsl_convert_cli:
cd webgpu_tests/shader_corpus && ./compile_fixtures.sh && node run_tests.mjs

# Driver unit tests (JS, standalone):
cd webgpu_tests/driver_unit_tests && node run_tests.mjs

# SPIR-V preprocessing pass tests (run_pipeline()'s passes, standalone):
cd webgpu_tests/preprocessing_tests && node run_tests.mjs

# Every engine variant through the converter: interfaces and the driver's WGSL text-scan facts against the stored
# references, WGSL compiled in Chrome (BROWSER=firefox node validate_wgsl.mjs <dirs> asks naga instead). Also in
# local_ci.sh --quick (which accepts any real adapter). Run directly off the 4080, its adapter check refuses unless
# WGSL_VALIDATE_ADAPTER=any (or <vendor>/<arch>); the fallback adapter is never accepted:
webgpu_tests/converter_smoke/run.sh <scratch_dir>
webgpu_tests/wgsl_text_scan/run_tests.sh <smoke run dir>      # the text scans alone; VALIDATE=1 compiles the rewritten text

# Resource lifecycle / screenshot comparison (standalone, need Playwright):
cd webgpu_tests/resource_lifecycle && node run_tests.mjs
cd webgpu_tests/screenshot_comparison && node screenshot_tests.mjs

# Web audio parity: the Sample-playback driver rendered offline against native AudioServer behavior (no build),
# then native vs web end to end (needs the editor + web templates):
cd webgpu_tests/web_audio && node run_tests.mjs && ./export.sh && node run_e2e.mjs

# Every readback form (sync, async, awaitable; textures, buffers, mesh arrays) natively and on the web, plus the
# debug-only "no data yet" warnings (export.sh debug|release first for the web half):
webgpu_tests/async_readback/run_native.sh && cd webgpu_tests/async_readback && node run_web.mjs --browser chrome

# The Web export's renderer option (WebGPU, WebGL 2, fallback) end to end: exports a fixture in each mode from this tree's
# editor and templates and runs them in real-GPU Chrome on Xvfb (WebGPU unavailable via navigator.gpu deleted, a null adapter,
# a failing device, a software adapter, forced either way); --browser firefox too; the doctest is --test-case="*WebExport*"
# (TASKS.md 4.133, ~10 min with the shader bake):
OUT=<scratch folder> webgpu_tests/web_renderer_modes/run.sh [--skip-export] [--only <scenario ids>]

# Editor drag-and-drop onto every list (arrays, dictionaries, property arrays, Project Settings lists, bus effects):
# real drags in a windowed editor under Xvfb (headless gives the editor a 2x2 viewport), see tests/editor_drop/README.md:
tests/editor_drop/run.sh

# GDScript formatter's rider preset (the default) against Rider's own recorded Reformat Code output, 180 files plus a list of
# known differences (MUTATE=1 proves it fails; record.sh re-records through the Rider plugin's test sandbox, TASKS.md trap 141):
webgpu_tests/gdscript_rider_format/run.sh

# The HTML/CSS language server (--html-language-server) over stdio by a scripted LSP client: every method, bad input, the
# lifecycle, a burst of changes, 3,000-line timing; headless, ~30 s:
webgpu_tests/html_language_server/run.sh bin/godot.linuxbsd.editor.x86_64

# The HTML UI main screen's live preview and picking both ways in a windowed editor under Xvfb (clicks, caret, typing into the
# source and a style sheet, the layout with the Styles pane open; SHOTS=/VIDEO= for looks):
tests/html_ui_live_preview/run.sh

# More of the UI main screen in a windowed editor under Xvfb, each on a scratch copy (OUT=<folder> screenshots, VIDEO=<file> a clip):
# go to declaration, find usages and rename by keys and clicks; the status bar's problem counts and list; the Styles and
# Computed panes; the visual page designer by real mouse drags (group resize, arrow keys, Alt-copy); inspector rows linked to
# style sheet variables; stylesheet colours in the colour picker and the Styles pane:
tests/html_name_navigation/run.sh && tests/html_error_list/run.sh && tests/html_pane_looks/run.sh && tests/html_ui_designer/run.sh
tests/stylesheet_links/run.sh && tests/stylesheet_colors/run.sh

# The HTML and CSS formatter (Reformat Code, --html-format) against Rider's own recorded output, by group of settings and line
# ranges (record.sh re-records through the Rider plugin ../godot-html-rider):
webgpu_tests/html_rider_format/run.sh

# A page a script changes every frame looks like the same page made in its last state, pixel for pixel, on Vulkan Forward+ and OpenGL
# (windowed under Xvfb, ~1 min; after any change to html_ui's painter, incremental layout or inline styles):
modules/html_ui/tests/live_pixels/run.sh

# Filtered elements drawn in canvas group runs (hoisted past the items between them) give the same pixels as one group each,
# in fewer passes (Vulkan under Xvfb; MUTATE=1 proves the picture check, GODOT_NO_CANVAS_GROUP_HOIST=1 the pass count):
modules/html_ui/tests/filter_group_run/run.sh

# HtmlView3D natively and in real-GPU Chrome: panels near and far (the mip chain), curved and lit, one behind the camera that
# must not draw, a click through the window's input; console errors fail it (~1 min; SHOTS=<dir>, BROWSER=firefox):
webgpu_tests/html_view_3d/run.sh

# HtmlPointer3D with OpenXR actions and a hand-tracking pinch against Monado's simulated devices, no headset (build_monado.sh once into
# applications/monado; Vulkan under Xvfb, ~30 s; --mutants cuts each wire and expects the check to fail; TASKS.md 4.151):
webgpu_tests/html_pointer_3d_xr/run.sh

# Node2D width, height, the align button and anchor presets (TASKS.md 4.135): real clicks and a handle drag in a windowed editor under Xvfb
# (SHOTS=<dir> screenshots, ~20 s); the rules are in the [Node2D] unit tests:
tests/node_2d_layout/run.sh

# Scene dock: a click on an unlocked row's empty lock slot locks it, and dragging a visibility, lock or group icon over
# other rows gives them all the new state in one undo action (windowed editor under Xvfb, ~20 s; SHOTS=<dir>):
tests/scene_tree_toggle_drag/run.sh

# Editor default folders (editor/default_folders/*): drives the create/save dialogs and their check boxes under Xvfb:
tests/default_folders/run.sh

# The editor's global class list against saves outside it (.gdb class names at startup, a save caught half done by a scan,
# a safe write's rename gap, a class renamed in an unloaded script); headless, ~15 s (TASKS.md 4.141):
tests/editor_class_cache/run.sh


# 2D lighting (webgpu_site/LIGHTING_2D_DESIGN.md, TASKS.md 2.93, board task 538): 21 runs of point lights, shadows, normal maps, blend modes,
# a directional light, more lights than an item can draw and the Lighten blend, compared pixel for pixel with refs/<renderer> (made by an engine
# without the 2D lighting work for every run of an existing scene, so they prove old scenes render the same), with each other and with the lights-
# dropped count; natively on Forward+, Mobile and Compatibility under Xvfb (~1 min; MUTATE=1 proves each check can fail; RECORD=1 re-records), then
# as a web export in real-GPU Chrome against the Forward+ references (~2 min). bench/ is the cost bench (run it on the media server, TASKS.md 2.93):
webgpu_tests/lighting_2d/run_native.sh bin/godot.linuxbsd.editor.x86_64 && webgpu_tests/lighting_2d/run_web.sh
bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*CanvasLighting2D*"

# Atmosphere phase 2 (webgpu_notes/TASKS.md 2.77): the sun's disc and its setting, shadowed shafts, a moon, stars, the atmosphere
# without a Sky, absorption presets and the time of day helper, as checks on windowed Vulkan renders under Xvfb (~5 min);
# bench.sh is the frame time A/B (quarter size window, trap 126):
webgpu_tests/atmosphere_phase2/run.sh bin/godot.linuxbsd.editor.x86_64

# FSR 3 frame generation (webgpu_notes/TASKS.md 2.87, board task 142), native Vulkan Forward+ on the real GPU, inside a private headless
# GNOME Shell (Xvfb cannot present a swap chain): the generated frames against a 120 Hz truth run and the repeat control, 2x
# presenting, the evenness of the presented intervals; `selftest` proves the checks can fail, `bench` is the interleaved A/B
# (GODOT_FSR3_FG_PACING=legacy, GODOT_FSR3_FG_ASYNC=1). Hold the GPU lock; about 5 minutes:
webgpu_tests/fsr3_frame_generation/run.sh bin/godot.linuxbsd.editor.x86_64 check

# Auto exposure must not amplify the ProceduralSky's debanding noise into a grey hatched field (webgpu_notes/TASKS.md 4.134, board
# task 226): native Forward+ windowed under Xvfb, black sky + bright moon + glow/lens flare/starburst, a dim sky, controls (~25 s):
webgpu_tests/auto_exposure_sky_noise/run.sh bin/godot.linuxbsd.editor.x86_64

# Input.set_custom_mouse_cursor with every kind of texture on the web (an ImageTexture, an imported texture's image, an AtlasTexture, a
# VRAM-compressed import, a shape set twice or cleared before the read-back arrives): exports a fixture, loads it in real-GPU Chrome
# under Xvfb and checks each shape's cursor pixels and hotspot and that the console has no error (~40 s, board task 515):
webgpu_tests/web_custom_cursor/run.sh

# Shader-bake isolation: an interactive Web export from a windowed editor (Xvfb, Vulkan) with FSR 2 + TAA in its 3D
# viewport; fails on a "Mismatch uniform type" in the editor's log or an FSR 2 pass baked in the editor's flavor (~1 min):
webgpu_tests/bake_isolation/run.sh

# Shader bake key: bakes the Forward+ fixture and fails if a baked-shader cache key holds other bytes than in
# reference.txt, i.e. servers/rendering/shader_toolchain.py misses an input; exit 3 after a toolchain change means
# refresh it (WRITE_REFERENCE=1) in that commit (~1 min, editor built from this tree):
webgpu_tests/bake_key/run.sh

# NaN containment: one NaN pixel through every bokeh DOF mode, glow, SSR and auto exposure, natively on Forward+ and
# Mobile (needs a display or xvfb-run; ONLY=dof,glow,ssr,exposure narrows it); the matrix's *_nan arms are the web side:
webgpu_tests/dof_nan/run.sh

# The project manager's update check against this fork's GitHub releases (an engine unit test: needs an editor
# built with tests=yes, which dev_mode=yes implies):
bin/godot.linuxbsd.editor.dev.x86_64 --test --test-case="*EngineUpdateLabel*"

# WebRTC web/native parity (needs the editor + a web template exported first; RTC_VARIANTS=threads_dlink is the only
# tier that boots threads + GDExtension, so run it after an Emscripten bump; GitHub CI does not):
cd webgpu_tests/webrtc_parity && ./export.sh && node run_tests.mjs

# WebRTC under real bandwidth pressure (netem in an unprivileged namespace, no root):
cd webgpu_tests/webrtc_congestion && ./export.sh && ./sweep.sh

# Forward+ feature matrix, 103 arms (needs a real GPU and a fresh ./export.sh); --parity also compares every
# frame against a native Vulkan render of the fixture -- the check that catches a feature rendering wrongly
# (--feature a,b runs a subset; occlusion_culling needs a template with the raycast module, the web default):
cd webgpu_tests/forward_plus && ./export.sh && WEBGPU_REAL_GPU=1 node run_forward_plus.mjs --parity

# Per-frame WebGPU call/byte budgets on the scene smoketest exports (needs a fresh export first, see TASKS.md §3):
cd webgpu_tests/perf_guard && node run_perf_guard.mjs
# No opt-in feature's pipeline runs in a default-settings scene (real GPU, §4.109):
WEBGPU_REAL_GPU=1 node off_passes.mjs
# Where a CPU-bound export spends its frame (api_profile.mjs: calls/ms per GPU method; cpu_steady.mjs: wasm CPU by function):
node api_profile.mjs --dir <export> --uncapped
# Whether it is GPU-bound instead, and which pass costs what on the GPU (uncapped "100% busy" includes waiting on the GPU):
node gpu_time.mjs --dir <export> --uncapped [--passes]
# JS-glue cost per function (ms/frame) on a tab YOU already have open in a Chrome started with --remote-debugging-port=9222
# (no hosting or launching; written for the Web Audio AudioParam writes, --fn takes any names; usage in its header):
node tests/web_audio_profiling.mjs --tab <url-or-title-substring> --fn setVolume,_syncPlaybackRate

# The contact shadow project setting runs no pre-pass until a shadowed sun allows contact shadows (native Vulkan Forward+,
# windowed under Xvfb, ~30 s, TASKS.md 4.126):
webgpu_tests/contact_shadow_cost/run.sh

# ShaderRD survives one variant failing to compile (a DEV_ENABLED hook fails it; TAA enables a group mid-run), native
# Vulkan Forward+ windowed under Xvfb, needs the dev_build editor (~30 s, TASKS.md 4.131):
webgpu_tests/shader_rd_group_failure/run.sh

# RenderingServer tick()/pre_draw() reach the render thread under the Separate model (an interpolated MultiMesh uploads
# no buffer off it), native Vulkan windowed under Xvfb (~15 s, TASKS.md 4.131):
webgpu_tests/render_thread_tick/run.sh

# Glyph atlas uploads are batched once per frame, so adding many glyphs in one frame does not grow the upload staging blocks
# (sixty labels in one frame; windowed Vulkan under Xvfb on a real GPU, board task 536):
webgpu_tests/text_atlas_staging/run.sh

# Threaded loads with sub-threads load each sub-resource once (headless, ~20 s, TASKS.md 4.125):
webgpu_tests/resource_subthreads/run.sh

# VRAM-compressed textures (2D, normal, HDR, array, cubemap, 3D) still load from a Web preset that exports no VRAM format
# (TextureFormatExportPlugin): exports run on lavapipe under Xvfb, no GPU, ~30 s (TASKS.md 4.132):
webgpu_tests/texture_compression_fallback/run.sh

# Compressed texture uploads: bytes and staging memory natively, arrays in real-GPU Chrome against native (~40 s, TASKS.md 4.144):
webgpu_tests/compressed_upload/run.sh

# VideoStreamPlayer.preserve_pitch end to end (the WSOLA time-stretch keeps pitch at other speeds; headless, ~30 s):
webgpu_tests/video_preserve_pitch/run.sh bin/godot.linuxbsd.editor.x86_64

# Box3D two-sided trimeshes (backface_collision) and rays starting inside convex shapes against Jolt and
# GodotPhysics3D, headless (needs the editor):
webgpu_tests/box3d_backface/run.sh

# HeightmapTerrain3D (modules/terrain, TASKS.md 2.82) on native Vulkan Forward+: unit tests, collision against get_height_at()
# on all three physics engines, ring cracks and LOD pops at speed; `bench`, `shots` and `video` as the second argument:
webgpu_tests/terrain/run.sh bin/godot.linuxbsd.editor.dev.x86_64

# Physics ray cost for spatial audio, natively and in nothreads/threads web exports on all three engines, threaded and
# not (npm install once; ~5 min; AUDIO_RAYS_THREADS=<n> for the scaling sweep). The source of SPATIAL_AUDIO_DESIGN.md §2:
webgpu_tests/audio_rays/run.sh

# Load-ramp benchmark -- the source of README.md's performance table: each ramp adds content until 20 fps, on native
# Vulkan/Compatibility, stock WebGL 4.7.2, WebGPU Mobile/Forward+ and Firefox (~63 min, needs an idle real GPU), then
# regenerate the table between README.md's perf-table markers (never hand-edit it):
cd webgpu_tests/benchmark && ./run_ramp.sh && python3 readme_perf_table.py results_ramp/<date> --write

# Full local CI (rebuilds engine + runs everything, mirrors CI):
./webgpu_tests/local_ci.sh                 # rebuild + re-export + full suite
./webgpu_tests/local_ci.sh --quick          # shader corpus + scene smoketest only, no rebuild
./webgpu_tests/local_ci.sh --no-safari      # skip Safari (no AppleScript needed)
./webgpu_tests/local_ci.sh --no-export      # rebuild but keep the existing exports
./webgpu_tests/local_ci.sh --no-dlink       # skip the dlink templates
./webgpu_tests/local_ci.sh --dev-mode       # build with dev_mode=yes (werror), as CI does
./webgpu_tests/local_ci.sh --on-desktop     # open the test browsers on your display (default on Linux: its own Xvfb)
./webgpu_tests/local_ci.sh --no-real-gpu    # skip the real-GPU tiers (on by default when Vulkan lists a GPU)
```

`local_ci.sh` builds the editor, the two dlink web templates (the nothreads one a compile check only; the threaded one is what WebRTC's `threads_dlink` variant loads) and the **non-dlink nothreads** one, which with the editor is the pair the scene smoketest exports with. It re-exports every scene from them before testing, so a green run reflects the working tree. It sources `$EMSDK_ENV` (default `~/emsdk/emsdk_env.sh`) itself when `emcc` is not on `PATH`.

**CI builds with `dev_mode=yes`, which implies `warnings=extra werror=yes`; none of the commands above do.** A warning that is fatal in CI is invisible locally: this is how an unused-variable error kept 🧪 WebGPU Tests red for two days while every local tier was green. Run `./webgpu_tests/local_ci.sh --dev-mode` before assuming a local green means CI will agree. Three more breaks only `main`'s 🔗 GHA catches (`webgpu_notes/TASKS.md` §3 trap 112): a new enum on a builtin Variant type such as `Color` breaks godot-cpp (bind an `int` and plain constants instead); `near`/`far` are macros on Windows; and a call into code behind `#ifndef _3D_DISABLED` must be guarded too, or the minimal template fails to link. After engine API or `scene/` changes, build `platform=windows use_mingw=yes target=template_release d3d12=no` and the minimal template (`linux_builds.yml`'s flags) before a PR to `main`.

Main's 📊 Static checks run `prek` over **every file the merge brings**, notes, result JSON and helper scripts under `webgpu_notes/` included, and when they fail no build runs. Before a PR to `main`, run `pre-commit run --from-ref origin/main --to-ref HEAD` with the fixes staged (pre-commit stashes unstaged changes and checks the committed text), `webgpu_notes/TASKS.md` §3 trap 75. A new folder under `tests/` must also be added to the tests unit in `scu_builders.py`, or CI's `scu_build=yes` GCC sanitiser editor fails to link it an hour into the run (trap 74).

On GitHub, `🔗 GHA` (`runner.yml`) builds everything on a push to `main` and drafts a release. The Linux sanitiser editors (ASan/UBSan/TSan, `linux_builds.yml`'s `sanitizers-linux` job) run in the same workflow, but the release does not wait for them, since they ship nothing; the release does ship a Linux `precision=double` editor (`-linux-double.zip`) alongside the three standard editors. To build only an editor, run `🐧 Linux editor`, `🍎 macOS editor`, `🏁 Windows editor` or `🖥️ All editors` (`.github/workflows/editor_*.yml`) from the Actions tab; each uploads the editor zipped by `.github/actions/package-editor`, exactly as a release ships it. Editors must be zipped on the runner that built them: `actions/upload-artifact` drops Unix permissions, which is how every Linux and macOS release up to v1.5 shipped an editor that could not start (§3 trap 41). Keep the manual workflows' flags in step with the release editor jobs in `*_builds.yml`.

On Linux, `local_ci.sh` re-runs itself under `xvfb-run` so the headed test browsers never take focus or cover the desktop. Headed Chrome keeps the real GPU there and its canvas composites; Firefox gets the real adapter and runs (smoketest, WebRTC), but cannot composite a WebGPU canvas on Xvfb, so its three pixel checks (fog, font, screenshot comparison) report SKIP: run them with `--on-desktop`. Headless Chrome gets no WebGPU adapter at all since Chrome 156.0.8078.79. Run other window-opening tiers the same way: `xvfb-run -a -s "-screen 0 1920x1080x24" <command>`.

Every Playwright launch in these tiers must set `headless` explicitly (`headless: isCI`, or `false` for real-GPU runs): Playwright defaults to headless, where Chrome gets only the swiftshader fallback adapter and loses the WebGPU device at the first canvas present. A failure that comes and goes with startup time, which is how `webrtc_parity` bisected to an innocent commit (`webgpu_notes/TASKS.md` §3 trap 43).

SPIR-V dump validation and the smoke/scene-smoketest tiers need a full editor + web template build first (see `webgpu_tests/README.md` for exact commands and `GODOT_DUMP_SPIRV` env var usage). `webgpu_tests/shader_corpus/expected_failures.json` is the baseline of known/accepted conversion failures (Vulkan-only shader variants never used by the WebGPU runtime, each with its reason): CI only fails on failures *not* in that baseline.

With Tint gone there is no second converter to compare against, so the interface checks compare with **stored references** made from Tint's output when SPIRV-Cross replaced it: `webgpu_tests/spirv_cross_eval/interface_reference.json` (bindings, kinds and override ids of every engine variant, 311 on 2026-10-28, read by `compare_interface.py`) and `webgpu_tests/wgsl_text_scan/scan_reference.txt` (the driver's WGSL text-scan facts, read by `wgsl_text_scan/run_tests.sh`). `webgpu_tests/converter_smoke/run.sh` runs both (`webgpu_notes/work/smoke.sh` forwards to it). They are the only check, short of rendering, that bind-group layouts and pipeline constants still line up. A reference module missing from the candidate fails. After a deliberate interface change, regenerate them (`compare_interface.py --write`, `WRITE_REFERENCE=1 run_tests.sh <run>`) and say why in the commit. Every offline tier that drives the converter takes `WGSL_CONVERT_CLI=<path>` (default `bin/wgsl_convert_cli`).

## Linting

Standard Godot pre-commit setup (clang-format for C/C++/GLSL, ruff for Python, codespell, etc.):

```bash
pre-commit run --all-files
pre-commit run --hook-stage manual clang-tidy   # needs compile_commands.json, not run automatically
```

## Architecture

### The RenderingDeviceDriver pattern

Godot's rendering backends are all implementations of the same abstract interfaces defined in `servers/rendering/rendering_device_driver.h`, `rendering_context_driver.h`, and `rendering_shader_container.h`. When adding or changing a driver method, check `drivers/vulkan/` and `drivers/metal/` first for the reference pattern: Metal is generally the closest architectural analogue to WebGPU among the existing backends. **Any change to these three base-class headers requires auditing all pure-virtual overrides in `drivers/webgpu/` for gaps**: a missing override doesn't always show as a compile error if the base class still provides a default, but calling it can silently misbehave or (for pure virtuals) fail to link.

### `drivers/webgpu/` file roles

| File | Role |
|------|------|
| `rendering_device_driver_webgpu.{h,cpp}` | Core driver: implements all `RenderingDeviceDriver` virtual methods (buffers, textures, pipelines, command recording, bind groups, push-constant emulation) |
| `rendering_context_driver_webgpu.{h,cpp}` | Device/adapter/surface lifecycle, driven from the JS shell |
| `rendering_shader_container_webgpu.{h,cpp}` | SPIR-V storage + push-constant metadata for compiled shaders |
| `webgpu_objects.h` | Thin wrapper structs around WebGPU handles (`WGBuffer`, `WGTexture`, `WGShader`, `WGPipelineWrapper`, ...) |
| `pixel_formats_webgpu.h` | Godot `DataFormat` ↔ `WGPUTextureFormat` mapping |
| `spirv_preprocess.{h,cpp}` | Binary-level SPIR-V rewriting passes, and `run_pipeline()`: the single pass order every converter (runtime, `wgsl_convert_cli`, fuzzer) calls (see below) |
| `spirv_opt_passes.{h,cpp}` | Passes written on SPIRV-Tools' optimiser IR because they restructure control flow or add types: `expand_binding_arrays`, `apply_sampler_lod_bias`, `lower_wgsl_unsupported_ops`. Separate file because SPIRV-Tools' internal headers need extra include paths (`env_spirv_opt` in `SCsub`) |
| `spirv_binding_layout.h` | Dependency-free constants shared by the passes and the driver: where expanded texture-array elements bind (400 + 16b + k − 1), and the `SamplerLodBias` binding (40) |
| `spirv_cross_wrapper.{h,cpp}` | Runs SPIRV-Cross's WGSL backend (`thirdparty/spirv-cross-wgsl`) on preprocessed SPIR-V; built with wasm exceptions, because SPIRV-Cross reports an unsupported shader by throwing (the wrapper catches; the rest of the engine stays `-fno-exceptions`). `spirv_to_wgsl.cpp` is the runtime entry point (`run_pipeline()` + this) |
| `wgsl_text_scan.{h,cpp}` | Everything the driver and baker read out of converted WGSL (bind-group layout facts, override ids, texture/sampler pairs) and the three text rewrites, parsed structurally: new code that reads WGSL goes here, never `strstr`. A scan that finds nothing does not fail; the binding silently gets a default. std-only, so `webgpu_tests/wgsl_text_scan/run_tests.sh` runs the same code natively |
| `wgsl_precompile.py` | Build-time driver: compiles every engine shader variant through the same pipeline the runtime uses, ahead of time, into `wgsl_precompiled.gen.h` (generated, gitignored) |
| `wgsl_cli/` | `wgsl_convert_cli`: standalone native host tool wrapping `spirv_preprocess` + `spirv_cross_wrapper` for build-time precompilation, export-time baking and standalone testing/debugging (see Build Commands); `wgsl_cli/fuzz/` holds the libFuzzer harnesses |

### Shader pipeline

```
GLSL → SPIR-V (glslang, at engine/editor build time)
     → spirv_preprocess::run_pipeline() (~26 passes, C++, at runtime or build-time precompile)
     → WGSL (SPIRV-Cross's WGSL backend, C++, linked directly into the engine, no WASM/JS translation step)
     → GPU (browser's WebGPU implementation)
```

SPIRV-Cross's WGSL backend is vendored under `thirdparty/spirv-cross-wgsl` ([Ludicon/spirv-cross-wgsl](https://github.com/Ludicon/spirv-cross-wgsl), separate from Metal's `thirdparty/spirv-cross` and in its own namespace; local patches in its `patches/`, listed in `thirdparty/README.md`, **never upstreamed**). The passes need `thirdparty/spirv-tools` and `thirdparty/spirv-headers` (the latter extracts a broader header set than upstream Godot's own minimal extraction, for SPIRV-Tools). Shaders are precompiled ahead-of-time by `wgsl_precompile.py` during the engine build where possible; the same `run_pipeline()` + SPIRV-Cross chain also runs at runtime (`spirv_to_wgsl.cpp`) as a fallback for anything not precompiled; the full pass order is listed in `webgpu_site/TECHNICAL_REFERENCE.md` §4.1, and `run_pipeline()` itself is the source of truth. The passes exist to work around specific gaps/quirks between what glslang emits and what the converter/WGSL accepts (combined-sampler splitting, push-constant→uniform conversion, depth-texture fixups, texture arrays, etc.), when a new shader fails conversion, the fix is almost always either a new/extended preprocessing pass here or a SPIRV-Cross patch, not a WGSL text rewrite. Some pass rationales still mention Tint (`lower_wgsl_unsupported_ops`, once `lower_tint_unsupported_ops`, exists because of it): Tint was the converter until 2026-10-25 (`webgpu_notes/TASKS.md` §4.36; the tag `pre-SPIR-V-Cross` marks the tree before the swap). `run_pipeline()` validates its input with SPIRV-Tools' validator (Vulkan 1.2 rules) and rejects a malformed module as a failed conversion (`invalid SPIR-V, not converted: ...`), because SPIRV-Tools' optimiser *asserts* on one (or, under `NDEBUG`, reads through null pointers); only the engine's own runtime conversion skips the full validation, its input being glslang's output. Hand-built test SPIR-V must therefore be valid (`spirv-val --target-env vulkan1.2`).

**Debugging a conversion failure**: `wgsl_convert_cli`'s batch mode (used by `wgsl_precompile.py` and the export-time bake) forks a child process per shader and redirects its stdout/stderr to `/dev/null`, specifically so an abort in a pass or the converter doesn't kill the whole batch. This means the real diagnostic is normally invisible. Run `wgsl_convert_cli <file.spv>` directly (single-file mode, un-forked) to see it; `--spec-info` says which specialisation-constant path a module takes, `--raw` skips the passes. Two env-var-gated debug hooks exist for this: `WGSL_DEBUG_DUMP=<substring>` on `wgsl_precompile.py` dumps matching shaders' raw SPIR-V to `/tmp/wgsl_debug_dump/`, and `WGSL_DEBUG_DUMP_PREPROCESSED=<path>` on `wgsl_convert_cli` dumps the SPIR-V after every pass but before SPIRV-Cross sees it (the old name `TINT_DEBUG_DUMP_PREPROCESSED` still works for one release).

### Key architectural decisions

- **Push constants**: not supported by WebGPU. Emulated via a ring buffer at group(3)/binding(120), rewritten from `OpVariable PushConstant` at the SPIR-V level.
- **Subpasses**: not supported. Each Godot subpass becomes a separate `WGPURenderPassEncoder`. `render_forward_mobile.cpp` disables `using_subpass_post_process` under `WEB_ENABLED`.
- **Barriers**: `command_pipeline_barrier` is a no-op: WebGPU tracks hazards automatically.
- **Pipelines and the GPU process**: Chrome compiles `createShaderModule`/`createRenderPipeline`/`createComputePipeline` on the GPU process's main thread, which also produces the page's frames, so a synchronous compile freezes the page however cheap the call looks (`webgpu_tests/startup_phases/gpu_process_trace.mjs --after <ms>` shows it). Modules and compute pipelines are created on first use, compute pipelines are prewarmed with `createComputePipelineAsync()`, and render pipelines that `PipelineHashMapRD` compiles in the background go through `createRenderPipelineAsync()` (`RD::set_pipeline_creation_async()` / `render_pipeline_is_ready()`): such a pipeline must not be bound before it is ready, and stays out of the map until then. See `drivers/webgpu/README.md` and `webgpu_notes/TASKS.md` §2.4.
- **Specialization constants**: normally left in the SPIR-V so SPIRV-Cross emits `@id(N) override` declarations, which pipeline creation sets through WebGPU pipeline constants. One base module per shader, no runtime re-conversion. `spirv_preprocess::spec_constants_overridable()` decides per module; anything it rejects (non-scalar constants, an `OpSpecConstantOp` the converter cannot lower, spec-constant array sizes/composites/workgroup sizes) is frozen to its defaults by `freeze_spec_constant_ops()` and specialises through the legacy re-patch-and-re-convert path instead. All-or-nothing per shader: see `drivers/webgpu/README.md`. Under SPIRV-Cross 93 of the 276 engine variants keep overrides and none is frozen; the frozen path exists for user shaders, and `freeze_spec_constant_ops()` evaluates composite ops (CompositeExtract/Insert, VectorShuffle) per component, warning and emitting `OpConstantNull` for anything it cannot evaluate, never a silent 0.
- **Buffer mapping**: `buffer_map()` returns a CPU shadow copy (not GPU-visible memory like Vulkan/Metal/D3D12); `buffer_unmap()` flushes it via `wgpuQueueWriteBuffer`. This is why `RenderingDevice`-level code that's driver-agnostic gates WebGPU-only behaviour behind `driver->api_trait_get(RDD::API_TRAIT_*)` checks rather than `#ifdef WEBGPU_ENABLED`: see the `API_TRAIT_*` block in `rendering_device_driver.h` for the full list of WebGPU-specific traits and why each exists (they're heavily commented). **Any new cross-driver optimization gated this way must also get a base-class default in `rendering_device_driver.cpp`'s `api_trait_get()`**, or every non-WebGPU driver spams `ERR_FAIL_V(0)` when the shared code queries it. `RDD::buffer_get_readback_status()` (default `OK`) is how shared code asks whether a download's staging buffer can be read yet; RenderingDevice's asynchronous downloads wait on it instead of trusting `fence_wait()`, which on WebGPU force-signals. A synchronous `buffer_get_data()` / `texture_get_data()` on the web returns an empty array until that readback has arrived (`r_not_ready` says so), never zeros: engine code reading a GPU buffer synchronously must treat empty as "no data yet" (`webgpu_notes/TASKS.md` §4.96).
- **Device init**: the JS shell pre-initializes a `GPUDevice` and stores it on `Module["preinitializedWebGPUDevice"]`; C++ retrieves it via the emdawnwebgpu port's `WebGPU.importJsDevice()` through `EM_ASM_PTR`, not `emscripten_webgpu_get_device()`/`html5_webgpu.h` (removed in modern Emscripten).
- **Format constraints**: no 3-component texture formats (RGB8/16/32 unsupported as textures), 256-byte row alignment for buffer↔texture copies, no multi-draw-indirect (loop over individual draws), max 4 bind groups (set 3 is reserved for push-constant emulation).
- **Texture arrays**: WGSL has no handle arrays Chrome accepts, so `expand_binding_arrays` turns each into one binding per element (`spirv_binding_layout.h`) and dynamic indexing into a switch. It is budgeted per stage (Chrome reports exactly the 48 sampled textures Forward+ requires) and arrays past the budget fall back to `flatten_binding_arrays` (element 0, warned once). Don't raise the budget without counting the stage's other textures; over the adapter limit, pipeline creation fails outright.
- **Sampler LOD bias**: WebGPU samplers have none. The scene shaders declare `SamplerLodBias` (set 1, binding 40, filled by `MaterialStorage::Samplers`), and `apply_sampler_lod_bias` adds it to implicit-LOD samples.
- **Depth textures must look like depth textures**: a GLSL `texture2D` becomes WGSL `texture_depth_2d` only if `_reclassify_single_component_depth_textures()` recognises it. By name (`depth`) and usage. Anything it misses gets a depth texture bound to a float slot, which the driver replaces with a blank fallback, silently (`print_verbose` names the shader, set and binding). Name new depth bindings in renderer shaders with `depth`, and read them linearly through `textureGather` + weights (`textureLod_linear_depth()`), never a linear sampler.
- **Point size** is emulated (`SUPPORTS_POINT_SIZE` false): the scene shaders draw each point as a quad. `POINT_COORD_USED` implies `POINT_SIZE_USED` (scene `_inc.glsl`), or a `POINT_COORD`-only material draws nothing.
- **An unused feature compiles out**: on Mali, shader code costs even when a uniform branch skips it (about 5% of a pass, `webgpu_notes/TASKS.md` §4.109, §3 trap 115). Use a define (`USE_CAMERA_EFFECTS` in the tonemap) or a specialisation constant (`light_extras`), and on Forward+ set a bit that depends on light state after `_pre_opaque_render()`, or it is the previously rendered viewport's value.
- **Parity, not just "it changed"**: the Forward+ matrix's delta test passes a feature that renders wrongly. Judge renderer changes with `run_forward_plus.mjs --parity` (native Vulkan reference), and see `webgpu_notes/TASKS.md` §3 trap 28 for what makes that comparison trustworthy.

### Web audio: Sample playback re-implements AudioServer

Web exports default to **Sample** playback (`audio/general/default_playback_type.web`): the engine renders each
sound once and Web Audio plays it (`GodotSampleDriver` in `platform/web/js/libs/library_godot_audio.js`, fed by
`AudioDriverWeb` in `platform/web/audio_driver_web.cpp`), bypassing `AudioServer`'s mixer, which Stream playback
(and every native platform) uses. So every behaviour of `AudioServer::_mix_step()` that a Sample sound should have
(per-channel volume vectors, volume ramps and fades over one 512-frame block, the bus routing rules, loop modes, the
3D high shelf, positions) is re-implemented in that JS, and it is tested against ports of the native code by
`webgpu_tests/web_audio/run_tests.mjs` (offline, sample for sample) and end to end by `run_e2e.mjs` / the smoketest's
`audio_parity` scene. Change either side and run both. Rules that cost time to find (`webgpu_notes/TASKS.md` §4.30,
§3 traps 32 and 34):

- Per-frame updates (3D/2D volumes, pitch, high shelf) are compared in C++ and only cross into JS when they change;
  JS knows streams and playbacks by integer handles, not ObjectID strings. Keep it that way: the JS-side skip alone
  still cost 15x more.
- The driver caches a rendered sample per stream and re-renders it when the stream emits `changed`. A new
  `AudioStream` setter that changes what plays must call `emit_changed()`, or web playback keeps the old sound.
- Sample playback cannot run bus effects or stream long files; it warns (export log; runtime, once per bus/stream).
  The ways to close those gaps are §2.32, deliberately deferred.
- Timing checks in `fixture_project/main.gd` compare with a model of `AudioServer`'s playback at the time that actually
  passed on the audio clock (a silent reference sound started with each measured one), never by subtracting a timer's
  overshoot from a position that may have wrapped or clamped: GitHub's runners fire timers ~1 s late (§4.97, trap 111).
  Natively they only run with a real audio driver (`--display-driver headless --rendering-driver dummy --audio-driver
  PulseAudio`); `--headless` picks the Dummy driver, which skips them.

### Editor: drag-and-drop onto lists goes through one resolver

`editor/inspector/editor_collection_drop.{h,cpp}` turns dragged files/folders, a resource or nodes into values for a
slot type (resources by class, nodes, relative NodePaths, paths honouring file hints and `uid://` for
`@export_file`). `EditorPropertyArray`, `EditorPropertyDictionary`, `EditorInspectorArray` (property arrays) and the
Autoload, Localization, audio bus effect and Animation Library lists all use it; a new list-like UI should too, so
every list accepts the same drops. Test with `tests/editor_drop/run.sh` (real drags in a windowed editor under Xvfb;
a `--headless` editor has a 2x2 viewport and cannot be driven through its UI: §3 trap 33). Details: §4.31.

### Physics: Box3D is the default 3D physics engine

`modules/box3d_physics/` implements `PhysicsServer3D` on top of the official [Box3D](https://github.com/erincatto/box3d) engine (vendored in `thirdparty/box3d`, plain C17). It registers as `"Box3D Physics"` and as the default server at priority 1 (above GodotPhysics3D's 0), so `physics/3d/physics_engine = DEFAULT` resolves to it and new projects created by the editor are written with `"Box3D Physics"`. `"Jolt Physics"` and `"GodotPhysics3D"` stay selectable in the project settings. The module mirrors `modules/jolt_physics/` in structure (`objects/`, `shapes/`, `spaces/`, `joints/`); when changing behaviour, check how Jolt does it first, and compare results against Jolt/GodotPhysics3D with a scratch project rather than trusting a single engine.

Key differences from a "normal" backend that are easy to trip over:

- Box3D shapes belong to one body and have their transform baked into their geometry, so every (object, Godot shape) pair gets its own `Box3DShapeInstance`; transform, scale and add/disable changes rebuild the Box3D shapes deferred to the next step (`Box3DSpace3D::flush_pending_shapes()`), while changing a shape resource's data rebuilds every owner at once and removing a shape destroys its Box3D shapes immediately.
- Godot's one-directional layer/mask rules and area monitoring rules cannot be expressed with Box3D's symmetric filter bits, so every shape passes the built-in filter and `Box3DSpace3D::_custom_filter()` makes the real decision. Areas are Box3D sensor shapes on a static body.
- Box3D has no cylinder, plane, soft body or generic 6DOF joint. Cylinders are prisms, world boundaries are huge boxes, and unsupported features go through `Box3DDiagnostics::report_unsupported()`, which prints a one-time warning with everything needed to diagnose it. When you hit a new gap, report it that way instead of failing silently.
- `body_test_motion` and the shape queries do their own narrow phase (`spaces/box3d_query_shape.cpp`) on top of Box3D's public `b3Collide*` functions.
- Web builds always run Box3D single threaded (`workerCount = 1`); its own thread creation cannot work from the web export's fixed pthread pool.

Native validation: build the editor (see Build Commands) and run headless GDScript scenes against each engine (`--headless --path <project> -s test.gd`, switching `physics/3d/physics_engine`).

### MetaHuman importer

`modules/metahuman/` imports a MetaHuman export: `head.dna` imports the whole character.
- **Rig:** OpenRigLogic (`thirdparty/openriglogic`, MIT) evaluates the face and the body correctives in
  `MetaHumanRig`, a `SkeletonModifier3D`.
- **Clothing:** the FBX is rebound to the DNA skeleton.
- **Grooms:** the Alembic grooms become strands, a baked shell, and a guide simulation (`MetaHumanHairSimulator`).

`webgpu_notes/TASKS.md` §2.33 has the formats, the measured numbers and why each choice was made. Test with
`webgpu_tests/metahuman/run.sh <export.zip> [--shots] [--export]`; no export ships in the repo.

Rules that cost time:
- Match DNA meshes to materials by mesh name: the manifest's per-mesh list is wrong past LOD 2 (§3 trap 48).
- DNA is Y-up centimetres; grooms are (x, z, y) centimetres.
- Hair shaders branch on `IN_SHADOW_PASS` and `abs(PROJECTION_MATRIX[1][1])` (traps 50, 51).
- Strand shaders clamp `v_coverage` before `pow()`: lash tips have width 0 and interpolate to -1e-9 (NaN on NVIDIA,
  which the bokeh DOF used to spread into a black hexagon, trap 70). The importer's strand variants replace
  `HAIR_STRANDS_ALPHA_LINE`; change the line and the constant together.
- The shaders are baked into the imported scene, and `head.dna` never changes, so an importer or shader fix reaches an
  existing project only after a Reimport (trap 71).
- The skin's pore normal tiles in UV space, and body UVs are 3.4x coarser than the face's: scale the tiling from the
  mesh (`metahuman/materials/skin_detail_size`), never with a constant (§2.33). Normal maps sample blue as 0 (trap 72).

### Braced GDScript (`.gdb`)

`.gdb` files are GDScript written with `{ }` blocks (plus `//` comments, `else if`, `c ? a : b`, arrow lambdas),
loaded by the same `GDScriptLanguage`. The tokenizer translates braces into the `COLON`/`NEWLINE`/`INDENT`/`DEDENT`
tokens the parser already reads (`gdscript_tokenizer_braces.cpp`); everything after it is shared. User and developer
docs: `docs/braced_gdscript/` (start with `internals.md`). One formatter (`gdscript_formatter.cpp`) serves the editor's
Reformat Code, `--gdscript-format`, `--gdscript-convert`, `--gdscript-format-server` and the language server. Every
upstream change to these files is tagged `// GDB`. Rules that cost time:

- Any `get_extension() == "gd"` in `modules/gdscript` must be `GDScriptLanguage::is_gdscript_path()`, or `.gdb` scripts
  silently miss that code path.
- Test headers are compiled from `tests/test_main.cpp` without the module's defines, so a braced test checks for brace
  mode at run time (`GDScriptFormatter::get_braces_grammar_version()`), not with `#ifdef GDSCRIPT_BRACES_ENABLED`.
- A change to the block-or-dictionary rule or the braced spellings bumps `GDScriptFormatter::BRACES_GRAMMAR_VERSION` and
  the Rider plugin's `GdbPsiLexer.GRAMMAR_VERSION` (and the tree-sitter grammar), which mirror it.
- The New Script dialog lists each source format as its own language (`EditorLanguage::get_source_format_name()`):
  `tests/braced_gdscript/script_dialog/run.sh` drives it under Xvfb.
- Test with `tests/braced_gdscript/run.sh` (`--quick` for two minutes); web templates must be built from this tree for
  the `braced_gdscript` smoketest scene. Editor plugins live in `../godot-gdb-rider`, `../godot-gdb-vscode` and
  `../godot-gdb-tree-sitter`.

### HTML + CSS UI (`modules/html_ui`)

`HtmlView` (a Control) draws HTML and CSS with no browser: lexbor parses HTML only (`thirdparty/lexbor`), the CSS parser, cascade, layout (block, inline, flex, grid, float, table, positioned) and paint are ours. The pipeline is `dom/` -> `style/` -> `layout/` -> `paint/` (a display list turned into canvas items by `paint/canvas_painter.cpp`), run by `view/` only for the stages that are dirty, with incremental style and layout (`webgpu_notes/TASKS.md` §2.92). `modules/html_ui/DESIGN.md` is the contract (headers, script API, the layout dump format); the editor's **UI** main screen is `editor/`, and it edits files by text patch, never by re-serialising.
- Layout is held to Chrome: `modules/html_ui/tests/parity/run.sh` compares every fixture's boxes with a stored Chrome 159 reference within 0.5 px (288/288). A layout fix adds a fixture (`tests/parity/README.md`); `node tests/parity/chrome_dump.mjs <name>` writes the reference.
- Unit tests: `bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[HtmlUI]*"`. Tag editor-tool tests `[EditorTools]`, never `[Editor]`: `test_main` treats `[Editor]` as an editor run and writes `.gdignore` into the working directory (§3 trap 136).
- Canvas items need explicit draw indices, and a custom material on a CLIP_ONLY canvas group replaces the engine's clip shader (§3 traps 135 and 137).
- User docs are the wiki's "HTML and CSS UI" section (`HTML-CSS-UI*.md`); `modules/html_ui/docs/` is the developer copy; class docs are `modules/html_ui/doc_classes/`.
- **Building UI with it? Read `modules/html_ui/docs/HTML-UI-Agent-Guide.md` first**: one file for agents with the rules, a complete example, the dialect, what CSS does not work, costs and traps. **Keep it current**: a change to `modules/html_ui` that a page or script author could notice (API, attribute, CSS property or value, default, input rule, cost, trap) updates the guide in the same commit, as the class docs and wiki are, and `modules/html_ui/tests/agent_guide/run.sh` must pass (headless, seconds: it runs the guide's code and checks its CSS lists and API names). Its costs come from `modules/html_ui/tests/edit_costs.gd`. Put this in every html_ui worker brief.
- A performance problem found in html_ui, even in passing, becomes a board task (subtask of 172, tag `performance`) with numbers and a way to reproduce it.

### Where to look first

- `modules/html_ui/docs/HTML-UI-Agent-Guide.md`: before any UI work with `HtmlView`, or any change to `modules/html_ui`.
- `webgpu_notes/TASKS.md`: **the** task/status doc, and the only one: §1 current state and build traps, §2 outstanding work ordered by criticality with effort estimates, §3 the traps and lessons that have cost time, §4 the archive of completed phases, §5 what the retired notes docs were and how to read them out of git history. Read §1-§3 when picking the work up cold. Keep it updated: move an item out of §2 into §4 when it closes, and add a §3 entry for anything that cost an hour and would again.
- `webgpu_site/ARCHITECTURE_AND_DESIGN.md`, `TECHNICAL_REFERENCE.md`, `PERFORMANCE_AND_OPTIMIZATION.md`, `CORRECTNESS_AND_COMPATIBILITY.md`: in-depth docs on the areas their names suggest.
- `webgpu_site/RAY_TRACING_DESIGN.md`: ray and path tracing on WebGPU Forward+: software BVH traversal by necessity (WebGPU has no hardware RT), the hybrid tiers (RT AO and shadows first, desktop-class opt-in, off on mobile), and the full path tracer saved for later (§7). Measured by `webgpu_tests/raytracing_probe/` (desktop 1.9–2.3 Grays/s incoherent, Razr 60 19 Mrays/s); status in `webgpu_notes/TASKS.md` §2.34.
- `webgpu_site/SPATIAL_AUDIO_DESIGN.md`: HRTF, dynamic occlusion and path-traced reverb for 3D sound: physics rays measured cheap enough on the web (Box3D ~1.2 µs a ray in a wasm export), a C++ tracer between physics steps on high-priority pool threads, both halves (AudioServer and the web Sample driver) kept in parity; status in `webgpu_notes/TASKS.md` §2.69.
- `drivers/webgpu/README.md`: driver-local notes.
- **Editor update check**: `EngineUpdateLabel` asks this fork's GitHub releases (`FORK_RELEASES_REPO`), not
  godotengine.org; a release is newer when its `main-<sha>` commit is not the build's and was committed later
  (`webgpu_notes/TASKS.md` §4.45). Keep the release workflow's `main-<sha>` tags and `godot-webgpu-*-<version>` asset
  names, or the check finds no release.
- **Project Boards**, https://project-boards.shanegadsby.com/#/godotwebgpu: the live task board and every question for the user (the user's own server on 192.168.1.3, shared with other projects). CLI `/media/media-server-storage/servers/project-boards/bin/pb`; `pb inbox` for answers; `pb settings` for `maxSubagents` (never exceed it). Session instructions: https://project-boards.shanegadsby.com/onboard/godotwebgpu. See `webgpu_notes/work/README.md` "The board".
- **The wiki**, https://github.com/Shane-Gadsby/godotwebgpu/wiki: the user documentation: Braced GDScript (7 pages), Box3D Physics (6), Engine Additions (12). Local clone `/mnt/109313D2109313D2/godot-editors/godotwebgpu.wiki`, a separate git repo (branch `master`) pushed on its own; the user allows pushing it, unlike this repo. User-facing docs for those three areas go there; `docs/braced_gdscript/` stays the developer reference. `README.md` links into it.
- **The documentation site**, `/mnt/109313D2109313D2/godot-editors/godotwebgpu-docs` (branch `webgpu-4.8`, a local clone of
  godotengine/godot-docs), served at https://apps.gakkle.com/godot-docs/: the Godot 4.8 manual and class reference changed for
  this fork, in Godot's style and American English. **Keep it current**: a user-visible change (feature, setting, default, export
  option, build flag, command line argument) updates the manual page it belongs to, and
  `tutorials/migrating/moving_from_official_godot.rst` or `about/differences_from_official_godot.rst` when it differs from
  official Godot. `./godot-webgpu-site.sh classes|build|deploy` there regenerates the class pages from committed XML, builds
  (about 9 minutes from scratch, faster after) and publishes. New class XML needs a description for every entry.
- `webgpu_tests/screenshot_comparison/LIVE_REPRO_METHODOLOGY.md`: how to test a specific reported bug against a real Godot project (not this repo's own fixtures): scratch-copy setup, native-Vulkan screen-recording capture, WebGPU screenshot/console capture via Playwright, export-freshness verification, and reading numeric data back out of the engine for non-visual comparisons. Use this before improvising a one-off repro script.

## Godot Coding Conventions

- C++ style: `snake_case` everywhere; classes `PascalCase`; member variables `_prefixed` or plain `snake_case`.
- Memory: `memnew(T)` / `memdelete(ptr)`, not `new`/`delete`. `Vector<T>` / `HashMap<K,V>`, not STL containers, in engine code.
- Error handling: return `ERR_*` constants; use `ERR_FAIL_COND_V(cond, val)` / `ERR_FAIL_NULL_V(ptr, val)` macros rather than manual `if` + return.
- Logging: `print_verbose(...)`, `WARN_PRINT(...)`, `ERR_PRINT(...)`. Never `printf`/`std::cout` in engine code (the native `wgsl_cli` host tool is an exception, since it's a standalone binary outside the engine runtime).
  **On web, pick the severity deliberately**: `WebLogger` (`platform/web/os_web.cpp`) is what makes the distinction visible. It routes `WARN_PRINT` to the page's `onPrintWarning` callback (`console.warn` by default) and leaves every error type on stderr, which Emscripten hands to the shell's `printErr` and every shell logs with `console.error()`, wasm backtrace attached. Before that logger existed there was no warning channel at all, so a warning about behaviour that is correct by design (the first result of an asynchronous readback) read as a crash in the player's console and was reported as one. State-of-the-world messages belong at `print_verbose`, which in an export needs `--verbose` added to `GODOT_CONFIG['args']` in the HTML. See `webgpu_notes/TASKS.md` §4.28 and §3 trap 27.
- Opaque driver IDs are integers cast to/from pointers via the `ID` helper: see existing RDD methods in `drivers/webgpu/` for the pattern.
- Includes: `"..."` for project headers, `<...>` for system/third-party; no `.h` extension for standard library headers.
