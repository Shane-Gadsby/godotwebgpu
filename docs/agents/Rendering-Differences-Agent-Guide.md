# Rendering differences from official Godot: agent guide

For coding agents making a game with this fork who need to know what its 3D and 2D rendering does that official Godot 4.8 does not,
what it cannot do, and what to do about it. It is a map: each area gives the decision and the exact API, and points to the guide or
doc that goes deeper. It covers Forward+ on the web, ray tracing, DLSS and FSR 3, virtual geometry, and the other GPU-driven features,
dynamic resolution, spatial audio, and performance. Keep to what you can act on.

- **Last checked against:** commit `283b19100ab` (`webgpu-4.8`, 2026-12-22).
- **Checked by:** `docs/agents/tests/check_rendering_guides.sh`: the `gdscript check` block runs, every name in backticks exists, and
  the defaults in section 12 match the engine.
- **Other guides:** exporting and browser behavior in `Web-Export-Agent-Guide.md`; 2D lights in `2D-Lighting-Agent-Guide.md`; sea,
  terrain, weather, and sky in `Water-Terrain-Weather-Agent-Guide.md`.
- Human docs: https://shane-gadsby.github.io/estragon-docs/about/differences_from_official_godot.html (the full list),
  `tutorials/platform/web/rendering_on_the_web.html`, `tutorials/3d/dlss_and_fsr3.html`, `tutorials/3d/hardware_raytracing.html`,
  `tutorials/audio/spatial_audio.html`. Design docs: `webgpu_site/ARCHITECTURE_AND_DESIGN.md`, `webgpu_site/RAY_TRACING_DESIGN.md`,
  `webgpu_site/SPATIAL_AUDIO_DESIGN.md`, `webgpu_site/PERFORMANCE_AND_OPTIMIZATION.md`, `webgpu_site/CORRECTNESS_AND_COMPATIBILITY.md`.

## 1. The rules

1. **Ask the engine what it supports; never assume.** Every optional feature has a `RenderingServer.is_*_supported()` method (section
   2). A project that uses an unsupported feature still runs: the feature falls back or does nothing, with no error. Offer the
   option in a menu only when the method says `true`.
2. **Forward+ is the target on every platform, including the web.** Do not recommend the Mobile or Compatibility renderer to fix a
   look. The Mobile renderer appears only as a diagnosis (a software adapter has fewer than 48 sampled textures per stage and the
   engine drops to it silently).
3. **Judge a rendering change by parity with native Vulkan**, not by "the picture changed": same scene, same settings, native
   Vulkan against the web export, compared numerically. The repo's tool is `run_forward_plus.mjs --parity`
   (`webgpu_tests/forward_plus/`).
4. **A feature you do not use costs nothing.** Shader code for a native-only feature is compiled out of the web shaders rather than
   branched around (a uniform branch still cost about 5 percent of a pass on a phone GPU).
5. **A physics change is compared with Jolt and GodotPhysics3D too**, because the default 3D engine here is Box3D.
6. **Do not spend a frame budget you have not measured.** On a phone the GPU is the limit (section 9); on a desktop the browser's
   CPU side is.

## 2. What to ask, and the answer on each renderer

| Capability | Ask | Forward+ native (Vulkan) | Forward+ web (WebGPU) | Mobile | Compatibility |
| --- | --- | --- | --- | --- | --- |
| Hardware ray tracing | `RenderingServer.is_raytracing_supported()`, `Viewport.is_raytracing_supported()` | RTX-class GPUs with ray queries | no | no | no |
| DLSS | `RenderingServer.is_dlss_supported()` | only in builds you make with NVIDIA's SDK (exports: below) | no (FSR 2 used) | no | no |
| FSR 3 upscaling, frame generation | `is_fsr3_supported()`, `is_fsr3_frame_generation_supported()` | yes (frame generation on Vulkan) | no (FSR 2 used) | no | no |
| Virtual geometry | `is_virtual_geometry_supported()` | Vulkan, with multi-draw-indirect count | no (full-detail meshes) | no | no |
| GPU-driven culling | `is_gpu_driven_supported()` | yes | no (CPU culling) | no | no |
| Low latency mode, async compute | `is_low_latency_supported()`, `is_async_compute_supported()` | yes (Vulkan) | no effect | no | no |
| Cached shadow clipmaps | `is_shadow_clipmap_supported()` | yes | yes if the project uses them (Ultra becomes High; every level becomes Low on phones) | cascades | cascades |
| 3D particle lights | `is_particle_lights_supported()` | yes | yes | no effect | no effect |
| Physical atmosphere, clouds, wet surfaces, water | `is_atmosphere_supported()`, `is_volumetric_clouds_supported()`, `is_weather_supported()`, `is_water_supported()` | yes | yes | no (flat water plane) | no |
| Terrain | `is_terrain_supported()` | yes | yes | draws, untested | draws, untested |
| 2D global illumination | (no query; see the 2D guide) | yes | yes | yes (not phones by default) | yes (not phones by default; needs float color buffers) |

A software WebGPU adapter runs Mobile, so everything in the Forward+ rows reads "no" there.

```gdscript check
extends Node
# One capability report. Put it in an autoload and drive your graphics menu from it.


func capabilities() -> Dictionary:
	return {
		"method": RenderingServer.get_current_rendering_method(),
		"driver": RenderingServer.get_current_rendering_driver_name(),
		"raytracing": RenderingServer.is_raytracing_supported(),
		"dlss": RenderingServer.is_dlss_supported(),
		"fsr3": RenderingServer.is_fsr3_supported(),
		"virtual_geometry": RenderingServer.is_virtual_geometry_supported(),
		"gpu_driven": RenderingServer.is_gpu_driven_supported(),
		"water": RenderingServer.is_water_supported(),
		"atmosphere": RenderingServer.is_atmosphere_supported(),
		"hrtf": AudioServer.is_hrtf_supported(),
		"occlusion": AudioServer.is_occlusion_supported(),
		"reverb": AudioServer.is_reverb_supported(),
	}


# Pick an upscaler with the fallbacks the engine would otherwise make silently, so the menu shows what you really get.
func choose_upscaler(viewport: Viewport) -> String:
	if RenderingServer.is_dlss_supported():
		viewport.scaling_3d_mode = Viewport.SCALING_3D_MODE_DLSS
		viewport.dlss_quality = Viewport.DLSS_QUALITY_BALANCED
		return "dlss"
	if RenderingServer.is_fsr3_supported():
		viewport.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR3
		viewport.fsr3_quality = Viewport.FSR3_QUALITY_BALANCED
		return "fsr3"
	if RenderingServer.get_current_rendering_method() == "forward_plus":
		viewport.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR2  # runs on WebGPU too
		viewport.scaling_3d_scale = 0.67
		return "fsr2"
	viewport.scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
	viewport.scaling_3d_scale = 0.75
	return "bilinear"


func enable_raytracing(viewport: Viewport, quality: Viewport.RaytracingQuality) -> bool:
	if not viewport.is_raytracing_supported():
		return false  # the setting would be accepted and ignored; the raster effect runs
	viewport.raytracing_shadows = quality
	viewport.raytracing_ambient_occlusion = quality
	viewport.raytracing_reflections = quality
	return true


func check() -> String:
	var caps := capabilities()
	if not caps.has("method") or not caps.has("hrtf"):
		return "capabilities() is missing keys"
	var vp := SubViewport.new()
	add_child(vp)
	var chosen := choose_upscaler(vp)
	vp.queue_free()
	return "" if chosen != "" else "no upscaler chosen"
```

## 3. Forward+ on the web

- **It is the default and needs no change to your project** (`rendering/renderer/rendering_method.web` follows the project's method).
  It needs a browser with WebGPU and a real GPU adapter with at least 48 sampled textures per shader stage; the page asks the browser
  for the high-performance GPU and as many textures per stage as the adapter offers.
- **MSAA is 1x and 4x only** (2x and 8x run as 4x). Wireframe draws solid. The canvas is 8-bit sRGB (no HDR output). No XR, no variable
  rate shading, no image atomics (SDFGI voxelization is slightly less exact), no subgroup operations in custom shaders, no sampler
  border color. A texture array uses one of the stage's 48 slots per element.
- **Custom shaders:** the Godot shading language compiles unchanged. `POINT_SIZE` draws each point as a quad. Arrays of textures
  (`uniform sampler2D t[4]`) work to the stage limit. See `tutorials/shaders/writing_shaders_for_webgpu.rst`.
- **Everything else about the web** (readback, audio, threads, templates, serving, testing on a real GPU) is in
  `Web-Export-Agent-Guide.md`.

## 4. Ray tracing

| What | Status |
| --- | --- |
| **Hardware ray tracing** (shadows, ambient occlusion, reflections, global illumination) | **Built, native only.** Forward+ on Vulkan with a GPU that has `VK_KHR_ray_query`. Off by default. Never on the web (WebGPU has no ray queries), Mobile, Compatibility, or XR |
| **Software (BVH compute) ray tracing for the web** | **Not built.** `webgpu_site/RAY_TRACING_DESIGN.md` is a design with measurements (desktop 1.9 to 2.3 billion incoherent rays per second, a Razr 60 phone 19 million, so desktop-only and opt-in). The first tier would be RT ambient occlusion and shadows. Do not promise it and do not write code that depends on it |
| **Path tracing** | Design only (`RAY_TRACING_DESIGN.md` §7), saved for later |

Hardware effects, each an independent switch that replaces the raster effect while on:

| Effect | Replaces | Needs on the Environment | Project setting |
| --- | --- | --- | --- |
| shadows | shadow maps for opaque surfaces | nothing | `rendering/raytracing/shadows/quality` |
| ambient occlusion | SSAO | `Environment.ssao_enabled` | `rendering/raytracing/ambient_occlusion/quality` |
| reflections | SSR | `Environment.ssr_enabled` | `rendering/raytracing/reflections/quality` |
| global illumination | SSIL | `Environment.ssil_enabled` | `rendering/raytracing/global_illumination/quality` |

Set per viewport with `Viewport.raytracing_shadows`, `raytracing_ambient_occlusion`, `raytracing_reflections`,
`raytracing_global_illumination`, or `Viewport.set_raytracing_quality()`. Values: `Viewport.RAYTRACING_QUALITY_OFF` (default),
`_LOW` (one ray per pixel), `_MEDIUM`, `_HIGH`, `_ULTRA` (4 to 8 rays). Plan it for the high end of your graphics options. A web
export warns for each ray tracing setting the project uses. 3D particles can also be ray traced (`raytraced_particles.rst`).

Surfaces the camera cannot see get sky light only where the sky can be seen from them, so closed rooms stay dark
off screen. Two project settings:

- `rendering/raytracing/global_illumination/environment_rays` (default 0, two sky rays a pixel; 1, every hit): high
  quality only, costs more for a little less noise.
- `rendering/raytracing/world_radiance_cache` (default `false`, experimental): adds further bounces off screen and
  fixes dim mirrors, for 32 MiB a viewport. Mirrors can look mottled and windowless rooms come out too bright.

## 5. DLSS and FSR 3

Official Godot has nearest, bilinear, FSR 1, and FSR 2.2. This fork adds FSR 3.1 and DLSS. All are temporal: they replace TAA,
cannot be combined with 3D MSAA, need motion vectors (the renderer stores them while one is on), and at scale 1.0 act as
antialiasing (Native AA, DLAA).

| | FSR 2.2 | FSR 3.1 | DLSS |
| --- | --- | --- | --- |
| GPU | any that runs Forward+ | any with 32-bit image atomics | NVIDIA RTX |
| Drivers | Vulkan, D3D12, Metal, WebGPU | Vulkan, D3D12, Metal | Vulkan on x86_64 Linux and Windows |
| In released builds | yes | yes | **no** (NVIDIA's license: you add it when compiling the editor) |
| Frame generation | no | yes, on Vulkan: `Viewport.fsr3_frame_generation` | yes, RTX 40 and newer: `Viewport.dlss_frame_generation` |
| Selected by | `Viewport.SCALING_3D_MODE_FSR2` | `Viewport.SCALING_3D_MODE_FSR3`, quality `Viewport.fsr3_quality` | `Viewport.SCALING_3D_MODE_DLSS`, quality `Viewport.dlss_quality` |

- The quality level fixes the render resolution, so `Viewport.scaling_3d_scale` does not apply while FSR 3 or DLSS is in use.
  `Viewport.fsr_sharpness` (0.2) sets sharpening. Quality enums: `Viewport.FSR3_QUALITY_NATIVE_AA`, `_QUALITY`, `_BALANCED`,
  `_PERFORMANCE`, `_ULTRA_PERFORMANCE`; `Viewport.DLSS_QUALITY_DLAA`, `_QUALITY`, `_BALANCED`, `_PERFORMANCE`, `_ULTRA_PERFORMANCE`.
- **Shipping DLSS in your own game** (Linux and Windows x86_64): `install_dlss.py --accept-nvidia-license` (add
  `--platform windows` on Linux for Windows games), build the DLSS templates (`./build-linux.sh --dlss-templates` for Linux,
  `--dlss-windows-templates` for Windows cross-built from Linux, `build-windows.ps1 -DlssTemplates` on Windows), then turn
  on the export preset's `dlss/enabled` (off by default). On, the export uses the `linux_<release|debug>.x86_64.dlss` or
  `windows_<release|debug>_x86_64.dlss.exe` template and copies NVIDIA's libraries and licence text, and fails if any is
  missing. Off, no NVIDIA file is exported. DLSS runs on the Vulkan driver only, so a Windows project must not ask for
  Direct3D 12. NVIDIA's licence applies to the game (notify them before a commercial release, attribution, EULA terms).
- DLSS Ray Reconstruction (`Viewport.dlss_ray_reconstruction`) replaces the denoiser of the hardware ray traced effects.
- **On the web** a viewport that asks for FSR 3 or DLSS renders with FSR 2 at the same quality's resolution, and frame generation
  does nothing. In Mobile and Compatibility such a viewport renders with bilinear scaling.
- A Compatibility renderer ignores TAA, FSR 1, and FSR 2 (bilinear).
- With FSR 2 or FSR 3 (Forward+, opaque viewport), alpha antialiasing on Alpha Scissor or Alpha Hash materials is drawn as a
  plain cut-out the upscaler antialiases, so foliage does not flicker.
  `rendering/scaling_3d/fsr3_accumulation_added_per_frame` defaults to 1.0 (AMD: 0.333).
- FSR 2 with `rendering/scaling_3d/history_scale` 2.0 leaves a trail for a few frames behind things moving across foliage or
  hair (FSR 2's own; FSR 3's is far smaller).
- GTAO (`rendering/environment/ssao/method`) has `ssao/bent_normals` and `ssao/visibility_bitmask`, both off, small gain.
- Frame generation holds each real frame back half a frame time: turn on low latency mode with it (`rendering/low_latency/mode`).

## 6. Virtual geometry, GPU-driven culling, and the other native-only GPU features

- **Virtual geometry** draws very dense meshes (scans, sculpts, kit-bashed props) with a triangle count that follows the screen:
  clusters with simplified versions, picked on the GPU. Make it from the scene importer's **Generate > Virtual Geometry** option or
  `ArrayMesh.generate_virtual_geometry()`. Native Forward+ on Vulkan only. Anywhere else the mesh draws normally with every
  triangle, so the project still runs; a **web-only project should turn the import option off**, or the data still ships. Settings:
  `rendering/virtual_geometry/enabled` (true), `Viewport.virtual_geometry_enabled`, `Viewport.virtual_geometry_error_threshold`
  (1.0 pixel).
- **GPU-driven culling** (`Viewport.gpu_driven_enabled`, `rendering/gpu_driven/enabled`, off): the GPU culls every instance of a
  batch into a multi-draw-indirect command. It helps scenes with a lot of hidden geometry (a city from a street) and big
  `MultiMesh`es (every instance gets its own test). It does not take work off the CPU for many `MeshInstance3D` nodes. Native only.
- **Cached shadow clipmaps** (`Viewport.shadow_clipmap_quality`, default off) replace the four cascades of the first shadow-casting
  `DirectionalLight3D`. Forward+; on the web Ultra is made High and on phones every level is Low (memory).
- **Low latency mode**, **async compute**: Vulkan only, nothing on the web.
- **Dynamic 3D resolution** (`Viewport.scaling_3d_dynamic`, off) holds `scaling_3d_dynamic_target_fps` (60) by moving the scale
  between `scaling_3d_dynamic_min_scale` (0.5) and `_max_scale` (1.0) in `scaling_3d_dynamic_step` (0.05) steps; 2D and UI stay full
  resolution. It works on every renderer and the web (upscalers other than bilinear need Forward+). It lowers the scale only when
  resolution is the problem. Read `Viewport.get_scaling_3d_dynamic_state()`.
- **Camera effects and color grading** (lens and bokeh, film grain, white balance, autofocus, look-up tables, custom tonemapper): see
  `tutorials/3d/camera_effects` and `color_grading.rst`; `.cube` LUTs are in `Water-Terrain-Weather-Agent-Guide.md` section 7.

## 7. Spatial audio

Built and shipped (`webgpu_site/SPATIAL_AUDIO_DESIGN.md`; status in `webgpu_notes/TASKS.md` §2.69): HRTF panning, dynamic occlusion,
path-traced reverb with per-room zones. All three are off by default, independent, work natively and in web exports, and sound the
same with Sample and Stream playback. They apply to `AudioStreamPlayer3D` only (not 2D or non-positional players). Occlusion and
reverb cast rays through your physics colliders, so they need a 3D physics engine that can raycast (everything but Dummy).

```gdscript
func apply_audio_options() -> void:
	if AudioServer.is_hrtf_supported():
		AudioServer.hrtf_enabled = true  # headphones, stereo output only
		AudioServer.hrtf_quality = AudioServer.HRTF_QUALITY_MEDIUM
	if AudioServer.is_occlusion_supported():
		AudioServer.occlusion_enabled = true
		AudioServer.occlusion_quality = AudioServer.OCCLUSION_QUALITY_MEDIUM
	if AudioServer.is_reverb_supported():
		AudioServer.reverb_enabled = true
		AudioServer.reverb_quality = AudioServer.REVERB_QUALITY_MEDIUM
		AudioServer.reverb_level_db = -3.0
```

- Project settings that turn them on at start: `audio/general/3d_hrtf`, `audio/general/3d_occlusion`, `audio/general/3d_reverb`. All
  three default to off.
- Opt a player out with `AudioStreamPlayer3D.use_hrtf`, `use_occlusion`, `use_reverb` (a narrator, the player's own footsteps,
  ambience with no place in the world). `AudioStreamPlayer3D.get_reverb_zone()` says which room a sound is in (0 is the listener's).
- Cost: HRTF about 0.1 to 0.2 percent of a core per sound natively, about 1 percent per sound in a web export (it runs on the audio
  thread); low quality roughly halves it. Occlusion is one physics ray per ray per sound per update at about 1 microsecond a ray
  with Box3D, so 33 sounds at high quality use a fraction of a millisecond a frame. Reverb's convolution is 1 to 3 percent of a core.
  Use simple colliders, not detailed meshes. Measure with `AudioServer.get_occlusion_stats()` and `get_reverb_stats()`; lower a
  quality before turning a feature off.
- **Limits:** HRTF needs stereo output (surround keeps its own panning) and `AudioWorklet` on the web. Diffraction
  is on wherever occlusion is (sound goes round corners and through doorways); one cutoff per material (`AudioServer.set_occlusion_layer_material()`
  sets a material per physics layer). Occlusion and reverb have three bands (below 500 Hz, to 2 kHz, above;
  `AcousticMaterial.low_frequency_transmission` and `mid_frequency_absorption`, -1 = same as the other). Early reflections
  are off by default (`audio/general/3d_early_reflections`, `AudioServer.early_reflections_enabled`,
  `audio/acoustics/early_reflections_max_sounds` 16, web 8, `AudioStreamPlayer3D.use_early_reflections`): one bounce only,
  and with reverb on the first 100 ms are counted twice. On the web a bus effect on the reverb
  bus does not reach a Sample-playback sound, because Sample playback runs no bus effects.
- Everything on the web audio side (Sample playback by default, no bus effects, autoplay) is in `Web-Export-Agent-Guide.md`.

## 8. Other defaults that differ

These change what an existing project does with no edit. The full list is `about/differences_from_official_godot.rst`.

| What | Here | Official 4.8 |
| --- | --- | --- |
| Web renderer | `rendering/renderer/rendering_method.web` follows the project's method | Compatibility |
| 2D lights past 15 on an item | keeps the 15 that matter most (`rendering/2d/lighting/light_selection` Importance) | the first 15 in list order |
| Subsurface transmittance | true thickness with cascades, omni and area lights, and works with spot lights; `Light3D.shadow_transmittance_bias` only moves the lookup | the bias is taken off the thickness; spot lights let no light through |
| 3D physics | Box3D | GodotPhysics3D (Jolt for new projects) |
| Export template version | ends in `.webgpu` | |
| `OS.has_environment()` on the web | always `true` | depends on the variable |

Everything else you do not find in `about/differences_from_official_godot.rst` works as in official Godot.

## 9. Performance: what an author can act on

- **GPU-bound on a phone, CPU-bound on a desktop browser.** On a Mali-G615 phone in Chrome (WebGPU, Forward+), 90 percent of the
  frame was GPU time (48.7 ms) and the main thread 29 percent busy; the debug template, dlink, threads, and the separate render
  thread changed nothing.
- **The 3D pixel count is almost the whole cost on a phone.** `rendering/scaling_3d/scale` 0.75 gave 30 fps from 20, 0.66 with cheaper
  shadows and depth of field gave 50, 0.5 gave the display's 60. Use `.web_android` and `.web_ios` setting overrides (a browser has
  no `mobile` tag). Do not use FSR 1 to claw resolution back on a phone: its passes cost 7 ms at 1080p output; bilinear is free.
- **Shadows and depth of field matter less than pixels:** 2048 shadow maps and soft filter quality 1 buy about 10 percent; a cheaper
  bokeh 4 percent (its cost is full-resolution bandwidth).
- **The lighting pass is the BRDF plus shadow taps for every light per pixel.** Fewer shadow-casting lights per pixel beats cheaper
  filtering.
- **First frame:** keep shader baking on and shaders as resources; the first frame loads a small fraction of the shader modules and
  compiles the rest in the background.
- **Unused features:** nothing to turn off; they are compiled out.
- **Measure like this:** timing goes through the build queue (`pb proc media-bench`), never by hand on a shared machine; GPU time per
  pass with `RenderingServer.viewport_get_measured_render_time_gpu()` (see the web guide). A change under about 10 percent needs
  alternating builds, at least four rounds.
- A performance problem you find in passing becomes a board task with numbers and a way to reproduce it.

## 10. Traps

- **The wrong renderer.** The most expensive mistake: a software adapter or fewer than 48 textures runs Mobile. Print
  `RenderingServer.get_current_rendering_method()` and the adapter before comparing anything.
- **`is_*_supported()` can be `true` natively and `false` on the web.** Test on the web export, not in the editor.
- **Virtual geometry data ships to the web** unless the import option is off. A bigger download, no benefit.
- **A hardware-ray-traced look is not a web look.** Judge a project you ship on the web by its web export.
- **DLSS is not in any release.** Do not write a menu that offers it without `is_dlss_supported()`.
- **Frame generation without low latency adds input lag.**
- **A software ray tracing option on the web does not exist.** Do not add `rendering/raytracing/*` and expect it to do anything there.

## 11. Testing a rendering claim

- Native: `bin/godot.linuxbsd.editor.x86_64` under `xvfb-run -a -s "-screen 0 1920x1080x24"`; a `--headless` run draws nothing.
- Web: `webgpu_tests/CATALOGUE.md` finds the tier; `webgpu_tests/forward_plus/run_forward_plus.mjs --parity` compares with native Vulkan;
  `webgpu_tests/screenshot_comparison/LIVE_REPRO_METHODOLOGY.md` for a real project.
- Real GPU, headed system Chrome with the Vulkan flags, never a headless browser (see the web guide section 8).
- Screenshots per variant for a look; a video per variant for anything over time.

## 12. API index and defaults

Classes: `RenderingServer`, `Viewport`, `SubViewport`, `AudioServer`, `AudioStreamPlayer3D`, `Environment`, `ArrayMesh`,
`ProjectSettings`.

```defaults
Viewport.scaling_3d_mode = 0
Viewport.scaling_3d_scale = 1.0
Viewport.fsr_sharpness = 0.2
Viewport.fsr3_quality = 1
Viewport.dlss_quality = 1
Viewport.scaling_3d_dynamic = false
Viewport.scaling_3d_dynamic_target_fps = 60.0
Viewport.scaling_3d_dynamic_min_scale = 0.5
Viewport.raytracing_shadows = 0
Viewport.gpu_driven_enabled = false
Viewport.shadow_clipmap_quality = 0
Viewport.virtual_geometry_enabled = true
AudioStreamPlayer3D.use_hrtf = true
AudioStreamPlayer3D.use_occlusion = true
AudioStreamPlayer3D.use_reverb = true
rendering/scaling_3d/mode = 0
rendering/scaling_3d/fsr3_quality = 1
rendering/raytracing/shadows/quality = 0
rendering/gpu_driven/enabled = false
rendering/virtual_geometry/enabled = true
rendering/low_latency/mode = 0
audio/general/3d_hrtf = false
audio/general/3d_occlusion = false
audio/general/3d_reverb = false
```

## 13. Where to read more

- `about/differences_from_official_godot.rst` (the list), `tutorials/migrating/moving_from_official_godot.rst` (moving a project in
  or out).
- `webgpu_site/FAQ.md`, `ARCHITECTURE_AND_DESIGN.md`, `CORRECTNESS_AND_COMPATIBILITY.md`, `TECHNICAL_REFERENCE.md`.
- `servers/rendering/CLAUDE.md` and `drivers/webgpu/CLAUDE.md` if you change the renderer itself.
