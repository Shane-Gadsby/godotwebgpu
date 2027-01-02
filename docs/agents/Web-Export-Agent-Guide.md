# Web export: agent guide

For coding agents exporting a game to the browser with this fork, and writing game code that must run there. WebGPU Forward+ is the
default target; WebGL 2 (Compatibility) is the fallback. It is complete enough to work from without the human docs.

- **Last checked against:** commit `283b19100ab` (`webgpu-4.8`, 2026-12-22).
- **Checked by:** `docs/agents/tests/check_rendering_guides.sh`: the `gdscript check` blocks run, every name in backticks exists
  (`ClassDB`, `ProjectSettings`, the export plugin's option list), and the defaults in section 12 match the engine.
- **When sources disagree**, trust: the engine and `platform/web/export/export_plugin.cpp`, then `doc/classes`, then this guide, then
  the docs site and wiki.
- Human docs: https://shane-gadsby.github.io/estragon-docs/tutorials/export/exporting_for_web.html,
  https://shane-gadsby.github.io/estragon-docs/tutorials/platform/web/rendering_on_the_web.html and
  https://shane-gadsby.github.io/estragon-docs/tutorials/export/shader_baking.html. Engine notes: `platform/web/CLAUDE.md`,
  `drivers/webgpu/CLAUDE.md`, `servers/rendering/CLAUDE.md`, `webgpu_site/TECHNICAL_REFERENCE.md`, `webgpu_site/FAQ.md`. Traps:
  `webgpu_notes/TASKS.md` §3 (search it, it is 1.4 MB). Tests: `webgpu_tests/CATALOGUE.md`.

## 1. The rules

1. **A Forward+ project exports to WebGPU with no change.** `rendering/renderer/rendering_method.web` defaults to the project's own
   method here (official Godot defaults it to Compatibility). A new project is Forward+, so it needs a WebGPU browser.
2. **A WebGPU template cannot run Compatibility.** A project whose web renderer is Compatibility must be exported with
   `variant/renderer` = **WebGL 2 (Compatibility)** or the export stops with an error. Do not hand-edit around it: the page would
   stay black.
3. **Never judge an export by a software adapter.** A software WebGPU adapter (swiftshader, a headless or CI browser) has fewer than
   48 sampled textures per shader stage, so the engine **silently falls back to Forward Mobile**. Colors, shadows, and every
   Forward+-only feature then differ, and you would be debugging the wrong renderer. Confirm with
   `RenderingServer.get_current_rendering_method()` (section 3) and test on a real GPU (section 8).
4. **A synchronous GPU readback returns nothing on the web.** `Texture2D.get_image()` of a viewport or `Texture2DRD` returns `null`;
   `RenderingDevice.texture_get_data()` and `buffer_get_data()` return an empty array. Use the awaitable and async variants, which
   work on every platform (section 5).
5. **Export from a window, not `--headless`: a WebGPU export that bakes no shaders is refused.** A headless editor has no
   rendering device (nor has a Compatibility one), so the export fails with a non-zero exit code. Setting
   `shader_baker/allow_unbaked=true` in the preset lets it through with a warning; the game then converts shaders in the browser at
   first use (about 5 s to the first frame in a small game, against 1.6 s baked). Do that only for checks, not for a release.
6. **Editor and templates come from the same build.** A baked shader cache is keyed on the shader sources and the converter. Templates
   from another build make the export warn and the game convert in the browser; a template older than the separate shader pack loads
   no baked shaders at all.
7. **Make materials you can create ahead of time into resources.** A material built in a script (`StandardMaterial3D.new()`,
   `Shader.new()`) does not exist at export time, so its shaders are not baked and the browser converts them at first draw (a
   hitch). Save it as a `.tres` and load it.
8. **Do not use `OS.has_environment()` to test for a variable on the web.** It is `true` for every name there, and
   `OS.get_environment()` is empty. Test `OS.get_environment("X") != ""`.
9. **Pick log severity on purpose.** On the web a `WARN_PRINT` is `console.warn`, anything worse is `console.error` with a wasm
   backtrace, which players report as a crash. Behavior that is correct by design belongs in `print_verbose`.

## 2. Exporting

### 2.1 The preset

A Web preset in `export_presets.cfg` (`platform="Web"`). Everything under `[preset.N.options]` below has the default shown; set only
what you change.

```ini
[preset.0]
name="Web"
platform="Web"
runnable=true
export_filter="all_resources"
export_path="build/web/index.html"   ; name the main file index.html: the page expects the other files to match its name

[preset.0.options]
variant/renderer=0                   ; 0 WebGPU, 1 WebGL 2 (Compatibility), 2 WebGPU with WebGL 2 fallback
variant/thread_support=false         ; true needs cross-origin isolation headers on the server (section 4)
variant/extensions_support=false     ; true for GDExtension (also needs the isolation headers)
variant/separate_render_thread=false ; render on a worker; needs thread_support
vram_texture_compression/for_desktop=true
vram_texture_compression/for_mobile=false
vram_texture_compression/separate_packs=true
shader_baker/enabled=true
shader_baker/separate_pack=true
html/canvas_resize_policy=2          ; 0 None, 1 Project, 2 Adaptive
html/focus_canvas_on_start=true
html/fullscreen_on_first_tap=true
progressive_web_app/enabled=false
```

Options that matter, by what they do:

| Option | Default | Meaning |
| --- | --- | --- |
| `variant/renderer` | `0` WebGPU | WebGPU, WebGL 2 (Compatibility), or both with the choice made in the browser |
| `variant/thread_support` | `false` | multithreaded wasm. Needs COOP/COEP headers. Single thread is the preferred default and works on itch.io and Poki |
| `variant/extensions_support` | `false` | the dlink template, for GDExtension. Also needs isolation headers |
| `variant/separate_render_thread` | `false` | with threads: the game renders on a worker. Faster only when the CPU is the limit |
| `vram_texture_compression/for_desktop` | `true` | S3TC/BPTC textures |
| `vram_texture_compression/for_mobile` | `false` | ETC2/ASTC textures. Turn both on for a project that runs on phones too |
| `vram_texture_compression/separate_packs` | `true` | each family in its own `<name>.textures_*.pck`; the page downloads the one the device can sample. No effect on an encrypted export |
| `shader_baker/enabled` | `true` | convert shaders to WGSL at export time (WebGPU builds only) |
| `shader_baker/separate_pack` | `true` | write them to `<name>.shaders.pck`. Off automatically with an encrypted pck |
| `shader_warmup/compile_shaders_while_loading` | `false` | WebGL 2 builds: list the shaders the game uses and compile them as it loads. The export plays the scenes in a small window to make the list (needs a display; a headless export warns and goes on). Only the main scene's first frames are waited for |
| `shader_warmup/wait_for_all_shaders` | `false` | with the above: do not start the game until every listed shader is compiled |
| `rendering/occlusion_culling` | `true` | per-export switch; turn off to drop its CPU cost when little is hidden |
| `html/canvas_resize_policy` | `2` Adaptive | Adaptive matches device pixels and lets stretch settings decide; Project scales the canvas to fit and blurs pixel art |
| `html/fullscreen_on_first_tap` | `true` | touchscreens only |
| `html/start_button/enabled` | `false` | the page waits for a click before starting the engine: fixes audio autoplay and fullscreen, and can preload |
| `threads/emscripten_pool_size` | `8` | browser threads started at load |
| `threads/godot_pool_size` | `4` | engine `WorkerThreadPool` size. Keep it **smaller** than the browser's or the game can deadlock |
| `progressive_web_app/enabled` | `false` | service worker, offline play, home-screen icons |
| `progressive_web_app/ensure_cross_origin_isolation_headers` | `true` | with the PWA on, supplies COOP/COEP when the host cannot, so a threaded export works anywhere |

On WebGL 2 the game also remembers which shader programs it had to compile while it ran (`user://gl_shader_memory.bin`)
and compiles them behind itself at the next start (project setting `rendering/gl_compatibility/remember_shaders`, on by
default; only where the browser has `KHR_parallel_shader_compile`).

Also in the preset: `html/custom_html_shell`, `html/head_include`, `html/export_icon`, `html/orientation`, `html/embed_fullscreen/*`,
`loading_screen/*`, `custom_template/*`, and `html/experimental_virtual_keyboard`.

### 2.2 Templates

The preset picks a template zip by name: `web[_webgl][_dlink][_nothreads]_{debug,release}.zip`.

| Preset | Template |
| --- | --- |
| WebGPU, no threads, no extensions (default) | `web_nothreads_release.zip` |
| WebGPU with threads | `web_release.zip` |
| WebGPU with GDExtension, no threads | `web_dlink_nothreads_release.zip` |
| WebGPU with GDExtension and threads | `web_dlink_release.zip` |
| WebGL 2 | the same names with `web_webgl` in place of `web` |

A WebGPU export carries no WebGL code and a WebGL export carries no WebGPU driver. A fallback export carries both and one `.pck`.
Installing the templates of a release installs all of them. The version string ends in `.webgpu` (`4.8.stable.webgpu`), so fork
templates and official ones sit side by side. The fork's HTML UI module adds about 1.7 MB gzipped to a template, MetaHuman 0.22 MB,
Box3D 0.25 MB; build your own template without a module you do not use if size matters (`webgpu_notes/guide/building.md`).

### 2.3 From the command line

```bash
# A window is required for baking: use a virtual display. A `--headless` export is refused.
xvfb-run -a -s "-screen 0 1920x1080x24" \
  godot --path my_game --rendering-driver vulkan --export-release "Web" build/web/index.html
ls build/web   # index.html  index.js  index.wasm  index.pck  index.shaders.pck  index.shaders_extra.bin  ...
```

A software Vulkan device (lavapipe) is enough for baking. Files written beside `index.html`:

| File | Contents | Loaded |
| --- | --- | --- |
| `<name>.pck` | the game | at start |
| `<name>.shaders.pck` | baked shaders, each file Zstandard-compressed (with separate pack) | with the main pack |
| `<name>.shaders_extra.bin` | shader groups variant pruning deferred (motion vectors, lightmaps, VoxelGI, SDFGI passes) | in the background, the first time a shader in it is needed (never for a game that does not draw one) |
| `<name>.textures_*.pck` | VRAM-compressed textures, one per family | the one the device supports |

While the file is on its way, a Forward+ 3D view that needs the advanced group (TAA turned on at run time, say) is not
drawn: the clear colour shows under the 2D until the file arrives (at most 30 seconds, and not at all if the fetch
fails), rather than the page freezing to compile it.

Variant pruning (`shader_baker/variant_pruning`) defers the advanced Forward+ group unless the project uses TAA, FSR 2,
`LightmapGI`, `VoxelGI`, SDFGI, subsurface scattering, camera motion blur, or a compositor effect that needs motion vectors. If a
script turns such a feature on in a way the export's scan cannot read, the engine warns once and converts the group in the
browser.

### 2.4 Scene feature textures

The 48 sampled textures a stage may use are shared. A few native-only features (the atmosphere's aerial perspective, cloud shadows,
the weather's wetness mask, cached shadow clipmaps) each add one, so on the web the shader contains each only when the project
uses it. The export scans project settings, scenes, resources, and scripts and sets `rendering/webgpu/scene_feature_textures` for
you. Set it by hand only for a feature switched on in a way the scan cannot see (a GDExtension, a name built from a string).
Symptom of a miss: a sky with no haze, dry surfaces in the rain.

## 3. Choosing and detecting the renderer

| `variant/renderer` | Project renderer | Browser needs |
| --- | --- | --- |
| WebGPU (default) | Forward+ or Mobile | WebGPU |
| WebGL 2 (Compatibility) | Compatibility, whatever the project says | WebGL 2 |
| WebGPU with WebGL 2 fallback | Forward+/Mobile in one build, Compatibility in the other | WebGPU, else WebGL 2 |

**The fallback** runs the WebGPU build only if the browser gives a **hardware** adapter that offers what the engine needs. It runs
WebGL 2 when there is no WebGPU, no adapter, only a software ("fallback") adapter, or the device cannot be created. One console line
names the renderer and the reason, and the page dispatches a `godot-renderer` event on `window`. Force a path with
`?godot_renderer=webgl` or `?godot_renderer=webgpu` on the page address. Make sure the project looks acceptable in Compatibility
before you offer the fallback: VoxelGI, SDFGI, screen-space reflections, AO and indirect lighting, volumetric fog and
`FogVolume`, TAA, FSR 1 and 2, compute shaders, and a `RenderingDevice` do not exist there.

Detect it in the game, never by assumption:

```gdscript check
extends Node
# Put this in an autoload. Prints which renderer really runs and warns about the silent Forward Mobile fallback.


func describe_renderer() -> Dictionary:
	return {
		"driver": RenderingServer.get_current_rendering_driver_name(),  # "webgpu", "opengl3", "vulkan"...
		"method": RenderingServer.get_current_rendering_method(),  # "forward_plus", "mobile", "gl_compatibility"
		"web": OS.has_feature("web"),
		"phone": OS.has_feature("web_android") or OS.has_feature("web_ios"),
		"threads": OS.has_feature("threads"),
	}


func _ready() -> void:
	var info := describe_renderer()
	print("renderer: ", info)
	if info.web and info.driver == "webgpu" and info.method != "forward_plus" and ProjectSettings.get_setting("rendering/renderer/rendering_method") == "forward_plus":
		push_warning("This project asks for Forward+ but runs %s: a software adapter or fewer than 48 sampled textures per stage." % info.method)


func check() -> String:
	var info := describe_renderer()
	return "" if info.has("method") and info.has("driver") else "describe_renderer is missing keys"
```

In a custom HTML shell the same is available from the engine object's `getRenderingDriver()` method and the `godot-renderer` event.

## 4. Serving the export

- **WebGPU needs a secure context:** HTTPS or `localhost`/`127.0.0.1`. A page opened from `file://` or a LAN IP over HTTP has no
  `navigator.gpu`. The same holds for Screen Wake Lock, clipboard, and others.
- **A threaded export** (`variant/thread_support`, `variant/extensions_support`) needs `SharedArrayBuffer`, so the server must send
  `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp`. That rules out third-party embeds on
  the page. The PWA option can supply the headers through a service worker.
- WebGPU alone **does not** need those headers. Single thread is the default and is more compatible.
- Serve `.wasm` with the content type application/wasm and enable gzip or brotli for `.wasm`, `.js`, `.pck`.
- A local test server with the headers, for threaded exports:

```bash
python3 - <<'PY'
import http.server, functools
class H(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        super().end_headers()
http.server.ThreadingHTTPServer(("127.0.0.1", 8060), functools.partial(H, directory="build/web")).serve_forever()
PY
```

## 5. Reading GPU data back

The browser hands GPU data to the page only between frames. So on the web a synchronous read returns nothing the first time, and a
copy a frame or more old afterward. A project that never reads back is not affected. One that was tested on a desktop can break
without an error, because native platforms answer at once.

| Call | On the web |
| --- | --- |
| `Texture2D.get_image()` on a viewport, `ViewportTexture`, `Texture2DRD` | `null` |
| `RenderingDevice.texture_get_data()`, `RenderingDevice.buffer_get_data()` | empty array |
| `Mesh.surface_get_arrays()` on `ArrayMesh`/`ImmediateMesh`, `MultiMesh.buffer`, `GPUParticles3D.capture_aabb()` | empty on the first call |
| `Input.set_custom_mouse_cursor()` from an `ImageTexture` | works; appears a few frames later |

Use the asynchronous ones everywhere, so the same code runs natively and in the browser:

```gdscript check
extends Node
# Save a screenshot the portable way. The image arrives a few frames later, on the main thread, never from inside the call.


func save_screenshot(path: String = "user://screenshot.png") -> void:
	var image: Image = await get_viewport().get_texture().get_image_awaitable()
	if image:  # null only if the texture is invalid, freed before the pixels arrive, or the read failed
		image.save_png(path)


func save_screenshot_callback(path: String = "user://screenshot.png") -> void:
	get_viewport().get_texture().get_image_async(
		func(image: Image) -> void:
			if image:
				image.save_png(path)
	)


func check() -> String:
	return "" if Texture2D.new().has_method("get_image_awaitable") and Texture2D.new().has_method("get_image_async") else "missing readback methods"
```

- The image is what was drawn in the frame you called in, even from `_ready()`. Several requests finish in the order made.
- For a `RenderingDevice` texture or buffer use `RenderingDevice.texture_get_data_async()` and `buffer_get_data_async()`; on the web
  their callbacks wait for the data and always receive it, a frame later than natively.
- A debug export prints one warning per texture or buffer on the first empty synchronous read, naming the async method. Release
  exports print nothing.
- A synchronous `buffer_get_data()` or `texture_get_data()` returning empty **means "no data yet"**, never "the GPU holds zeros".
- `Sprite2D.create_light_occluder_from_alpha()` and anything else that reads a texture's pixels hits this on the web.
- GPU timing: `RenderingServer.viewport_set_measure_render_time(rid, true)` then `RenderingServer.viewport_get_measured_render_time_gpu(rid)`
  works when the browser offers the `timestamp-query` feature, and describes a frame a few frames old. It reads 0 without it.

## 6. What behaves differently on the web

| Area | On the web |
| --- | --- |
| Renderer | Forward+ or Mobile through WebGPU; Compatibility through WebGL 2. Forward+ needs 48 sampled textures per stage or the engine runs Mobile |
| Audio | Sound plays as **Sample** by default (`audio/general/default_playback_type.web`): the engine renders each sound once and Web Audio plays it. No `AudioEffect` on buses, no reverb or Doppler from Godot's effects, no procedural audio (`AudioStreamGenerator`), positional audio may be approximate. `AudioStreamPlayer.playback_type` set to `AudioServer.PLAYBACK_TYPE_STREAM` on one player (or the project setting) gives the full mixer at higher latency, lowest with threads |
| Autoplay | Browsers block audio until a user gesture. Use the **Start Button** export option, or a "click to start" screen |
| Fullscreen and mouse capture | Only allowed from inside an input event handler (`_input`, `_unhandled_input`), not from `Input` polling. The project setting for fullscreen does not work unless the engine starts from a click: use the Start Button |
| Threads | `variant/thread_support` off means no code runs in parallel and no low-latency Stream audio. Test thread-based code with threads off |
| Background tabs | The browser pauses `_process` and `_physics_process` in a hidden tab. A networked game can time out |
| Persistence | `user://` is IndexedDB. It does not persist in private browsing or with cookies blocked, and in an iframe needs third-party cookies. `OS.is_userfs_persistent()` can give false positives |
| Environment variables | `OS.has_environment()` is `true` for every name; `OS.get_environment()` is empty |
| Feature tags | `web`, `wasm32`, `threads` or `nothreads`, `web_extensions` or `web_noextensions`, and the host: `web_android`, `web_ios`, `web_linuxbsd`, `web_macos`, `web_windows`. **There is no `mobile` tag in a browser**: a `.mobile` project-setting override never applies, use `.web_android` and `.web_ios` |
| MSAA | 1x and 4x only; 2x and 8x run as 4x |
| Wireframe | draws solid triangles |
| HDR output | the canvas is 8-bit sRGB |
| XR, variable rate shading | not available |
| Sampler border color, alpha to one, image atomics, subgroup operations | not available (clamp-to-edge, ignored, SDFGI slightly less exact, not in custom shaders) |
| Texture formats | RGB8, RGB16F, RGB32F, and luminance formats are expanded to 4 components on load |
| Texture arrays | each element takes one of the stage's sampled-texture slots. An array that does not fit reads element 0 for the rest and warns once naming the shader |
| Point size | emulated: each point is drawn as a quad |
| Lost GPU device | the page must be reloaded. The default page shows a Reload button; a custom shell can use `onWebGPUDeviceLost` |
| Native-only features | see section 7 |
| C# | cannot be exported to the web, as in official Godot |

## 7. Features that need native Vulkan

These exist as settings and nodes and the project still runs, but the feature falls back or does nothing. The export scans for them
and prints one warning for each it finds, naming where.

| Feature | On the web |
| --- | --- |
| Hardware ray tracing (`rendering/raytracing/*`) | needs ray queries, which WebGPU lacks. The viewport uses the Environment's SSAO, SSIL, SSR, and shadow maps |
| NVIDIA DLSS | renders with FSR 2 at the same quality's resolution. Not in released builds at all (NVIDIA's license) |
| FSR 3 upscaling | needs 32-bit image atomics: renders with FSR 2. Frame generation does nothing |
| Virtual geometry | draws as ordinary meshes at full detail, and still exports its data. For a web-only project turn off the `generate/virtual_geometry` import option to save download size |
| GPU-driven culling | CPU culling is used |
| Low latency mode, async compute | no effect |
| Streaming upload pacing | works only with thread support |
| Software ray tracing | **not built**; it is a design (`webgpu_site/RAY_TRACING_DESIGN.md`) |

Only the atmosphere, clouds, weather, water, and 2D global illumination features run **on** WebGPU Forward+; see the other guides.

## 8. Testing an export on a real GPU

Everything depends on the adapter, so check it first.

1. **Serve over localhost** (section 4). Opening `about:blank` or a `file://` page gives no `navigator.gpu`.
2. **Launch system Chrome headed, on the real adapter.** Playwright's bundled Chromium and any headless launch give only the
   swiftshader adapter: Forward Mobile, a device lost at the first canvas present, 1 to 2 fps. Use the repo's helper rather than
   hand-writing flags:

```js
// webgpu_tests/lib/launch.mjs is the one place a test gets its browser. 'real' = system Chrome, headed, Vulkan flags.
import { launchChrome } from '../lib/launch.mjs';
const browser = await launchChrome({ mode: 'real' });
// The flags it sets, for any other tool: --enable-unsafe-webgpu --enable-features=Vulkan --use-vulkan --ignore-gpu-blocklist,
// the executable /usr/bin/google-chrome-stable, headless: false, and Playwright's --enable-unsafe-swiftshader removed.
```

   On a machine with no display wrap the run in `xvfb-run -a` (Chrome keeps the GPU and composites). Firefox needs
   `webgpu_tests/scene_smoketest/firefox_prefs.mjs`: `dom.webgpu.enabled`, `gfx.webgpu.ignore-blocklist`, and the Vulkan backend;
   it cannot composite WebGPU under Xvfb, so pixel checks skip there. In a normal desktop Chrome on Linux start it with
   `--enable-unsafe-webgpu --enable-features=Vulkan`.
3. **Verify the adapter before trusting a number.** In the page: `const a = await navigator.gpu.requestAdapter();` then
   `a.info.isFallbackAdapter` must be `false`, `a.limits.maxSampledTexturesPerShaderStage` must be 48 or more, and the vendor must be
   your GPU's. Then, in the game, `RenderingServer.get_current_rendering_method()` must say `forward_plus`.
4. **Read the console.** A good load prints how many shaders were baked (`baked: N, translated: 0`). `translated` above 0 means the
   baker missed something.
5. **Pictures and video.** Capture a screenshot of each variant for A/B and a video for anything over time. For a specific
   reported bug against a real project, follow `webgpu_tests/screenshot_comparison/LIVE_REPRO_METHODOLOGY.md` (scratch copy,
   native Vulkan capture, WebGPU capture, export freshness) instead of improvising.
6. **Never rerun a stale export.** `webgpu_tests/scene_smoketest/run_scenes.mjs --export-only` needs `GODOT_EDITOR_BIN` and
   `GODOT_TEMPLATE_ZIP` or it exports with whatever it finds. The editor and the template must be the same commit.
7. **A scratch project needs `rendering/renderer/rendering_method.web="forward_plus"`** (a project created by an old script may
   carry Compatibility there).

The repository's own tiers: `./webgpu_tests/local_ci.sh --quick` (shader corpus and scene smoketest), `webgpu_tests/CATALOGUE.md`
for a feature's tier.

## 9. Performance on the web

- **Start with the 3D pixel count.** On a phone GPU the frame time follows `rendering/scaling_3d/scale` almost exactly (0.75 gives
  30 fps, 0.5 gives 60 in a measured Forward+ scene). FSR 1.0 undoes the gain on a phone (its passes cost 7 ms at 1080p output); use
  bilinear below 1.0. Put the phone settings in `.web_android` and `.web_ios` overrides.
- **Cheaper shadows** (2048 shadow maps, soft filter quality 1) buy about 10 percent on a phone. A cheaper depth of field buys 4:
  its cost is full-resolution bandwidth, not sample count.
- **The debug vs release template, dlink, threads, and the separate render thread do not change a GPU-bound phone.** Threads and the
  render thread help when the CPU is the limit.
- **Time to first frame:** keep shader baking on, keep the shader pack separate, put materials in resources, and keep the project's
  textures VRAM-compressed. The first frame uses few of the renderer's compute pipelines; the rest compile in the background, so an
  effect switched on later can hitch once. On Forward+ a viewport's first 3D frame waits (at most 30 s) for the scene's background
  pipelines while the 2D keeps drawing, so 2D can be on screen before 3D. `UPDATE_ONCE` viewports, and frames somebody awaits with
  `frame_post_draw`, do not wait.
- **WebGL 2 stalls on first draw** because it cannot take precompiled shaders. For a WebGL 2 export, `Shader Warmup > Compile Shaders
  While Loading` moves them to the loading screen (off by default; it records the scenes in a small second editor window, so the
  exporting machine needs a display and OpenGL).
- A feature that is unused costs nothing: shader code for it is compiled out, not branched around.
- **Measuring with Chrome's frame-rate limit off** (`--disable-gpu-vsync --disable-frame-rate-limit`): report frames per second and GPU
  milliseconds only. The page runs ahead of the card, about 30 frames queue up, then Chrome blocks it until they are drawn, so
  `requestAnimationFrame` shows a median of 4 ms and a p99 of 300 ms, and neither is real. Judge stutter with the limit on, on a display
  with a real refresh rate (a hidden Xvfb display gives about 15 fps with it on).
- A performance problem you find in passing becomes a board task with numbers and a way to reproduce it.

## 10. Traps

- **"It looks wrong in the browser" is usually the renderer.** Print `get_current_rendering_method()` first.
- **A threaded export that just hangs on load** is missing the COOP/COEP headers. Look in the browser console for a `SharedArrayBuffer` or cross-origin isolation error.
- **A black canvas** with a Compatibility project and a WebGPU template: choose `variant/renderer` = WebGL 2.
- **Do not rename exported files.** The page expects `index.js`, `index.wasm`, `index.pck` beside `index.html`.
- **Thread-based code that works natively may not work in a single-threaded export** (the default). Test with threads off.
- **A 2D `get_image()` on the first frame is empty.** Await `get_image_awaitable()` instead.
- **Custom mouse cursor from a viewport texture** needs a few frames before it shows.
- **Do not add `--verbose` to a release to diagnose it** without removing it again: `print_verbose` output is the way to see
  state-of-the-world messages, and it needs `--verbose` in `GODOT_CONFIG['args']` in the HTML.
- **A web export of this fork is experimental WebGPU**: the editor reminds you each export. Check the browsers you target:
  Chrome and Edge desktop and Chrome on Android are supported, Firefox desktop is supported, Safari is untested, Firefox on Android
  has no WebGPU. On Linux Chrome may need `--enable-unsafe-webgpu --enable-features=Vulkan`.

## 11. Browser requirements

| Browser | WebGPU export |
| --- | --- |
| Chrome, Edge, desktop | supported |
| Firefox, desktop | supported |
| Chrome, Android | supported; heavy Forward+ scenes are limited by the phone's GPU, lower the 3D scale |
| Safari, macOS, and iOS | not tested |
| Firefox, Android | not supported |

A browser without WebGPU shows a message listing WebGPU among the missing features on a **WebGPU** export; use the fallback renderer
to serve those browsers a WebGL 2 build. WebGL 2 works in every browser that has it (Safari has quirks; prefer Chromium or Firefox).

## 12. API index and defaults

Classes: `RenderingServer`, `RenderingDevice`, `Texture2D`, `OS`, `Input`, `DisplayServer`, `AudioServer`, `AudioStreamPlayer`,
`ProjectSettings`.

Engine-side defaults, compared by the checker:

```defaults
rendering/renderer/rendering_method.web = "forward_plus"
rendering/rendering_device/driver.web = "webgpu"
```

Web export option defaults, compared with `platform/web/export/export_plugin.cpp` by the checker:

```exportdefaults
variant/extensions_support = false
variant/thread_support = false
variant/separate_render_thread = false
vram_texture_compression/for_desktop = true
vram_texture_compression/for_mobile = false
vram_texture_compression/separate_packs = true
rendering/occlusion_culling = true
html/canvas_resize_policy = 2
html/focus_canvas_on_start = true
html/fullscreen_on_first_tap = true
progressive_web_app/enabled = false
progressive_web_app/ensure_cross_origin_isolation_headers = true
threads/emscripten_pool_size = 8
threads/godot_pool_size = 4
```

## 13. Where to read more

- `platform/web/CLAUDE.md` (Sample audio driver, logging), `drivers/webgpu/CLAUDE.md` (driver rules),
  `webgpu_notes/guide/building.md` (building templates, Emscripten, dlink, the bake), `webgpu_notes/TASKS.md` §3 traps.
- Docs site: `tutorials/export/exporting_for_web.rst`, `tutorials/platform/web/rendering_on_the_web.rst`,
  `tutorials/export/shader_baking.rst`, `tutorials/platform/web/web_loading_screen.rst`, `tutorials/audio/audio_web_playback.rst`,
  `tutorials/rendering/asynchronous_readback.rst`, `tutorials/shaders/writing_shaders_for_webgpu.rst`.
- Tests: `webgpu_tests/CATALOGUE.md`, `webgpu_tests/lib/launch.mjs`, `webgpu_tests/scene_smoketest/`, `webgpu_tests/async_readback/`,
  `webgpu_tests/web_audio/`.
