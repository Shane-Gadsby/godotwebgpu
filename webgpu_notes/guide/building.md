# Building: the details

The commands and the rules that apply every time are in the root `CLAUDE.md`. This is what to read before changing a build script,
a template, the toolchain or the export-time shader bake.

## Targets

Two build targets matter here: the **native editor** (fast, no Emscripten needed: use this to validate that changes to shared engine code compile, since it exercises everything except the actual WebGPU driver) and the **web WebGPU template** (the real target, requires Emscripten).

```bash
# ccache for any scons run by hand (the build scripts do it themselves); again after emsdk_env.sh. Never set CCACHE_DIR:
source misc/scripts/ccache_env.sh

# Native editor: fast iteration, validates shared RenderingDevice/servers code:
scons platform=linuxbsd target=editor dev_build=yes -j$(($(nproc)-1))   # Linux
scons platform=macos target=editor dev_build=yes -j$(($(nproc)-1))      # macOS

# Web WebGPU export template: the real target, requires Emscripten 4.0.10+ with emdawnwebgpu (this fork pins 6.0.12):
source ~/emsdk/emsdk_env.sh && source misc/scripts/ccache_env.sh
scons platform=web target=template_release dlink_enabled=yes webgpu=yes opengl3=no threads=no -j$(($(nproc)-1))
```

`webgpu=yes` is a SConstruct option (`SConstruct:201`) that only takes effect combined with `platform=web`: `drivers/webgpu/` isn't compiled into non-web builds at all, so a native build never touches WebGPU driver code.

## Emscripten, dlink and threads

**On the pinned Emscripten 6.0.12, `dlink_enabled=yes` needs no toolchain patch.** `0002` was fixed upstream and deleted; `0001`, for an `ASM_CONSTS` initialisation race in Emscripten's dylink+pthread glue, is retired but **kept** in `misc/emsdk_patches/` with `fixed_upstream_in` set, so the tooling skips it. Unpatched 6.0.9 never boots a threads+GDExtension export and unpatched 6.0.12 always does, for a reason not yet known (`webgpu_notes/TASKS.md` §4.112), and `detect.py` refuses dlink+threads below 6.0.12. Should that crash return after an Emscripten bump (WebRTC's `threads_dlink` variant in `local_ci.sh` is the alarm; GitHub CI does not run it), delete that one line: every build helper (`build.sh`, `build-linux.sh`, `build-macos.sh`, `build-windows.ps1`) and both web CI workflows already run `./misc/emsdk_patches/apply.sh --apply`, right after setting up Emscripten. `misc/emsdk_patches/README.md` has the steps. The toolchain's JS glue is hashed into the link's dependencies (`get_toolchain_js_fingerprint()` in `platform/web/detect.py`, consumed in `platform/web/SCsub`), so applying or reverting a patch relinks on its own: no need to delete the target `.js`/`.wasm`/`.zip` by hand. That hash reads `misc/emsdk_patches/emsdk_patch.py`'s own table, so a newly added patch is covered without touching `detect.py`. Before the fingerprint existed, scons did not relink and a stale `bin/godot*.js` silently survived, which is how the `ASM_CONSTS` crash reappeared in the *debug* template hours after the patch had fixed the release one. Threaded builds also need the page served with COOP/COEP cross-origin-isolation headers. A thread-enabled export (`variant/thread_support`) can render on its own pthread (own WebGPU device, canvas as an OffscreenCanvas (`webgpu_notes/TASKS.md` §2.5)) through the `variant/separate_render_thread` export option, which passes `--render-thread separate`. It is **off by default** because it needs thread support's COOP/COEP headers; on a CPU-bound scene it is faster than Safe (§2.91). Off, the project setting `rendering/driver/threads/thread_model` decides as on other platforms. `threads=no` templates and the Safe model are unaffected.

## WebGL 2 templates

**WebGL 2 templates.** The Web preset's `variant/renderer` (WebGPU, WebGL 2 (Compatibility), WebGPU with WebGL 2 fallback;
`platform/web/export/web_renderer.h`, `webgpu_notes/TASKS.md` §4.133) needs a second template family built from this tree:
`scons platform=web target=template_release webgpu=no opengl3=yes threads=no` (the `.webgl` suffix on `bin/`'s names keeps it
beside the WebGPU variant's, installed as `web_webgl[_dlink][_nothreads]_{debug,release}.zip`). The build scripts build it after
each WebGPU pair (`build-linux.sh --skip-webgl` / `--web-renderers`, `build.sh` and `build-macos.sh --skip-webgl`,
`build-windows.ps1 -SkipWebGL`). A fallback export carries both engines and one pck; the shell picks at load
(`Engine.chooseRenderer()` in `platform/web/js/engine/engine.js`) and the WebGL half runs with `--rendering-method
gl_compatibility --rendering-driver opengl3`. Check engine JS changes with Closure (`use_closure_compiler=yes`, trap 138). What each fork module adds to a web template (html_ui 1.7 MB gzipped, raycast 0.26, Box3D 0.25, MetaHuman 0.22) and how to build without it: `webgpu_notes/TASKS.md` §4.149.

## Slimming the HtmlView module (web templates and other export templates)

`modules/html_ui` adds about 1.5 MB gzipped to a web template (§4.149, §4.156). Most of that is the module itself (style, layout and paint), which a
game that uses `HtmlView` needs whole. What a game may not need can be left out with SCons options (`modules/html_ui/config.py`), each **on by
default**, so a plain build changes nothing. Measured on the template of the line above (WebGPU, `dlink_enabled=yes`, `threads=no`, release; the
module's `-Oz` as always), the `godot.side.web...wasm` that holds the module, `gzip -9`, one build per row (board task 626):

| option (off) | what goes | wasm raw | gzipped | zip |
|---|---|---|---|---|
| none (the baseline) | | 53,516,041 | 15,627,313 | 16,629,485 |
| `html_ui_tester=no` | `HtmlUITester`, the class that drives a view for a game's own tests | -67,302 | -20,841 | -20,275 |
| `html_ui_3d=no` | `HtmlView3D` and `HtmlPointer3D`, the page on a quad in the 3D world | -74,057 | -24,832 | -25,765 |
| `html_ui_video_controls=no` | the control bar of `<video controls>` | -17,474 | -9,025 | -8,944 |
| `html_ui_hyphenation=no` | the built-in English patterns of `hyphens: auto` | -100,390 | -50,852 | -52,323 |
| the four above | | -259,187 | -103,307 | -102,040 |
| `lottie=no` (`modules/svg`, there before) | ThorVG's Lottie loader; `<lottie>` stays empty | -183,550 | -73,888 | -74,821 |
| `html_ui_input_glyphs=no` (there before) | the Kenney button and key glyphs `<godot-input>` draws | -110,873 | -35,434 | -35,639 |
| all of the six | | -554,285 | -210,685 | -212,994 |

So the options together take 0.21 MB off a 15.6 MB download: 1.4 % of the template, a seventh of what the module adds. The main wasm
(`godot.web...wasm`, 1.4 MB raw) does not move. Rebuild with the same options in every tree that exports (editor and templates need the same
shader toolchain, not the same module options: a game exported with a slim template runs the page in the editor with every part).

- **A part left out says so.** A page that uses one gets a console message once, never a crash: `<lottie>` ("this build has no Lottie support"),
  `<video controls>` ("this build has no video control bar", the video plays with no bar), `hyphens: auto` on an English page ("no built-in
  hyphenation patterns"; patterns a project registers with `html_ui/text/hyphenation_dictionaries` still work), `<godot-input>` (text instead
  of glyphs, `HtmlInputGlyphs.has_builtin_glyphs()`). A script that names `HtmlUITester`, `HtmlView3D` or `HtmlPointer3D` does not parse, as for
  any class a build leaves out; a scene that holds one loads it as a missing node.
- **Editor builds ignore the options** (they print one line saying so): the editor, its tests and its tooling use every part.
- A flipped option recompiles three files (`register_types.cpp`, `view/video_controls.cpp`, `layout/hyphenation.cpp`), not the module: they are
  built in a clone of the environment that carries the defines (`HTML_UI_TESTER_DISABLED`, `HTML_UI_3D_DISABLED`,
  `HTML_UI_VIDEO_CONTROLS_DISABLED`, `HTML_UI_HYPHENATION_DISABLED`); a part that owns whole files (`html_ui_tester`, `html_ui_3d`) is not compiled.
- Checked in real-GPU Chrome: `modules/html_ui/tests/slim_web/run.mjs --template <zip> --left-out tester,3d,video,hyphenation,lottie` exports a
  page that uses every part and checks what is drawn and what the console says (catalogue: `webgpu_tests/CATALOGUE.md`).
- **Not an option, and why.** The editor, DevTools (`editor/cdp`) and the language service are already compiled only into editor builds
  (`SCsub`), so a template has none of them. The accessibility tree (about 0.2 MB of objects) is held by `HtmlView` itself (`a11y` member,
  text scale and colour vision share its file), and the UA sheet, the style, layout and paint code are what every page runs: leaving them out
  needs edits in `view/html_view.h` and stubs behind each, which a later task can do if 0.05 MB more is worth it.

`html_ui_release_devtools=yes` is the opposite case, **off by default**: it adds the game's half of DevTools (and the link to the editor) to a
`template_release`, which the export option `html_ui/devtools/enable_in_release` needs. It costs 483,886 bytes of wasm (164,997 zipped) in the web
template (board task 938). `build-linux.sh` does not pass it, so build such a template by hand. The `cdp_devtools` parts `link_test` and
`web_link_test` need templates built with it, and skip without.

## `wgsl_convert_cli`

`bin/wgsl_convert_cli` (the standalone host tool that does build-time SPIR-V→WGSL precompilation (our passes + SPIRV-Cross's WGSL backend)) is a **separate native build**, independent of Emscripten and of the two builds above:

```bash
./drivers/webgpu/wgsl_cli/build.sh           # incremental
./drivers/webgpu/wgsl_cli/build.sh --clean   # full rebuild
```

On Windows, run it from Git Bash with LLVM's `clang++` (auto-detected, or set `CXX`); it produces `bin/wgsl_convert_cli.exe`. Objects go in a per-OS `.build/<os>/` directory, so a checkout shared with WSL doesn't mix ELF and COFF objects. A native editor built with `webgpu=yes` (`WEBGPU_SHADER_BAKER_ENABLED`: export-time WGSL baking) runs `wgsl_convert_cli` from its own executable's directory, so the CI editor artifacts ship it next to the editor (inside `Contents/MacOS` for the macOS `.app`).

Rebuild it directly (rather than through scons) when iterating on `drivers/webgpu/spirv_preprocess.cpp`, `spirv_cross_wrapper.cpp`, or anything under `thirdparty/spirv-cross-wgsl`/`thirdparty/spirv-tools`: it's much faster than a full web build and is what `webgpu_tests/shader_corpus` and `drivers/webgpu/wgsl_precompile.py` (the build-time precompiler, invoked automatically by `scons ... webgpu=yes`) both drive. The precompiled table `drivers/webgpu/wgsl_precompiled.gen.h` is dependency-tracked: `drivers/webgpu/SCsub` fingerprints the vendored SPIRV-Cross/SPIRV-Tools/`wgsl_cli` sources, `bin/wgsl_convert_cli` and glslang's version, so a web build re-bakes on its own after any of them change and skips the bake otherwise (`webgpu_notes/TASKS.md` §4.22).

## The export-time shader bake

The **export-time** bake (`ShaderBakerExportPlugin` with the WebGPU platform, `webgpu_notes/TASKS.md` §4.23) runs `wgsl_convert_cli --batch` over all stages at once, in parallel chunks spawned with `posix_spawn`, not one serialised subprocess per stage, which used to be 24 of a 27 s export. Converted WGSL is cached by SPIR-V hash under the tool's own hash at `~/.cache/godot/webgpu_wgsl_bake/` (survives engine rebuilds, invalidated by a converter rebuild; `WEBGPU_BAKE_CACHE=0` / `WEBGPU_BAKE_CACHE_DIR` / `WEBGPU_BAKE_JOBS`), so a warm export is ~4 s against ~8 s cold. Baked shaders are keyed on their source and `GODOT_SHADER_TOOLCHAIN_ID`, a build-time hash of the files listed in `servers/rendering/shader_toolchain.py` (glslang, ShaderRD, the shader containers, the WGSL converter, the baker), **not the commit**: templates from another commit load an editor's bake unless one of those files changed between them, and the web export check (`get_template_bake_match()`) compares that id. A new file that shapes what a bake produces must be added to that list (`webgpu_notes/TASKS.md` §4.117, §3 trap 118). Web presets ship the baked cache as `<name>.shaders.pck` (`shader_baker/separate_pack`), which the shell preloads and the engine mounts beside the main pack; **a template built before that change silently loads no shaders at all**, so rebuild the templates with the editor. `shader_baker/variant_pruning` (Automatic by default) leaves out shader groups the target can never select and moves the ones nothing in the project was found to use (Forward+'s advanced group, unless the project uses TAA, FSR 2, LightmapGI, VoxelGI, SDFGI, SSS or a motion-vector compositor effect) into `<name>.shaders_extra.bin`, which the shell fetches as the engine starts and `ShaderRD` reads on a cache miss (`webgpu_notes/TASKS.md` §2.27). With both VRAM compression families exported, `vram_texture_compression/separate_packs` puts each in its own `<name>.textures_*.pck` and the shell fetches only the one the device samples (§2.18). Stale `.godot/exported/<hash>` directories (7 days) and shader-cache group directories from other engine builds are pruned automatically. While a WebGPU bake runs, `RenderingDevice::has_feature()` answers as the target only inside the baker's own callbacks (`RD::ShaderBakeFeatureOverrideScope`, per thread); the editor's own frames in between keep its device's answers (§3 trap 73). A shader whose variants depend on a capability must make them **groups with bake requirements** (fog.cpp, fsr2.cpp) or refresh their text in `ShaderRD::add_general_defines_refresh_callback()` (fsr.cpp), never build a `has_feature()`-dependent variant list once at construction: the baker then bakes the editor's flavour under a cache key the target never asks for.

## Optional pieces

`misc/scripts/install_accesskit.py` (run by every build helper unless `--skip-install`) downloads AccessKit only when `bin/build_deps/accesskit/version` does not name the version it pins; `--force` reinstalls (§4.32).

**NVIDIA DLSS** (native Linux and Windows Vulkan, Forward+) is `dlss=yes`, off by default and never part of a web build or a release: NVIDIA's licence forbids the fork shipping its SDK. `python misc/scripts/install_dlss.py --accept-nvidia-license` fetches it into `bin/build_deps/dlss`, and `build-linux.sh` then builds the editor with it (`--no-dlss` opts out). **For the user's own games** `build-linux.sh --dlss-templates` also builds Linux x86_64 templates with `dlss=yes extra_suffix=dlss` and installs them as `linux_{debug,release}.x86_64.dlss`; an export preset's `dlss/enabled` (off by default) picks them and copies the "rel" libraries, and fails when either is missing. **Windows** (x86_64 only): `install_dlss.py --platform windows` fetches the MSVC static libraries and DLLs (recorded in `version_windows`, apart from Linux's `version`; a Windows machine fetches them by default). An MSVC or clang-cl build links the library in: `build-windows.ps1 -DlssTemplates` (and its editor gets DLSS whenever the SDK is there; `-NoDlss` opts out). From Linux, `build-linux.sh --dlss-windows-templates` cross-builds `windows_{debug,release}_x86_64.dlss.exe` with MinGW, which cannot link MSVC's library, so `platform/windows/SCsub` has LLVM's `lld-link` wrap it in `godot_dlss_ngx.dll` (no source: just the library's C functions exported, against the MSVC CRT of an `xwin splat` named by `DLSS_MSVC_SYSROOT` / `dlss_msvc_sysroot`). The engine therefore calls only NGX's C functions (`NVSDK_NGX_Parameter_GetI`, never `caps->Get()`, whose C++ vtable MinGW lays out differently). That DLL sits beside the templates, ships beside the game and is NVIDIA's code. No d3d12, ANGLE or LTO in the cross-built ones. They never go into the `.tpz`, a later run without the flag removes them (their shader bake would be stale), and `misc/scripts/check_no_nvidia.py` fails anything headed for a release that holds NVIDIA's files or was built with DLSS (release workflow, `release_preflight.sh`, the `.tpz`; tier `webgpu_tests/dlss_export/run.sh`). The engine side (`Viewport.SCALING_3D_MODE_DLSS`, `dlss_quality`, `RenderingServer.is_dlss_supported()`) exists without it and falls back to FSR 2; the NGX code is `drivers/vulkan/dlss_vulkan.*` behind `DLSS_ENABLED`. Reasoning, measurements and the Ray Reconstruction and Frame Generation plans: `webgpu_notes/TASKS.md` §2.70.

**AMD FSR 3** (the FidelityFX SDK 1.1.4 upscaler, MIT) is `Viewport.SCALING_3D_MODE_FSR3` with `fsr3_quality` and `RenderingServer.is_fsr3_supported()`, and unlike DLSS it is vendored (`thirdparty/amd-fsr3`) and in every native build and release (a web build compiles `fsr3/fsr3_web_stub.cpp` in place of the SDK, which saves 0.64 MB gzipped: `webgpu_notes/TASKS.md` §4.149); it runs on any native Forward+ device with 32 bit image atomics and falls back to FSR 2 elsewhere (WebGPU, XR). The SDK's host code runs on a `RenderingDevice` backend in `servers/rendering/renderer_rd/effects/fsr3/fsr3.cpp`, and only that file may include the SDK's headers (they redefine FSR 2's types: a container of one is the same template instantiation as the other's, and the linker merges them). Intel XeSS has no Linux library and is not built. **FSR 3 frame generation** (the same SDK's frame interpolation and optical flow, vendored beside it) is `Viewport.fsr3_frame_generation` (2x), `RenderingServer.is_fsr3_frame_generation_supported()` and `get_fsr3_frame_generation_statistics()`; it works with any 3D scaling mode on Vulkan Forward+ and presents through DLSS frame generation's presenter, now `drivers/vulkan/frame_presenter_vulkan.*` (built with Vulkan whatever `dlss=` says). `webgpu_notes/TASKS.md` §2.87.

## `build-linux.sh`

`./build-linux.sh` is the full local build: editor, then the **no-threads, no-dlink web pair** (debug + release), installed into `builds/<version>/templates/` at once with a "Ready to export" line (also in the timing table), then the Linux templates and the other six web variants, one SCons run after another in this tree, so every template's baked WGSL matches the editor's baker. Every template of every platform goes into that one `builds/<version>/templates/` folder. The fork's version is upstream's with `.webgpu` after the status (`4.8.stable.webgpu`: `version_fork.py`, which every build script and workflow asks for the version), so its editors look for templates in `export_templates/4.8.stable.webgpu`, never official Godot's `4.8.stable`; like `.mono`, it is in the version string only, not in binary names. On this PC (`/mnt/109313D2109313D2/applications` present, no `BUILDS_DIR`) `build-linux.sh` first makes `~/.local/share/godot/export_templates/<version>` a symlink to `builds/<version>/templates/`, so each template can be exported with as soon as it lands; `--no-template-link` or `LINK_EDITOR_TEMPLATES=no` skips it, and a non-empty real folder there is left alone with a warning. `build.sh`, `build-macos.sh` and `build-windows.ps1` build that pair first too, then their `dlink_enabled=yes threads=no` pair (§2.50). `--help` lists the flags: `--skip-install`, `--skip-web`, `--skip-native-templates`, `--skip-wgsl-cli` (`--skip-tint-cli` still accepted), `--force-shader-rebake`, `--linker`, `--jobs`, `--web-targets`/`--web-threads`/`--web-dlink` to narrow the matrix while iterating (a narrowed run cannot guarantee the editor/template match), `--no-ccache`, `--no-web-raycast` (web templates without Embree, so no occlusion culling; it is in them by default, §2.45), `--no-gdscript-braces` (a standard editor and templates, `gdscript_braces=no`; every build in the run gets the same value, so an editor never exports `.gdb` scripts for templates that cannot load them) `--skip-editor-plugins`, and `--plugins-only` (just the plugins: no prerequisites and no SCons, so it is safe while another build runs). `EDITORS_DIR` / `TPZ_COPY_DIR` override the two installs outside the tree (`godot-editors/editors`, `godot-editors/templates`; a missing folder is skipped), so a test run from a worker's worktree does not replace the user's editor. A run that gets to the end installs the editor as this machine's app last: `APP_DIR` (default `/mnt/109313D2109313D2/applications/godot-webgpu`, skipped when its parent is missing) gets `godot-webgpu`, `wgsl_convert_cli` and the icon, replacing the previous run's, and `~/.local/share/applications/godot-webgpu.desktop` points at it (`StartupWMClass=Godot`, the X11 class of the editor's windows). Unless skipped, it ends by building the braced GDScript Rider plugin and VS Code `.vsix` from `../godot-gdb-rider` and `../godot-gdb-vscode` into `builds/<version>/editor_plugins/` (a failure there only warns; Gradle gets a JDK 21 found by the script, not whatever `JAVA_HOME` says). **Every release template, native and web, is built with LTO** (`production=yes`, plus `lto=full` on MSVC and `lto=thin` on macOS, iOS, visionOS and Android, which `production=yes` leaves off; in the four build helpers and every workflow that builds one, and `--no-lto` skips it while iterating); debug templates and the editor are not, and the cost is a link of minutes (board task 529). **ccache is on by default** (§4.26, §4.143, §4.159; on this PC one cache per project in `/mnt/109313D2109313D2/ccaches/<project>`, shared by every worktree of the repository; details under "One ccache per project" below): SCons signs every object with the resolved compiler path, so only the first run after that default changed recompiles every variant. `--no-ccache` leaves the ccache symlink directory on `PATH` and sets `CCACHE_DISABLE=1` rather than removing it, so the signed path never changes and opting out (or back in) is free. Use `ccache -C` to discard the cache itself. It prints a per-step timing table at the end. **Never start a `scons` run (not even a no-op read or a timing probe) while another is running in this tree** (`pgrep -ax scons` first): the runs share `.sconsign5.dblite`, so an overlap can lose a run's recorded signatures. The worse half of this is fixed: each variant now writes its own copy of the option-dependent generated sources (`modules/modules_enabled.gen.h` and five others) under `gen/<variant>/`, prepended to `CPPPATH`, so no build can compile against another's copy and look up to date forever (`webgpu_notes/TASKS.md` §4.25, §3 trap 24). A generated source must therefore spell its own includes from the project root, not relative to where it used to live.

**Standing worktrees and shared baselines** (board task 552, `webgpu_notes/TASKS.md` §4.159): `misc/scripts/worktree_pool.sh take <task>` locks one of nine standing worktrees (`../wt-1` to `../wt-9`, made on first use; nine since 23 December, when builds started going through the build queue, which holds them back when memory is short) and switches it to branch `w<task>` off `webgpu-4.8`, keeping its build output from the last use; `give` returns it (a dirty tree is refused); `take --seed <built tree>` copies a built tree's ignored build files into a new slot so its first build is a no-op. `baseline publish|path|list|prune` keeps the editor, `wgsl_convert_cli` and templates of a clean tree by commit in `/mnt/109313D2109313D2/temp/artefacts/<commit>/` (newest five). A new worker's tree always comes from the pool, and goes back with `give` after its branch is merged; do not remove the slot. After a merge the lead builds the main tree and runs `baseline publish`; a performance task takes its "before" build from `baseline path`.

**One ccache per project**: `/mnt/109313D2109313D2/ccaches/<project>`, 100 GB for this one, chosen by the wrapper in `misc/scripts/ccache_per_project/` from the git common directory (switched on since 2026-12-22; `switch.sh status`). The build queue clears them once a day: what no build has used for 14 days, and the whole cache of a project whose folder is gone.

## Release preflight (before a pull request to `main`)

`webgpu_tests/release_preflight.sh` builds and tests, once, what CI would find out over three hours on GitHub. It takes one pool worktree per build (`worktree_pool.sh take`, given back at the end), runs the builds side by side through `bq run` on CHI with CI's flags (from `linux_builds.yml`; change both together), and prints one summary line per build, with a log for each in its output folder (default `/mnt/109313D2109313D2/temp/preflight/<time>-<commit>`). It tests the commit `HEAD` of the tree it runs in.

| Variant | CI job it stands in for | What runs |
|---|---|---|
| `release` | Template (`template_release`, `production=yes`, tests on through `dev_mode`) | the whole unit suite (`--headless --test`): finds what only a release build shows |
| `double` | Editor with doubles | the whole unit suite |
| `no3d` | Template debug without 3D (`disable_3d=yes`, every module on) | the whole unit suite |
| `minimal` | Minimal template (modules off, everything disabled) | the whole unit suite |
| `sanitizer` | Editor with doubles and GCC sanitizers (`scu_build=yes`, ASan, UBSan, `linker=lld`) | the link, then `--version` |
| `mono` | Editor w/ Mono (`compiledb=yes`) | `--doctool` must change no file (the Linux Mono job's class reference check: a setting with no `ProjectSettings.xml` entry, an undescribed entry), then a clang pass over the `.cpp` files changed since `origin/main` with `-Wconditional-uninitialized -Wsometimes-uninitialized`, which finds most of what MSVC's C4701 does |

Not covered: MSVC, macOS, iOS, Android, the clang and thread sanitizer editors, the C# assemblies, godot-cpp, the GDExtension and project export checks, web templates (`local_ci.sh` and `build-linux.sh` do the web ones).

```bash
webgpu_tests/release_preflight.sh --task <board id>              # everything
webgpu_tests/release_preflight.sh --only release,mono            # some of them
WT_PREFIX=pf- WT_COUNT=6 webgpu_tests/release_preflight.sh       # a pool of its own (../pf-1 to ../pf-6), kept warm between runs
```

With every standing slot taken, use the second form of the pool (`pf-`): each variant then keeps its slot, so the next run is incremental. A cold run is dominated by the sanitizer build (SCU, ASan); after that it is about 40 minutes. A build that fails stops its variant only, the rest finish. Exit status 1 when anything failed. The clang pass leaves out `thirdparty/`, checks a changed header through the `.cpp` next to it, and says how many changed files it could not check (other platforms, disabled modules).

CI side, for the same purpose (task 666): `workflow_dispatch` of `runner.yml` on `webgpu-4.8` (`gh workflow run runner.yml --ref webgpu-4.8`, once the workflow is on `main`) runs the whole matrix and stops short of the draft release; and every build workflow saves its build cache when a job fails or times out, so the rerun starts warm.
