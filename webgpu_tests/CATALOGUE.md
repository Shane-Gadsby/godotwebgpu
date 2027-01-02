# Test catalogue

One entry per tier: what it checks, how to run it, how long it takes. Search it for the folder or feature you changed
(`grep -n -i "<word>" webgpu_tests/CATALOGUE.md`); there is no need to read it through. The testing rule is in the root
`CLAUDE.md`, and the long explanations are in `webgpu_tests/README.md`. A new tier adds its entry here.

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
webgpu_tests/wgsl_text_scan/run_tests.sh <smoke run dir>      # the text scans alone (and needles_test, the one-walk needle search against strstr on the pre-converted ubershaders; limits_test, the texts fitted to a device with 16 inter-stage variables or 16 sampled textures); VALIDATE=1 compiles the rewritten text

# Resource lifecycle / screenshot comparison (standalone, need Playwright):
cd webgpu_tests/resource_lifecycle && node run_tests.mjs
cd webgpu_tests/screenshot_comparison && node screenshot_tests.mjs

# Web audio parity: the Sample-playback driver rendered offline against native AudioServer behavior (no build),
# then native vs web end to end (needs the editor + web templates):
cd webgpu_tests/web_audio && node run_tests.mjs && ./export.sh && node run_e2e.mjs

# Every readback form (sync, async, awaitable; textures, buffers, mesh arrays) natively and on the web, plus the
# debug-only "no data yet" warnings (export.sh debug|release first for the web half):
webgpu_tests/async_readback/run_native.sh && cd webgpu_tests/async_readback && node run_web.mjs --browser chrome

# A quality setting changed at run time (soft shadow filter) rebuilds no ubershader and does not wait for the pipelines
# compiling in the background (RenderingDevice renderers; native Vulkan, needs the editor build and a card, ~1 min):
webgpu_tests/pipeline_stutter/quality_change.sh

# A transparent material gets no colour pipeline for motion vectors or separate specular, which the transparent pass never
# draws, and compiles nothing more when drawn (native Vulkan, needs the editor build and a card, under a minute):
webgpu_tests/pipeline_stutter/transparent_variants.sh

# A threaded load of 100 materials with sub-threads while a window draws finishes, and does not deadlock the worker
# pool (ShaderRD from pool threads; native Vulkan, needs the editor build and a card, ~4 min):
webgpu_tests/pipeline_stutter/sub_threads_load.sh

# A material and its shader freed while a thread waits for that mesh's pipelines do not crash (native Vulkan, needs the
# editor build and a card, under a minute). The waiting itself has doctests: *[PipelineCompilation]*.
webgpu_tests/pipeline_stutter/free_while_loading.sh

# The Web export's renderer option (WebGPU, WebGL 2, fallback) end to end: exports a fixture in each mode from this tree's
# editor and templates and runs them in real-GPU Chrome on Xvfb (WebGPU unavailable via navigator.gpu deleted, a null adapter,
# a failing device, a software adapter, forced either way, onChooseRenderer, a GPU-process crash that reloads into WebGL 2,
# software WebGL and the web_software_gl tag, the power preference of each context); --browser firefox too; the doctest is --test-case="*WebExport*"
# (TASKS.md 4.133, ~10 min with the shader bake):
OUT=<scratch folder> webgpu_tests/web_renderer_modes/run.sh [--skip-export] [--only <scenario ids>]

# "Compile shaders while loading" (WebGL 2): natively, then the web export in Chrome on the card (load time, hitches, and
# with --expect-parallel a failure when programs compile one at a time although the browser has
# KHR_parallel_shader_compile; needs the editor and the WebGL release template):
OUT=<scratch> webgpu_tests/web_shader_warmup/run.sh
OUT=<exports> webgpu_tests/web_shader_warmup/export.sh && cd webgpu_tests/web_shader_warmup && xvfb-run -a -s "-screen 0 1280x800x24" node run_browser.mjs --dir <exports> --variants on,on_extra --runs 1 --expect-parallel
# No step of the warm-up holds the main thread for long (task 940). The holds vary from run to run, so the worst of five is
# judged; needs the card and an idle machine:
OUT=<exports> webgpu_tests/web_shader_warmup/export.sh && cd webgpu_tests/web_shader_warmup && xvfb-run -a -s "-screen 0 1280x800x24" node run_browser.mjs --dir <exports> --variants on,on_extra --runs 5 --max-hold 300
# What building a program costs in WebGL calls (task 857: one status query, no comments in the source, shader objects let
# go, one program for materials that differ only in render state). Counts only, not for timing:
STATE_VARIANTS=1 OUT=<exports> webgpu_tests/web_shader_warmup/export.sh && cd webgpu_tests/web_shader_warmup && xvfb-run -a -s "-screen 0 1280x800x24" node run_browser.mjs --dir <exports> --variants off,on,on_extra --runs 1 --expect-cheap-builds
# Only the programs a pass binds are built (task 852): no draw is without its program, and without the warm-up no program is
# linked that no draw uses. Counts only:
OUT=<exports> webgpu_tests/web_shader_warmup/export.sh && cd webgpu_tests/web_shader_warmup && xvfb-run -a -s "-screen 0 1280x800x24" node run_browser.mjs --dir <exports> --variants off,on --runs 1 --expect-only-bound
# No draw waits on a compile after the first frame, and a new shader's programs start when its code is set (task 853). Counts
# only; the second needs the fixture's late shader:
OUT=<exports> webgpu_tests/web_shader_warmup/export.sh && cd webgpu_tests/web_shader_warmup && xvfb-run -a -s "-screen 0 1280x800x24" node run_browser.mjs --dir <exports> --variants off,on --runs 1 --expect-no-wait
LATE_SHADER=1 OUT=<exports> webgpu_tests/web_shader_warmup/export.sh && cd webgpu_tests/web_shader_warmup && xvfb-run -a -s "-screen 0 1280x800x24" node run_browser.mjs --dir <exports> --variants off --runs 1 --expect-compile-ahead
# Turning ambient occlusion off while the game runs does not wait either (task 954). SSAO=1 turns it off with the last
# stage's fog; SSAO=pixels turns only it off and compares that frame, drawn with the stand-in program, with a later one:
SSAO=1 OUT=<exports> webgpu_tests/web_shader_warmup/export.sh && cd webgpu_tests/web_shader_warmup && xvfb-run -a -s "-screen 0 1280x800x24" node run_browser.mjs --dir <exports> --variants off,on --runs 1 --expect-no-wait
SSAO=pixels OUT=<exports> webgpu_tests/web_shader_warmup/export.sh && cd webgpu_tests/web_shader_warmup && xvfb-run -a -s "-screen 0 1280x800x24" node run_browser.mjs --dir <exports> --variants off,on --runs 1 --expect-no-wait --expect-same-pixels
# The loading screen is not redrawn every frame while the programs compile (task 981): counts the compositor's frames
# during the warm-up and checks that the count and the spinner still move. Needs the card:
OUT=<exports> webgpu_tests/web_shader_warmup/export.sh && cd webgpu_tests/web_shader_warmup && xvfb-run -a -s "-screen 0 1920x1080x24" node overlay_redraws.mjs --dir <exports>

# Shadow defaults of the Compatibility renderer on the web (board task 863): exports a shadowed scene with a WebGL 2
# template (defaults, hand-set values, .web overrides) and reads atlas sizes and the PCF filter from the page's GL calls.
# The default template is this tree's bin/ webgl zip; the doctest is --test-case="*shadow default*":
webgpu_tests/web_shadow_defaults/run.sh [webgl template zip]

# Editor drag-and-drop onto every list (arrays, dictionaries, property arrays, Project Settings lists, bus effects):
# real drags in a windowed editor under Xvfb (headless gives the editor a 2x2 viewport), see tests/editor_drop/README.md:
tests/editor_drop/run.sh

# The HTML UI editor's preview matrix (cells, selection across cells, per-cell theme/language/state, saved per project) in a
# windowed editor under Xvfb, two editor runs:
modules/html_ui/tests/editor_matrix/run.sh

# GDScript formatter's rider preset (the default) against Rider's own recorded Reformat Code output, 180 files plus a list of
# known differences (MUTATE=1 proves it fails; record.sh re-records through the Rider plugin's test sandbox, TASKS.md trap 141):
webgpu_tests/gdscript_rider_format/run.sh

# `godot --doctool` over the tree's class XML (doc/classes, modules/*/doc_classes, platform/*/doc_classes) in a scratch copy must
# change nothing: no lost default="...", no overrides= text, doctool's member order and escaping (board task 596; the fix for a
# lost default is ADD_PROPERTY_DEFAULT). Prints each differing file; MUTATE=1 proves it fails; ~5 s with the editor built:
webgpu_tests/doc_xml/run.sh

# RenderingServer.bake_render_uv2() and bake_render_uv2_async() on materials no frame has drawn yet, Forward+ and Mobile
# (board tasks 972 and 974): no errors, and the same images as after drawing and from both calls. Native Vulkan on a hidden
# display, under a minute with the editor built. --web: the async bake in a Forward+ web export (real GPU; the nothreads
# dlink release template and scene_smoketest's Playwright):
webgpu_tests/rd_bake_uv2/run.sh
webgpu_tests/rd_bake_uv2/run.sh --web

# Asynchronous readbacks (RenderingDevice buffer and texture, texture_2d_get_async, bake_render_uv2_async) with
# low_processor_mode on and a still screen (board task 975): each calls back within a few iterations and nothing is drawn.
# Also texture_clear() of storage-only textures to many colors, read back (1152), and the texture memory figure across
# views of a texture, which own none of it (1164).
# Native Forward+, Mobile and Compatibility on a hidden display, under a minute. --web: a Forward+ web export (as above):
webgpu_tests/rd_async_readback/run.sh
webgpu_tests/rd_async_readback/run.sh --web

# The frame graph's barriers under Vulkan synchronisation validation (board task 1095): two compute passes read one
# written buffer, one of them behind a transfer chain, so the graph runs the other first. Run after a change to
# rendering_device_graph.cpp. Lavapipe (CPU) is enough; needs the Khronos validation layer (VK_LAYER_PATH when it is not
# installed system wide, otherwise it exits 77, skipped). Seconds with the editor built:
webgpu_tests/vulkan_graph_sync/run.sh

# Settings the Compatibility renderer ignores warn once and stay quiet at their defaults; is_dof_blur_supported() and
# is_ssr_supported() (board task 885); CompositorEffects warn once, naming the node (898). Native GL on a hidden display, ~20 s
# with the editor built:
webgpu_tests/compat_ignored_settings/run.sh

# Depth of field (CameraAttributes) in the Compatibility renderer against Forward+ (board task 914): near and far, each
# bokeh shape and quality, the physical camera and its aperture, MSAA, 3D scaling, orthogonal, a transparent viewport, and
# no buffers with it off. Native GL and Vulkan on a hidden display, ~1 min with the editor built:
webgpu_tests/gl_dof/run.sh

# FXAA and debanding in the Compatibility renderer against Forward+ (board task 895): edges, the levels of a dark
# gradient, and every post pass combination. Native GL and Vulkan on a hidden display, ~1 min with the editor built;
# count.mjs counts passes and fetches in a WebGL 2 export.
webgpu_tests/gl_antialiasing/run.sh

# Sharpened upscaling for the FSR scaling modes in the Compatibility renderer against Forward+ FSR 1 (board task 896):
# 0.5 and 0.77 3D resolution, the sharpness steps, FXAA, and no change at full resolution or with bilinear. Native GL
# and Vulkan on a hidden display, ~1 min; web/ counts its cost with gl_antialiasing/count.mjs in a WebGL 2 export.
webgpu_tests/gl_upscale/run.sh

# Oversized temporal upscaler history (Viewport.scaling_3d_history_scale, FSR 2 and 3) and CinematicPreset (board tasks
# 1098, 1096): flicker and PSNR at history 1.0, 1.5 and 2.0 on detail thinner than a pixel, and the preset's two tiers.
# Native Vulkan Forward+ on the real GPU, ~1 min; web.sh is the same scene in a WebGPU export (dlink nothreads template).
# Hold the GPU lock:
webgpu_tests/history_scale/run.sh
webgpu_tests/history_scale/web.sh

# FSR 3's exposed tuning constants (rendering/scaling_3d/fsr3_reactiveness_scale and fsr3_accumulation_added_per_frame,
# board task 1099) on a still bush of see-through leaves: reactiveness 0 cuts its flicker, and the accumulation default
# (1.0) flickers less than AMD's 1/3. Native Vulkan Forward+ on the real GPU, ~1 min. Hold the GPU lock:
webgpu_tests/fsr3_keys/run.sh

# A VoxelGI looks the same to the alpha pass (cut-outs, alpha blending) as to the opaque pass, inside its volume and in
# front of it, still and moving, at a fixed and at auto exposure (board task 1194: a character in a doorway outside the
# volume went black in the alpha pass, and lit under FSR 2 and 3). Native Vulkan Forward+, under 1 minute, hold the GPU lock:
webgpu_tests/voxel_gi_alpha_pass/run.sh

# SSAO and SSIL darken an alpha to coverage cut-out in the alpha pass (MSAA, TAA, none) as they darken an opaque surface,
# and leave blended and fading surfaces alone (board task 1203). Native Vulkan Forward+, under 1 minute, hold the GPU lock:
webgpu_tests/screen_effects_alpha_pass/run.sh

# Alpha to coverage cut-outs under FSR 2 and FSR 3 (board task 1166): a bush of them looks and flickers as the same bush
# without alpha to coverage, still and moving, and keeps its feathered edges without an upscaler. run.sh is native Vulkan
# Forward+; web.sh is the same scene in a WebGPU export (dlink nothreads template). ~2 min each, hold the GPU lock:
webgpu_tests/a2c_temporal/run.sh
webgpu_tests/a2c_temporal/web.sh

# Light projectors (spot and omni), light_specular_size and the rolling shutter's flicker rows in the Compatibility
# renderer, held against Forward+ (board task 868). Native Vulkan and GL on a hidden display, ~1 min with the editor built;
# KEEP=<dir> keeps the pictures:
webgpu_tests/compat_light_features/run.sh

# LIGHT_SPECULAR_ALPHA_WIDENING in a spatial shader's light() (board task 1218): 0.15 for a 0.45 m omni or spot light 1.5 m
# away, 0 at size 0 and for directional and area lights. Forward+, Mobile and Compatibility on a hidden display, under a
# minute with the editor built:
webgpu_tests/light_specular_widening/run.sh

# RenderingServer.bake_render_uv2() in the Compatibility renderer against Forward+ (albedo, normal, ORM and emission baked to
# UV2; board task 966). Native GL and Vulkan on a hidden display, under a minute with the editor built; KEEP=<dir> keeps the images:
webgpu_tests/compat_bake_uv2/run.sh

# Glow follows its settings in the Compatibility renderer (levels, strength, blend modes, mix, glow map; board task 894).
# Native GL on a hidden display, ~20 s with the editor built; OUT=<dir> keeps the pictures, METHOD=mobile or forward_plus
# draws the same ones with Vulkan to compare:
webgpu_tests/gl_glow/run.sh

# Transparent and additive surfaces, bright highlights, a screen texture read, canvas and color backgrounds are the same in the
# Compatibility renderer as in Forward+ wherever a post pass runs (the frame is linear and floating point there; board
# task 861), and with rendering/gl_compatibility/linear_blending also with no post effect (task 1037; without the setting
# those stay stock). Run after a change to the post, glow, sky or output code of drivers/gles3. Needs a Vulkan card; native,
# on a hidden display, ~1 min with the editor built. OUT=<dir> keeps the pictures. With a WebGL 2 template zip the setting
# is checked in a web export in Chrome on the card too:
webgpu_tests/gl_linear_blend/run.sh [editor binary] [webgl template zip]

# Camera attributes' exposure reaches sky reflections and sky ambient once in Forward+, Forward Mobile (with and without
# HDR 2D) and Compatibility, so a mirror looks like the sky, and emission, sky light and lightmap captures follow it, with
# and without physical light units (board tasks 873, 1019). Run after a change to the exposure, sky radiance, ambient or
# lightmap capture code of a renderer. Needs a Vulkan card; native, on a hidden display, ~1 min with the editor built.
# OUT=<dir> keeps the pictures:
webgpu_tests/gl_exposure/run.sh
# The Custom tonemapper's ACEScg working space (Environment.tonemap_custom_working_space, board task 1097): a ramp of
# saturated and neutral HDR colours against a model of the chain (mean dE under 0.3, worst under 1.0) on Forward+, Forward
# Mobile, Compatibility and with HDR output, and a control left at Rec. 709 that must fail. Run after a change to the
# tonemap shaders or the Custom tonemapper's parameters. Needs a Vulkan card; native, on a hidden display, ~2 min with the
# editor built:
webgpu_tests/tonemap_working_space/run.sh
# Environment's scene grade, the colour grade in scene-linear light before the tone curve (board task 1109): every control,
# whole image and per range, on a chart against a numpy model, on Forward+, Forward Mobile and Compatibility, once with HDR
# output; neutral is bit for bit ungraded (and, with BEFORE=<an editor without it>, the same as that build); a control
# without the grade must fail. web.sh is the chart in WebGPU and WebGL 2 exports. Run after a change to the tonemap
# shaders, the Compatibility post pass or the scene grade. Native ~30 s with the editor built; web.sh needs the GPU lock:
webgpu_tests/scene_grading/run.sh
webgpu_tests/scene_grading/web.sh
# Histogram auto exposure (CameraAttributes.METERING_MODE_HISTOGRAM, board task 1100): the settled exposure of three HDR
# frames against the trimmed-mean rule within 0.1 stop, a lamp that darkens Average but not it, and the speeds in stops
# per second (auto_exposure_speed_up/_down) on Forward+ and Compatibility; an Average control must fail. Run after a
# change to auto exposure's metering or adaptation. Needs a Vulkan card; native, on a hidden display, ~1 min:
webgpu_tests/auto_exposure_histogram/run.sh
# CameraAttributes auto exposure in the Compatibility renderer adapts as Forward+ does: frames after a cut from a bright
# wall to a dark one and back, with tonemap exposure, log-average metering, limits, glow, a scaled multisampled viewport and
# auto exposure off (task 915). Run after a change to drivers/gles3's auto exposure, post or glow code, or to Forward+'s
# luminance reduction. Draws Forward+ first, so it needs a Vulkan card; native, on a hidden display, ~40 s with the editor
# built. OUT=<dir> keeps the pictures. web.mjs draws the same frames in a WebGL 2 export (--fixed-fps 60), and with
# --no-float checks that a device without float color buffers draws them as with auto exposure off:
webgpu_tests/gl_auto_exposure/run.sh
node webgpu_tests/gl_auto_exposure/web.mjs --dir <export>/site --native <OUT>
# Plain color backgrounds (exposure, tone curves, white balance), sky shaders (COLOR, uniforms, textures, the built-in sky
# materials), dark gradients and emissive materials (with refraction) have the same colors in the Compatibility renderer as in
# Forward+ (tasks 947, 960, 961, 969). Run after any change to drivers/gles3's sRGB conversions, sky shader or material
# uniforms, or to the emission or refraction code BaseMaterial3D writes. Draws Forward+ first, so it
# needs a Vulkan card; native, on a hidden display, ~40 s with the editor built. OUT=<dir> keeps the pictures:
webgpu_tests/gl_colour/run.sh

# Forward+ volumetric fog receives omni, spot and sun shadows, also when the fog was drawn before anything cast one (task 1022).
# Run after a change to volumetric_fog_process.glsl or the fog's uniform sets. Native Vulkan on a hidden display, ~30 s with the
# editor built. OUT=<dir> keeps the pictures:
webgpu_tests/fog_shadows/run.sh

# Fog follows its settings in the Compatibility renderer as in Forward+: aerial perspective, sun scatter, sky affect,
# height and depth fog, a plain color behind fog (board task 872). Draws Forward+ first, so it needs a Vulkan card;
# native, on a hidden display, ~40 s with the editor built. OUT=<dir> keeps the pictures, MOBILE=1 adds Mobile's:
webgpu_tests/gl_fog/run.sh
# Volumetric fog and FogVolume in the Compatibility renderer as in Forward+: density, albedo, emission, ambient light,
# the three kinds of light with and without shadows, the volume shapes and fog shaders (board task 911). Run after a
# change to drivers/gles3's volumetric fog, its use in the scene and sky shaders, or the light and shadow data it reads.
# It also checks both renderers' fog under an off-centre camera (frustum offset, XR) against a wider centred one (board
# tasks 1026, 1031), so run it after a change to the froxel grid in renderer_rd's fog.cpp or volumetric_fog*.glsl too.
# Draws Forward+ first, so it needs a Vulkan card; native, on a hidden display, a few minutes. OUT=<dir> keeps pictures:
webgpu_tests/gl_volumetric_fog/run.sh
# Forward+ and Forward Mobile: fog aerial perspective as the sky's only reader follows the camera, and a reflection probe
# under a sky brighter than 1 comes out in Forward Mobile as in Forward+ (board tasks 946, 950). Run after a change to the
# sky's scene uniforms, the reflection atlas or luminance multipliers in renderer_rd. Native Vulkan on a hidden display,
# ~15 s with the editor built; OUT=<dir> keeps the pictures:
webgpu_tests/rd_sky_readers/run.sh
# Forward+ and Forward Mobile: spot and omni light projectors draw the same with shadows off, shadows faded out by
# distance and shadows on, and a mirrored light mirrors its projector (board task 963). Run after a change to the light
# buffers in renderer_rd or the projector code of the scene shaders. Native Vulkan on a hidden display, ~15 s with the
# editor built; OUT=<dir> keeps the pictures:
webgpu_tests/rd_light_projectors/run.sh
# Sky reflections, sky ambient, aerial perspective and a reflection probe under a sky brighter than 1 are as bright in
# the Compatibility renderer as in Forward+, at two exposures and with ACES (board task 887). Run after a change to the
# sky, radiance or probe code of drivers/gles3. Needs a Vulkan card; ~40 s. OUT=<dir> keeps the pictures, MOBILE=1:
webgpu_tests/gl_radiance/run.sh
# Which two reflection probes light an object in the Compatibility renderer and how they blend, as in Forward+, with 1
# to 4 probes around it; that a probe takes the atlas slot of one out of view; and that a capture is spread over frames
# (board task 892). Run after a change to the probe code of drivers/gles3 or the probe steps of renderer_scene_cull.cpp.
# Needs a Vulkan card; ~1 min. OUT=<dir> keeps the pictures, MOBILE=1:
webgpu_tests/gl_reflection_probes/run.sh
# What the Compatibility renderer reflects and is lit by with a plain background color and no sky, and in a viewport with
# no environment, against Forward+: mirror, rough metal and matte spheres, with and without a reflection probe, and probe
# captures with no environment (board task 890). Run after a change to the ambient or reflection setup of drivers/gles3.
# Needs a Vulkan card; under 1 min. OUT=<dir> keeps the pictures:
webgpu_tests/gl_environment/run.sh
# Rough reflections are blurred alike in the Compatibility renderer and in Forward+: metal spheres of roughness 0 to 1
# under a checkered sky, at radiance sizes 32 to 512, from the sky and from a reflection probe, with 8 and with 2
# roughness_layers (board task 889). Run after a change to the radiance filtering or lookups of drivers/gles3. Needs a
# Vulkan card; ~1 min. OUT=<dir> keeps the pictures, MOBILE=1:
webgpu_tests/gl_roughness/run.sh
# Sky ambient light in the Compatibility renderer comes from nine spherical harmonics, not a cube map read: it counts the
# radiance reads in the scene shader's text, then judges matte spheres under strongly coloured, even, rotated, sunny and
# very bright skies against Forward+ (board task 871). Run after a change to the sky or ambient code of drivers/gles3.
# Needs a Vulkan card; ~40 s. OUT=<dir> keeps the pictures, MOBILE=1:
webgpu_tests/gl_sky_ambient/run.sh
# An animated sky's radiance map in the Compatibility renderer follows it every frame with half the filter's texture reads
# (board task 888): pictures of the real-time map against the fully sampled one and against Forward+, and, with a WebGL 2
# template, sky and filter draws and texture reads a frame in each process_mode. Run after a change to the sky or radiance
# code of drivers/gles3. Needs a Vulkan card; ~1 min, ~3 min with the template. OUT=<dir> keeps the native pictures:
webgpu_tests/gl_sky_realtime/run.sh <work dir> [webgl template zip]
# Half and quarter resolution sky passes in the Compatibility renderer (board task 893): pictures of a cloud sky that uses
# them (with energy and fog, and the sky's reflections) and of what each pass stores, against Forward+, and, with a
# WebGL 2 template, the sky's draws and pixels a frame at 1920x1080 and 3840x2160 and a dark sky kept in a pass without
# float targets, which must not band (board task 982). Run after a change to the sky code of
# drivers/gles3. Needs a Vulkan card; ~1 min, ~3 min with the template. OUT=<dir> keeps the native pictures:
webgpu_tests/gl_sky_passes/run.sh <work dir> [webgl template zip]
# An object that loses its area light while its program without one is still compiling stays drawn and lit: the program
# with area light code stands in, so no shadow cube map may take its table units (board task 982). Run after a change to the
# stand-ins (ShaderGLES3::Fallback) or the scene's texture units in drivers/gles3. ~30 s, WebGL 2 template:
webgpu_tests/gl_area_standin/run.sh <webgl template zip> <work dir> [editor binary]

# The Forward+ and Forward Mobile reflection atlas grows with the probes (board task 1148): texture memory at 1, 3 and 9
# probes, and each probe's picture unchanged, frame by frame, through every growth. Run after any change to the reflection
# atlas or probe rendering of renderer_rd. ~30 s, needs a Vulkan card. run_web.mjs does the same in a WebGPU export
# (--template <web zip>), without the frame by frame look.
webgpu_tests/reflection_atlas_growth/run.sh

# The dithered visibility range fade of Forward+ (board task 1153): a cross-fade covers every pixel exactly once, a
# dithered object stays in the opaque passes with its normal buffer and shadow right, and the alpha fade still blends.
# Run after a change to the visibility range fade in the cull or in the clustered renderer. ~40 s, needs a Vulkan card.
# run_web.mjs does the same in a WebGPU export (--template <web zip>).
webgpu_tests/visibility_dither/run.sh

# Virtual geometry turned on at import by triangle count (task 1107): real headless imports, an older .import file, the
# per mesh option, the web export's size. Run after any change to the scene importer's mesh options or that export.
# BEFORE=<editor without the change> also compares the imports with the setting at 0. ~1 min, no GPU.
webgpu_tests/virtual_geometry/import_default.sh

# Build-time displacement of an imported mesh (task 1108): a 2 m square of cobbles imported displaced and flat, then drawn on
# Forward+: virtual geometry, an uneven edge against the sky and cast shadows. Run after a change to
# editor/import/3d/mesh_displacement.cpp. ~30 s, needs a Vulkan card. A second argument keeps the pictures.
webgpu_tests/virtual_geometry/displacement.sh

# The reflection atlas of the Compatibility renderer takes texture memory for the probes there are, not for all its 64
# places, and probes that capture every frame reflect (task 886). Run after any change to the reflection atlas or probe
# rendering of drivers/gles3. ~30 s. OUT=<dir> keeps the pictures. run_web.mjs does the same in a WebGL 2 export, also
# with the RGBA16F fallback (--template <web zip>).
webgpu_tests/gl_reflection_atlas/run.sh

# Compatibility and Forward Mobile specular light against Forward+: rows of metals and dielectrics from mirror to fully
# rough under a sky, in a reflection probe and under a directional light, with and without ambient light (board tasks
# 965, 962 and 970). Run after a change to the reflections, probes or GGX highlight of drivers/gles3 or of the Forward
# Mobile scene shader. Needs a Vulkan card; ~60 s. OUT=<dir> keeps the pictures:
webgpu_tests/gl_specular/run.sh

# The HTML/CSS language server (--html-language-server) over stdio by a scripted LSP client: every method, bad input, the
# lifecycle, a burst of changes, 3,000-line timing; headless, ~30 s:
webgpu_tests/html_language_server/run.sh bin/godot.linuxbsd.editor.x86_64

# Chrome DevTools on the UI main screen and on a running game (modules/html_ui/editor/cdp), a raw CDP client in Node against windowed
# editors under Xvfb, one part per area at the same time (PARTS="mcp_test" runs one; KEEP=1 keeps the scratch copies). mcp_test.mjs is
# the browser endpoint (/devtools/browser/<id>: Target.*, flattened sessions, auto-attach, discovery events) by hand and then a real
# chrome-devtools-mcp (--browserUrl: list_pages, take_snapshot, evaluate_script as a clear error, list_console_messages,
# take_screenshot); it needs chrome-devtools-mcp in the npx cache or MCP_SERVER=<its bin js>, else only the by-hand half runs (~1 min).
# link_test and web_link_test need release templates built with html_ui_release_devtools=yes (off by default), and skip without:
modules/html_ui/tests/cdp_devtools/run.sh

# The HTML UI main screen's live preview and picking both ways in a windowed editor under Xvfb (clicks, caret, typing into the
# source and a style sheet, the layout with the Styles pane open; SHOTS=/VIDEO= for looks):
tests/html_ui_live_preview/run.sh

# The UI main screen loses no work (undo with typing in the Source view, a write while another program changed the file, Save
# writing typing at once, the clash dialog), real undo history and Save, windowed under Xvfb (SHOTS=<folder> screenshots; EDITOR_BIN
# must be a build with task 618):
tests/html_ui_data_loss/run.sh

# More of the UI main screen in a windowed editor under Xvfb, each on a scratch copy (OUT=<folder> screenshots, VIDEO=<file> a clip):
# go to declaration, find usages and rename by keys and clicks; the status bar's problem counts and list; the Styles and
# Computed panes; the visual page designer by real mouse drags (group resize, arrow keys, Alt-copy); inspector rows linked to
# style sheet variables; stylesheet colours in the colour picker and the Styles pane:
tests/html_name_navigation/run.sh && tests/html_error_list/run.sh && tests/html_pane_looks/run.sh && tests/html_ui_designer/run.sh
tests/stylesheet_links/run.sh && tests/stylesheet_colors/run.sh

# The HTML and CSS formatter (Reformat Code, --html-format) against Rider's own recorded output, by group of settings and line
# ranges (record.sh re-records through the Rider plugin ../godot-html-rider):
webgpu_tests/html_rider_format/run.sh

# The gallery of the UI screen (task 656): every page of the UI kit (screens and components with their sample page) in rest, hover, focus,
# pressed, disabled and pad focus, in each style, in dark and at 1.5 times the text, each cell held against its golden picture
# (kits/game_ui/tests/gallery/golden/<page>/<cell>.png). The first line builds every cell with no window (headless, seconds: the state holds,
# the look applies, the engine logs nothing); the second draws them on a hidden display (Vulkan, ~1 min) and compares; a golden with no cell
# fails. After a change to a kit page, style sheet or anything that paints, look at the diffs in user://gallery_output, then
# `--update-goldens` and commit the pictures. The editor's HTML Gallery dock shows the same cells; [HtmlUI][Gallery] holds the unit tests:
modules/html_ui/tests/gallery/run.sh
modules/html_ui/tests/gallery/run.sh --pictures
# The HTML Gallery dock in a windowed editor (Xvfb, Vulkan, ~1 min): it opens, scans a scratch copy of the kit's project, draws the pause menu's six
# cells, marks them against goldens, writes goldens and finds none different on a second draw:
modules/html_ui/tests/gallery/editor_dock/run.sh

# A page a script changes every frame looks like the same page made in its last state, pixel for pixel, on Vulkan Forward+ and OpenGL
# (windowed under Xvfb, ~1 min; after any change to html_ui's painter, incremental layout or inline styles):
modules/html_ui/tests/live_pixels/run.sh

# The stock Godot version (godot-htmlui-gdextension, task 1174): its whole file list compiles against this module, and stock 4.8 loads the
# library and lays out a page (headless, no GPU; minutes the first time, seconds after; needs that repository beside this one, or GDEXT).
# Only when the user asks for that repository to be updated, not after a change to the module:
modules/html_ui/tests/gdextension_port/run.sh

# A transparent HtmlView3D over a plain sky (task 770), windowed under Xvfb, ~20 s a renderer, all three by default: the empty part of the panel is the
# sky, the mipmapped copy shows the page as the viewport's own texture does, and a redraw writes over what the copy held (after any change to
# HtmlView3D's shader, its blit or the texture it shows):
modules/html_ui/tests/view3d_pixels/run.sh

# One texture sampled two ways (task 859): sampler uniforms with different filter, repeat or mipmap hints, a canvas batch's own texture read through a
# uniform, materials that disagree drawn in turn, 2D and 3D, on Compatibility, Forward+ and Mobile under Xvfb (~30 s; after any change to texture
# binding, filter or repeat state in drivers/gles3):
webgpu_tests/gl_samplers/run.sh

# Compatibility ambient occlusion (task 870): it darkens ambient light only, every Environment and project setting changes the picture, and it
# holds with MSAA and glow (~1 min under Xvfb; after a change to drivers/gles3's ssao.glsl, SSAO effect or scene.glsl's ambient light; a second
# argument forward_plus prints the same numbers to compare). count.mjs counts its passes and texels in a WebGL 2 export that takes ?mode=:
webgpu_tests/gl_ssao/run.sh

# Camera noise reduction and sharpening (tasks 897 and 958): against the square kernels worked out on the CPU, in all
# three render target formats (~1 min under Xvfb; after a change to camera_finish*.glsl or either pass; METHOD=forward_plus
# and METHOD=mobile check the RenderingDevice pass, the default Compatibility's; OUT=<dir> keeps the pictures, REF=<dir>
# compares). count.mjs counts Compatibility's fetches per pixel and copies in a WebGL 2 export of ./web:
webgpu_tests/gl_camera_finish/run.sh

# The 3D screen texture in the Compatibility renderer: read by level and by each filter and repeat hint, against Forward+,
# and levels allocated only for a reader of them (board task 884; after a change to the back buffer copy in drivers/gles3 or
# copy.glsl's mipmap modes). Draws Forward+ first, so it needs a Vulkan card; native, on a hidden display, ~30 s:
webgpu_tests/gl_screen_texture/run.sh

# Compatibility draws runs of one mesh as one instanced draw (task 842): each case with a shared mesh and with a copy per instance, pictures
# equal and draw calls showing which merge (~20 s under Xvfb; after a change to drivers/gles3's draw loop or its scene shader):
webgpu_tests/gl_draw_runs/run.sh

# Compatibility's scene shader variants natively (task 847): lights, decals and objects move onto each other, pictures of
# objects nothing touches equal those with no lights, and the programs built and draw calls are those from before 847, which
# only changed browsers (~20 s under Xvfb; after a change to drivers/gles3's choice of scene shader variant or its draw runs):
webgpu_tests/gl_light_variants/run.sh
# In a browser without background shader compile (Firefox; in Chrome with wait_for_shaders) lights, probes and decals are
# chosen for the view, so a light reaching objects builds no program; with it each object takes its own, as natively (~1 min,
# card and a WebGL 2 template; BROWSER=firefox for Firefox; after a change to what decides it):
webgpu_tests/gl_light_variants/web.sh <webgl template zip> <work dir>

# The web Compatibility renderer draws different static meshes' shadows with WEBGL_multi_draw (task 839): with the extension and with it
# hidden, pictures equal and call counts showing the path (~40 s under Xvfb, card and a WebGL 2 template; after a change to drivers/gles3's
# shadow pass, mesh storage or multi_draw_arena):
webgpu_tests/gl_multi_draw/run.sh

# The web Compatibility renderer sends what a draw needs of its object (transform, mesh box, light indices) in one uniform call (task 844):
# a mesh per instance and shared meshes drawn as runs, pictures equal and about one glUniform*() a draw (~40 s under Xvfb, card and a WebGL 2
# template; after a change to drivers/gles3's draw loop, object_data_inc.glsl or the scene shader):
webgpu_tests/gl_object_data/run.sh

# The web Compatibility renderer's depth pre-pass (task 843): one shared material and near to far, left out on a browser that reports a tile-based
# GPU unless something needs its depth, the same picture with and without it, and the color pass sorted by state (~1 min under Xvfb, card and a
# WebGL 2 template; after a change to drivers/gles3's render list, sort, depth pre-pass or the depth vendor test):
webgpu_tests/gl_depth_prepass/run.sh

# Which shadow program a Compatibility caster gets (task 968): as Forward+, POSITION and POINT_SIZE materials cast the shape the camera sees and
# DEPTH ones the plain mesh, from a sun and a spot, and a lit caster face is not striped with its own shadow (tasks 955, 976) (~15 s under Xvfb and
# the card; --web <webgl template zip> repeats it in Chrome; after a change to drivers/gles3's shadow material choice, shadow bias or shadow lookup):
webgpu_tests/gl_shadow_materials/run.sh

# The pixel harness (every fixture against a Chrome 159 shot, tolerances in tolerances.json and tolerances/<fixture>.json) on each renderer
# (task 619): forward_plus (the default), mobile (Vulkan Forward Mobile) and gl_compatibility (OpenGL 3, what a WebGL 2 export runs). A renderer is
# judged by the same Chrome shots with the numbers of tolerances.json plus tolerances_<renderer>.json (each override says why it is right) and the
# differences that are defects not yet fixed (tolerances.json "_known" and the renderer's own: listed, not failed, and a failure when one passes
# again). ~1 min a renderer; run after any change to the painter, its shaders or the engine's canvas renderers:
modules/html_ui/tests/pixel/run.sh --renderer mobile
modules/html_ui/tests/pixel/run.sh --renderer gl_compatibility
# The painter's speed-ups and filter groups on the other renderers too (the pictures; the pass and copy counts only the RenderingDevice
# renderers log): gpu_paint, filter_group_run, img_shadow_run and text_shadow_run take the renderer as a second argument (or RENDERER=), live_pixels
# runs forward_plus, mobile and gl_compatibility:
modules/html_ui/tests/gpu_paint/run.sh bin/godot.linuxbsd.editor.x86_64 gl_compatibility
# Blur radii on each renderer (task 619): the table of mip variances in paint/canvas_painter.cpp against what the engine's back buffer mips measure,
# and blur() and backdrop-filter blur() of 1.5 to 20 px against the radius squared as Chrome draws it (fails on Compatibility without the
# region fix of drivers/gles3/effects/copy_effects.cpp; MUTATE=1 proves both checks can fail):
modules/html_ui/tests/blur_table/run.sh
# A blur of exactly 8 px draws as one of 7.99 px does (no stripes where the mip level steps, task 979); the second argument is
# gl_compatibility (default) or mobile. A few seconds under Xvfb:
modules/html_ui/tests/blur_steps/run.sh
# The same fixtures exported to the web and shown in headed Chrome on the real card, compared with the Chrome shots (WebGPU is Forward+, WebGL 2 is
# Compatibility; needs the web templates of the tree, bin/godot.web.template_release.wasm32.nothreads.dlink[.webgl].zip; MUTATE=1 proves the
# comparison can fail; ~20 s a renderer after the export):
modules/html_ui/tests/pixel_web/run.sh --renderer webgpu
modules/html_ui/tests/pixel_web/run.sh --renderer webgl
# The editor's text tools (completion, hover, Reformat Code, Emmet, typing, Enter, Comment, rename, the pane patchers) on half-typed text: the
# `text` fuzz target, with 64 seeded runs and the regression corpus with random edits in the test suite (no crash, no leaked object, every range
# and edit inside the text and apart, Reformat Code white space only and stable); under libFuzzer with tests/fuzz/run.sh <binary> 600 text:
bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[HtmlUI][Fuzz]*"

# Filtered elements drawn in canvas group runs (hoisted past the items between them) give the same pixels as one group each,
# in fewer passes (Vulkan under Xvfb; MUTATE=1 proves the picture check, GODOT_NO_CANVAS_GROUP_HOIST=1 the pass count):
modules/html_ui/tests/filter_group_run/run.sh

# The plan and hoist of those runs are kept from frame to frame, and a plan whose list changed resumes from the first item that differs
# (task 559): one input of the page changed at a time (an item moved, a filter off, a z, a material, a shader, a copy of the back buffer...)
# must make a new plan on the next frame and none after it, with the same pictures as the cache off; moving the first, a middle and the last
# icon must make a resumed plan, and the verification run (a plan from the first item every frame, compared in everything kept) must stay
# silent. MUTATE=all leaves each key field out and MUTATE_RESUME=all breaks the resume, and the test checks each is caught (~2 min each run;
# TASKS.md 4.157 and 4.163):
modules/html_ui/tests/group_run_cache/run.sh

# An <img> filtered only by blur-free drop-shadows draws as shifted silhouettes with no canvas group, within bounds of the group
# path, and filters that must keep their group do (FORCE=1 / MUTATE=1 must fail; Vulkan under Xvfb, ~20 s; TASKS.md 4.158):
# (Also an <img> whose filter starts with brightness(0): img_shadow_black draws the same as its group; task 567, TASKS.md 4.170.)
modules/html_ui/tests/img_shadow_run/run.sh

# Text in a block filtered only by blur-free drop-shadows draws as shifted copies of the text with no canvas group: pictures against the group
# path and Chrome, filters that must keep their group do, [HtmlUI][TextShadow] holds the display list (FORCE=1 / MUTATE=1 must fail; Vulkan
# under Xvfb, ~30 s; TASKS.md 4.162). GODOT_HTML_UI_IMG_SHADOW=img keeps only the <img> shortcut, =0 neither:
modules/html_ui/tests/text_shadow_run/run.sh

# HtmlView3D natively and in real-GPU Chrome: panels near and far (the mip chain), curved and lit, one behind the camera that
# must not draw, a click through the window's input; console errors fail it (~1 min; SHOTS=<dir>, BROWSER=firefox):
webgpu_tests/html_view_3d/run.sh

# HtmlPointer3D with OpenXR actions and a hand-tracking pinch against Monado's simulated devices, no headset (build_monado.sh once into
# applications/monado; Vulkan under Xvfb, ~30 s; --mutants cuts each wire and expects the check to fail; TASKS.md 4.151):
webgpu_tests/html_pointer_3d_xr/run.sh

# Web touch and mouse (task 605): CDP touch drags on a nothreads dlink release export in headed Chrome under Xvfb; a finger gives screen
# drags and no mouse motion with emulate_mouse_from_touch off, only device -1 motions with it on, and a real mouse still moves (~1 min;
# CONTROL=1 cuts the fix out of the exported JS and expects failures):
webgpu_tests/web_touch_mouse/run.sh

# Web user:// saves to IndexedDB (platform/web/js/libs/library_godot_os.js, IDBFS persistence, filesystem sync, board 931): a 4 MB and
# a 32 MB save make no long task and no large main-thread put, survive a reload, and a page left or a browser killed mid-save
# keeps the whole old or new file; Chrome and Firefox (~3 min; needs the single-threaded WebGL 2 template):
webgpu_tests/web_userfs_sync/run.sh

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
# (run_native.sh also renders the ambient occlusion runs on llvmpipe, which filters in 8 bits as a weak GPU may, with the SDF in a half float
# (compatibility_software) and packed into RGBA8 (compatibility_packed, OpenGL ES without EXT_color_buffer_float), and runs lighting_2d/particles,
# GPUParticles2D against the SDF, on every renderer; the full Compatibility pass refuses a software rasteriser; task 1036.)
# (These also cover LightingEnvironment2D: SDF ambient occlusion against its formula, volumetric beams and their shadows, one
# environment per viewport; MUTATE=1 has 15 kinds. Its cost benches for the media server are bench/run_media_env.sh and
# bench/run_media_web.sh; TASKS.md 2.93 phase 6.)
# (Also a beam on each PointLight2D shape against the light's own contribution, mutation beam_shape (task 562). For a Compatibility cost use
# GL=zink with bench/run_media*.sh: a Compatibility timing under Xvfb is otherwise llvmpipe, software, not a GPU (TASKS.md trap 159).)
# (And emission, task 542: emission_* runs, 8 swatches of EMISSION and CanvasTexture emission against a formula, 7 mutants; cost bench
# bench/run_emission_media.sh.)
# (And a beam against its light's energy, volumetric_use_energy off and on, beam_en_* runs, mutations beam_energy and beam_energy_leak; task 571.)
# (And the contact-hardening soft shadows, SHADOW_FILTER_CONTACT (task 541): 14 contact_* runs measure the penumbra against its formula and
# check it is smooth, continuous across the shadow map's sector seam, with no leak at contact; 8 of the MUTATE=1 kinds are contact ones.)

# 2D lighting phase 4: TileMapLayer.occlusion_merge draws the union's outline with no seams, and merging off is pixel identical to a
# build without it (BASELINE=<binary>; Vulkan under Xvfb, ~1 min; TASKS.md 4.152). Phase 2: every PointLight2D.shape footprint against
# its formula on Forward+, Mobile (MOBILE=1) and OpenGL (COMPAT=1), `identical` against BASELINE; the shape gizmos by real drags with
# undo, redo and cancel (TASKS.md 4.155):
webgpu_tests/lighting_2d_occluders/run.sh && webgpu_tests/lighting_2d_shapes/run.sh && tests/light_2d_gizmos/run.sh

# All 2D lighting checks in one command (board task 558): the [Light2D] and [Occluder] unit tests, the editor handles, the shared fixture and the
# shapes on Forward+, Mobile and Compatibility, the occluders, and with --web both in real-GPU Chrome (~1 min natively, ~2 more with --web;
# PARTS="unit shapes", SERIAL=1, MUTATE=1, --list; web needs an editor and a nothreads template built with webgpu=yes; TASKS.md 4.161).
# The shapes fixture alone on the web against a native run: webgpu_tests/lighting_2d_shapes/run_web.sh
webgpu_tests/lighting_2d/run_all.sh [--web] [editor binary]

# Forward+ and Mobile canvas light selection (task 949): 500 items under 64 lights, plain and tiled, must test far fewer
# lights than every item against every light (native, under Xvfb, ~20 s). The same project's `sweep` argument is the CPU bench:
webgpu_tests/canvas_light_grid/run.sh [editor binary]

# Soft sun shadows (PCSS) at a short shadow distance (task 1129): the penumbra of casters 1, 15 and 30 m up at 5 and 100 m against
# height x sun size, and the MetaHuman importer's shadows-only hair shell 4 cm over a surface against no shell (8-bit steps). Also a thin roof under a low sun (project/roof.gd, task 1188): nothing under it may be lit, cascades and clipmap.
# Native Forward+ under Xvfb, a few seconds; run after a change to sample_directional_soft_shadow() or the HAIR_SHELL shader:
webgpu_tests/shadow_penumbra/run.sh [editor binary] [metahuman_shaders.h]

# MetaHuman strand pass buffers (task 1199), made-up grooms, no export needed: one copy of each groom for every viewport, a freed
# groom's room reused without disturbing the others, everything freed with the last strand hair and at shutdown with no leaks.
# Native Forward+ under Xvfb, about 30 s; run after a change to metahuman_strand_effect.cpp or metahuman_strand_hair.cpp:
webgpu_tests/metahuman/strand_cache.sh [editor binary]

# Shadow clipmaps and the positional lights' shadow maps, native Vulkan under Xvfb on the real card (the run.sh header lists
# every mode; `all` runs the checks). `floor`: no floor shadows itself under the sun or under low omni and area lights;
# `slab`: light through a thin slab reads its thickness under every light. Both run the area and Dual Paraboloid omni
# cases with rendering/lights_and_shadows/positional_shadow/exact_paraboloid_distances off and on; METHOD=mobile runs them
# under Forward Mobile. Run after a change to the clipmaps, the scene shaders' positional shadow lookups or the
# paraboloid shadow passes:
webgpu_tests/shadow_clipmap/run.sh <editor binary> floor|slab|all

# Eight small Compatibility (OpenGL 3 / WebGL 2) bugs (task 907), one case each: PREMUL_ALPHA_FACTOR, a triangle array with bones, 2D blend
# shapes, unshaded debug draw with two reflection probes, a compressed Texture3D, the RGBA16 half-float fallback, a compressed Texture2DArray and
# a screen texture outside a BackBufferCopy rectangle. Run after a change to drivers/gles3 textures, canvas or the scene draw loop. The web run
# (WebGL 2, real-GPU Chrome under Xvfb, needs the tree's .webgl web template) is the one that can fail the RGBA16 and texture array cases:
webgpu_tests/gl_bugs/run.sh [editor binary]
xvfb-run -a -s "-screen 0 1280x720x24" node webgpu_tests/gl_bugs/run_web.mjs [--template <zip>]

# Texture read-back in the WebGL 2 web build (task 881): get_image_async() through a pack buffer and a fence (no readPixels to client memory),
# byte for byte the same as get_image(), arriving on a screen where nothing changes, a transparent viewport read without a scratch draw. After a
# change to GLES3 texture readback or to draw_if_changed. --bench times 1920x1080 reads every frame (media-bench only):
xvfb-run -a -s "-screen 0 1920x1080x24" node webgpu_tests/gl_readback/run_web.mjs [--template <zip>]

# Texture updates in the Compatibility renderer (task 883): every kind of texture (RGBA8 up to 2048, RGB8, L8, LA8, RGBAH, RGB565, DXT1,
# mipmaps, cube map, array, 3D, a server update to another size) draws what was last uploaded, and in WebGL 2 updating an ImageTexture every
# frame makes one texSubImage2D per mip level, no texImage2D and no texParameter call. After a change to GLES3 texture uploads or to
# GLES3::Texture's filter state. --bench times update() every frame (media-bench only):
xvfb-run -a -s "-screen 0 1920x1080x24" node webgpu_tests/gl_texture_update/run.mjs [--template <zip>]

# Compatibility compressed textures on the web (task 882): a WebGL 2 export with a pack per texture family, loaded in software
# Chrome with extensions hidden to play other devices: which pack is fetched, what stays compressed, the texture memory monitor
# against the GL allocations, and the pixels. After a change to Engine.pickTexturePack(), the web exporter's texture packs or
# the GLES3 compressed format choice. --gpu adds the real card:
xvfb-run -a -s "-screen 0 1920x1080x24" node webgpu_tests/gl_compressed_textures/run.mjs [--template <webgl zip>] [--gpu]

# Compatibility material and global shader parameters (task 858): each kind of parameter changed one at a time and read back as pixels, the global
# storage grown past its first 1,024 slots, and no memory cost for an unused larger buffer_size. After a change to the GLES3 material storage.
# The web run counts the uniform bytes uploaded a frame (4 a changed float) and the global texture's size:
webgpu_tests/gl_material_params/run.sh [editor binary]
xvfb-run -a -s "-screen 0 1280x720x24" node webgpu_tests/gl_material_params/run_web.mjs [--template <zip>]

# User shaders that write a matrix component and then store the matrix whole draw it moved, on the Compatibility renderer natively (tasks
# 1023, 1030, 1033: NVIDIA's compiler lost such writes in spatial, canvas item, sky and fog shaders). Uses the NVIDIA GPU where
# there is one; hidden display (~20 s). Run after any change to the GLES3 material compilers, matrix_store_inc.glsl or how
# ShaderCompiler emits matrix assignments and functions with matrix `out` or `inout` parameters (task 1033):
webgpu_tests/gl_matrix_store/run.sh [editor binary]
# The same in a WebGL 2 export, with Chrome's ANGLE on OpenGL (the card's own GLSL compiler; set the NVIDIA GLX variables):
xvfb-run -a -s "-screen 0 1280x720x24" node webgpu_tests/gl_matrix_store/run_web.mjs [--template <zip>] [--editor <binary>]

# What the Compatibility renderer says about itself (task 840): the pipeline compilation monitors, the PSSM splits, decal atlas and canvas redraw
# debug views (native), and on a WebGL 2 export the GPU time of a measured viewport, dynamic resolution steering by it, and no query call when
# nothing measures. After a change to GLES3 timestamps, shader compiling or the debug draw modes:
webgpu_tests/gl_observability/run.sh [editor binary]
webgpu_tests/gl_observability/run_web.sh <webgl template zip> <work dir> [editor]

# The user-agent sheet's build-time snapshot (task 556, TASKS.md 4.160): the embedded file is current, it reads back equal to a fresh parse rule
# by rule, damaged bytes are refused, a page styles the same from either. Run after any change to ua_stylesheet.css, ua_media.css,
# properties.json, the quirks text, the CSS parser or style indexing; make the file again with modules/html_ui/tests/ua_snapshot/regenerate.sh:
bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*UaSnapshot*"

# A new HtmlView settles after one update, keeps its size and rects, and a size that moves by float rounding is not a resize (task 534,
# TASKS.md trap 156; hidden [.] cases time creation, an inventory count change and a flight of 8 ghosts):
bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[NewView]*"

# HtmlView's first update in a baked web export in real-GPU Chrome, against the Control port: compile trace, CPU profile, rounds
# (README.md there; TASKS.md 4.156). Counts of the WebGPU calls of the first draw (task 793: the bytes it writes through queue.writeBuffer; any
# export, needs Chrome and playwright-core, no quiet machine): xvfb-run -a node webcalls.mjs <export> r.json && calls_summary.py r.json --budget-kb 900
webgpu_tests/html_web_first_update/

bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*CanvasLighting2D*"

# Scaling guards for HtmlView (task 627, counts and no timings, so they run in the CI unit tests and need no GPU): one change (a text edit, a
# style change, an appended row, a frame of the clock, the next find match) is made on a page of 250 elements and on one of 8,000, once for each
# page feature (typewriter running and finished, text effect, blend mode, CSS counters, input prompts, slots, find in page), and what it cost
# (elements restyled, boxes laid out again, blocks laid out, chunks and ops recorded, nodes walked) must not have grown with the page; the first
# update may follow the page, not outrun it; nested flex and nested blocks cost in proportion to the depth, and the edit of a leaf not to the depth.
# A control case shows the check does flag a change that reaches every row. A new page feature is one more row of features() in the header.
# The counts are printed (COUNTS scale guard ...) with --verbose; the older counter tests beside the code they guard are [Scale][Has], [Scale][Nth],
# [Scale][Ids], [Scale][Registry], [Scale][Transitions], [Perf][Counts][FlexNesting] and [Paint][Chunks]:
bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[HtmlUI][Scale]*"

# The benchmark's two newer screens (task 627), dialogue (a typewriter line, CSS counters, an input prompt, a blended glow over 300 chips) and
# deep_nesting (40 panels inside each other and a six-level row, card, row menu), run beside the others by modules/html_ui/tests/bench_vs_control/run.sh
# (--only dialogue,deep_nesting). The benchmark needs a real GPU and a quiet machine, so it is not in the CI unit tests: it goes through the build
# queue on the media server (`pb proc media-bench`; webgpu_notes/pending/627.md has the job file) and --check compares it with baseline.json:
modules/html_ui/tests/bench_vs_control/run.sh --only dialogue,deep_nesting --check

# HTML UI layout in the browser: the parity fixtures laid out by a web template in Chrome and compared with the same references as the native
# run, for faults that only the wasm build has (task 1227: every scroll container had a wrong scroll size there, and parity was 100% natively). 40 s:
xvfb-run -a -s "-screen 0 1280x720x24" node modules/html_ui/tests/parity/run_web.mjs --template <godot.web.template_release.wasm32.nothreads.dlink.zip>

# The slim build options of html_ui (task 626, webgpu_notes/guide/building.md "Slimming the HtmlView module"): a web template built with
# html_ui_tester, html_ui_3d, html_ui_video_controls, html_ui_hyphenation or lottie off exports a page that uses every part, draws it in real-GPU
# Chrome, and says once in the console for each part that is missing (and nothing for those that are there). --left-out names what the template lacks:
xvfb-run -a -s "-screen 0 1280x720x24" node modules/html_ui/tests/slim_web/run.mjs --template <godot.web.template_release.wasm32.nothreads.dlink.zip> --left-out tester,3d,video,hyphenation,lottie

# The docs site's HTML and CSS playground (task 662, modules/html_ui/playground/ and godotwebgpu-docs tutorials/ui/html_ui/playground.rst): serves a
# built docs site (`./godot-webgpu-site.sh build` there; the export is in _static/playground/engine/), opens the page in real-GPU Chrome, types CSS and HTML
# and reads a pixel of each pane (Godot's WebGL 2 export and the browser's sandboxed iframe), reopens the link from the address, sends 20,000
# elements (over the view's limit) and checks the engine still answers, and opens a manual example through its "Open in the playground" link.
# modules/html_ui/playground/export.sh makes the engine files from a WebGL 2 template (its header has the scons line):
xvfb-run -a -s "-screen 0 1600x1000x24" node modules/html_ui/tests/playground/run.mjs --site <godotwebgpu-docs/_build/html>

# Weather kept out of rooms (WeatherExclusion3D), the overcast sky (Environment.atmosphere_overcast) and
# BaseMaterial3D.disable_wetness, as numbers read off native Vulkan renders under Xvfb (~1 min); [only] rooms, sky or material:
webgpu_tests/weather_shelter/run.sh bin/godot.linuxbsd.editor.x86_64

# rendering/textures/streaming/import_3d_textures_as_streamed, headless (~20 s): what each texture's .import points at with
# the setting on and off, the opt-outs, and no reimport loop:
webgpu_tests/texture_stream_setting/run.sh bin/godot.linuxbsd.editor.x86_64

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

# Deferred shader extras (board task 800): a web export of a game the baker takes for 2D never fetches index.shaders_extra.bin; one that
# builds a 3D scene at run time and turns TAA on (names built from pieces, so the scan misses them) fetches it, draws the picture and has no
# console error. Real-GPU Chrome under Xvfb, ~1 min; MUTATE=1 makes the page fetch the extras at start and the check must then fail:
webgpu_tests/web_shader_extras/run.sh

# First 3D frame (board task 1223): on the web a viewport's first 3D frame waits for the pipelines compiling in the background; a viewport
# drawn once does not wait and still gets its picture, and a view without separate specular next to one with it draws. Real-GPU Chrome under
# Xvfb, ~30 s, takes "pb lock gpu"; MUTATE=1 never draws the one-shot viewport and the check must then fail:
webgpu_tests/first_draw_wait/run.sh

# Lights, decals, reflection probes and fog that appear in a scene that had none still draw, and their code goes again (board task
# 1232). Native Vulkan and real-GPU Chrome under Xvfb, compared with each other, ~30 s, takes "pb lock gpu":
webgpu_tests/late_features/run.sh

# The shaders the engine only makes while a game runs are in a web export's bake (board task 1207): Trail3D, the weather's rain,
# lens and spray, HtmlView's and HtmlView3D's, camera local exposure and the web's depth writing. Real-GPU Chrome under Xvfb,
# ~1 min, takes "pb lock gpu"; an EDITOR_BIN built without the task lists the misses:
webgpu_tests/runtime_shader_bake/run.sh

# Forward Mobile web export is baked (board task 999): exports a small Mobile 3D project and requires 0 shaders converted to
# WGSL in the page, and first that a command line export from an editor without wgsl_convert_cli beside it (task 1001),
# or started with --headless (task 1005), fails, and that shader_baker/allow_unbaked lets the headless one through. Real-GPU Chrome under Xvfb, ~1 min; MUTATE=1 exports with such an editor and shader_baker/allow_unbaked on, and
# the check must then fail:
webgpu_tests/web_mobile_bake/run.sh

# NaN containment: one NaN pixel through every bokeh DOF mode, glow, SSR and auto exposure, natively on Forward+ and
# Mobile (needs a display or xvfb-run; ONLY=dof,glow,ssr,exposure narrows it); the matrix's *_nan arms are the web side:
webgpu_tests/dof_nan/run.sh

# Depth of field must leave the silhouette of an in-focus object as it is (board task 1179): a disc at the focus
# distance before a flat background, on and off, every bokeh shape and quality, with and without MSAA, on Forward+,
# Mobile and Compatibility (1183; METHODS=gl_compatibility narrows it, GL_CARD=0 runs it on llvmpipe) (needs a display
# or xvfb-run, and a real card). On Forward+ it also checks that the bokeh of a physically sized blur at the default
# shape and quality is round and solid (1180), with the hexagon as the control. Everywhere: the blur of a bright object in
# front of the focus spreads into the sharp pixels of the tiles beside it (1184), and a small bright point keeps its light
# (1185, and 1191 for Compatibility):
webgpu_tests/dof_edges/run.sh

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

# The contact shadow project setting runs no pre-pass until a shadowed light will draw them (native Vulkan Forward+,
# windowed under Xvfb, ~30 s, TASKS.md 4.126), and omni, spot and area lights' contact shadows darken the floor beside a
# box that casts no shadow map shadow, up to max_positional_lights of them, nearest first; blur leaves no dither and the
# end of the ray no hard step, the edge softens away from the caster, and lamps show and save the settings (task 1084):
webgpu_tests/contact_shadow_cost/run.sh

# An area light's soft shadow has no dot grid in its penumbra at qualities 2 to 5, native Vulkan Forward+ and Mobile under
# Xvfb (~15 s, task 1220):
webgpu_tests/area_shadow_grid/run.sh [editor] [out] [WebGPU template zip]  # with a template, in Chrome too

# ShaderRD survives one variant failing to compile (a DEV_ENABLED hook fails it; TAA enables a group mid-run), native
# Vulkan Forward+ windowed under Xvfb, needs the dev_build editor (~30 s, TASKS.md 4.131):
webgpu_tests/shader_rd_group_failure/run.sh

# RenderingServer tick()/pre_draw() reach the render thread under the Separate model (an interpolated MultiMesh uploads
# no buffer off it), native Vulkan windowed under Xvfb (~15 s, TASKS.md 4.131):
webgpu_tests/render_thread_tick/run.sh

# The game exits when it quits (native Vulkan Forward+ under Xvfb, ~2 min): after 30 frames under every thread model
# (task 170), and in its opening frames with low priority tasks queued, a threaded load running or pipelines still
# compiling, under Safe and Separate (task 1204):
webgpu_tests/render_thread_quit/run.sh [godot binary]

# Glyph atlas uploads are batched once per frame, so adding many glyphs in one frame does not grow the upload staging blocks
# (sixty labels in one frame; windowed Vulkan under Xvfb on a real GPU, board task 536):
webgpu_tests/text_atlas_staging/run.sh

# Threaded loads with sub-threads load each sub-resource once (headless, ~20 s, TASKS.md 4.125):
webgpu_tests/resource_subthreads/run.sh

# SceneTree.transition_to_scene() always finishes (tasks 600, 604, 608): 30 starts each of a change that loads a prefab on the main
# thread (blocking, and load_threaded_request) while the new scene's script preloads it, 8 processes at a time, headless, ~10 s.
# The editor of 22 December (e9c203c08) hangs in every one, the fix (cec7761980c, ResourceLoader waits give up the unlockable locks) in none:
webgpu_tests/scene_transition_threads/run.sh [godot binary]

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

# Shape and point queries that ask for fewer results than there are bodies, on all three physics engines (task 1173):
webgpu_tests/box3d_query_limits/run.sh

# HeightmapTerrain3D (modules/terrain, TASKS.md 2.82) on native Vulkan Forward+: unit tests, collision against get_height_at()
# on all three physics engines, ring cracks and LOD pops at speed; `bench`, `shots` and `video` as the second argument:
webgpu_tests/terrain/run.sh bin/godot.linuxbsd.editor.dev.x86_64

# WaterSurface3D refraction (task 566): flat water must show the seabed unshifted and without an edge band from a low, a
# high and a level camera, waves must still bend it; native Vulkan Forward+ in a window (~1 minute), then the same in a
# web export on the real GPU (web.sh <template.zip>, hold the gpu lock). Fails on a binary from before the fix:
webgpu_tests/water_refraction/run.sh
webgpu_tests/water_refraction/web.sh bin/godot.web.template_release.wasm32.nothreads.zip
# WaterSurface3D.receive_fog off keeps the fog off the sea (native; lavapipe will do):
webgpu_tests/water_fog/run.sh

# Physics ray cost for spatial audio, natively and in nothreads/threads web exports on all three engines, threaded and
# not (npm install once; ~5 min; AUDIO_RAYS_THREADS=<n> for the scaling sweep). The source of SPATIAL_AUDIO_DESIGN.md §2:
webgpu_tests/audio_rays/run.sh

# Load-ramp benchmark -- the source of webgpu_site/FEATURE_COMPARISON.md's performance table: each ramp adds content until 20 fps, on native
# Vulkan/Compatibility, stock WebGL 4.7.2, WebGPU Mobile/Forward+ and Firefox (~63 min, needs an idle real GPU), then
# regenerate the table between that page's perf-table markers (never hand-edit it):
cd webgpu_tests/benchmark && ./run_ramp.sh && python3 readme_perf_table.py results_ramp/<date> --write

# Release preflight, once before a pull request to main (task 666; building.md "Release preflight"): in pool worktrees through bq on
# CHI, the CI builds this machine can make and their tests: a release template with the whole unit suite, the double precision editor,
# the template without 3D, the minimal template, the GCC sanitizer editor's link, and the Mono editor's --doctool check plus a clang
# -Wconditional-uninitialized pass over the files changed since origin/main (MSVC's C4701). One summary line and one log per build;
# about 40 minutes warm, over an hour cold (WT_PREFIX=pf- WT_COUNT=6 for a pool of its own when the standing slots are taken):
webgpu_tests/release_preflight.sh --task <board id>

# Full local CI (rebuilds engine + runs everything, mirrors CI):
./webgpu_tests/local_ci.sh                 # rebuild + re-export + full suite
./webgpu_tests/local_ci.sh --quick          # shader corpus + scene smoketest only, no rebuild
./webgpu_tests/local_ci.sh --no-safari      # skip Safari (no AppleScript needed)
./webgpu_tests/local_ci.sh --no-export      # rebuild but keep the existing exports
./webgpu_tests/local_ci.sh --no-dlink       # skip the dlink templates
./webgpu_tests/local_ci.sh --dev-mode       # build with dev_mode=yes (werror), as CI does
./webgpu_tests/local_ci.sh --on-desktop     # open the test browsers on your display (default on Linux: its own Xvfb)
./webgpu_tests/local_ci.sh --no-real-gpu    # skip the real-GPU tiers (on by default when Vulkan lists a GPU)

# Compatibility renderer shadow passes (task 846): the cap on shadowed lamps per object, no pass for a sun that leaves an object out or for a
# faded shadow, and the nearest lamps kept past max_renderable_lights (draw calls and pixels). --web adds the WebGL 2 export. A few seconds:
webgpu_tests/shadow_pass_cap/run.sh
webgpu_tests/shadow_pass_cap/run.sh --web bin/godot.web.template_release.wasm32.nothreads.webgl.zip
# Compatibility lights every shadowed light in the one base pass (task 845): 200 objects, 1 to 8 shadowed lamps and a sun,
# one draw each, pictures against Forward+'s, and a material with too many textures keeping passes; the sun's shadow under
# the orthogonal camera in Forward+, Forward Mobile and Compatibility (task 1032). Vertex lit, the sun and its shadow are
# summed before the encode: no pixel brighter with the shadow on, and Forward+'s picture (task 860). A shadow to opacity
# floor over a background is as clear and as opaque as Forward+'s, under a sun, a lamp and both (task 1038). After a change to the
# light passes, scene.glsl's shadow or light code, or a texture unit the scene renderer takes. Under a minute:
webgpu_tests/base_pass_shadows/run.sh
webgpu_tests/base_pass_shadows/run.sh --web bin/godot.web.template_release.wasm32.nothreads.webgl.zip

# Compatibility renderer, which shadow passes are redrawn (task 864): a sun's far splits every second or fourth frame, and only the cube
# faces of an omni light that something changed in; shadow triangle counts, and pictures against a full redraw, also frame by frame while
# casters move under a turning camera (a kept split must not flicker). A few seconds, after a
# change to the shadow scheduling in drivers/gles3 or renderer_scene_cull.cpp's omni and directional shadow culling:
webgpu_tests/shadow_redraw/run.sh

# Compatibility renderer, one directional split filtered a pixel (task 862): the split is picked from the depth first, the next one filtered
# only inside the blend band. Rewrites the exported scene shader in Chrome so each pixel shows its sample_shadow() calls and fetches, for
# 1, 2 and 4 splits, blend on and off, hard, 4-tap and 9-tap filters; --shots also saves the pictures, to compare two templates. ~1 min,
# after a change to the directional shadow code in drivers/gles3/shaders/scene.glsl:
webgpu_tests/shadow_cascade_filter/run.sh [--shots] [webgl template zip]

# Compatibility renderer, shadow textures are given back and shared (task 866): shadow textures alive, their bytes and allocations, counted
# in Chrome on a WebGL 2 export: 1, 4 and 16 lights freed, hidden or with shadows off leave none, an omni light's slot takes a spot light and
# the other way, 100 short-lived lights make one, a viewport that stops drawing gives its back, and pictures match throughout. ~2 min, after
# a change to the shadow atlas or directional shadow textures in drivers/gles3:
webgpu_tests/shadow_memory/run.sh [webgl template zip] [editor binary]

# Compatibility renderer, shadow edges follow the settings (task 865): sun, spot and omni edge widths at every soft shadow quality and at
# half and double shadow_blur, sun and spot held against Forward+ and omni against spot. Native, under Xvfb on the real card, under a
# minute, after a change to shadow filtering or shadow bias in drivers/gles3:
webgpu_tests/shadow_filter_quality/run.sh

# Several views of one world in the Compatibility renderer (task 869): a lamp left out of one view's buffers takes no other view's place in them,
# a reflection probe without shadows samples none, a decal one camera leaves out stays out (pixels against Forward+, draws per view). --web adds
# the WebGL 2 export. About a minute:
webgpu_tests/gl_view_state/run.sh
webgpu_tests/gl_view_state/run.sh --web bin/godot.web.template_release.wasm32.nothreads.webgl.zip

# Compatibility renderer, omni and spot normal bias (task 955): a box on a floor of one quad and of many casts the same shadow, the spot
# light's ends where Forward+'s does, at every soft shadow quality and two bias settings, with no acne. Native, under Xvfb on the real
# card, about a minute, after a change to shadow bias or the positional shadow lookup in drivers/gles3:
webgpu_tests/shadow_receiver_offset/run.sh

# OmniLight3D dual paraboloid shadows in the Compatibility renderer, which draws them as cube shadows (task 867): the shadow is there, no
# error, and the shadowed pixels match native Vulkan's (Forward+ reference; Mobile and Compatibility within 1% of the picture). --web adds
# the WebGL 2 export in headed Chrome. Under Xvfb on the real card, ~1 min:
webgpu_tests/omni_dual_paraboloid/run.sh
webgpu_tests/omni_dual_paraboloid/run.sh --web bin/godot.web.template_release.wasm32.nothreads.dlink.webgl.zip
```

`local_ci.sh` builds the editor, the two dlink web templates (the nothreads one a compile check only; the threaded one is what WebRTC's `threads_dlink` variant loads) and the **non-dlink nothreads** one, which with the editor is the pair the scene smoketest exports with. It re-exports every scene from them before testing, so a green run reflects the working tree. It sources `$EMSDK_ENV` (default `~/emsdk/emsdk_env.sh`) itself when `emcc` is not on `PATH`.

**CI builds with `dev_mode=yes`, which implies `warnings=extra werror=yes`; none of the commands above do.** A warning that is fatal in CI is invisible locally: this is how an unused-variable error kept 🧪 WebGPU Tests red for two days while every local tier was green. Run `./webgpu_tests/local_ci.sh --dev-mode` before assuming a local green means CI will agree. Three more breaks only `main`'s 🔗 GHA catches (`webgpu_notes/TASKS.md` §3 trap 112): a new enum on a builtin Variant type such as `Color` breaks godot-cpp (bind an `int` and plain constants instead); `near`/`far` are macros on Windows; and a call into code behind `#ifndef _3D_DISABLED` must be guarded too, or the minimal template fails to link. After engine API or `scene/` changes, build `platform=windows use_mingw=yes target=template_release d3d12=no` and the minimal template (`linux_builds.yml`'s flags) before a PR to `main`.

Main's 📊 Static checks run `prek` over **every file the merge brings**, notes, result JSON and helper scripts under `webgpu_notes/` included, and when they fail no build runs. Before a PR to `main`, run `pre-commit run --from-ref origin/main --to-ref HEAD` with the fixes staged (pre-commit stashes unstaged changes and checks the committed text), `webgpu_notes/TASKS.md` §3 trap 75. A new folder under `tests/` must also be added to the tests unit in `scu_builders.py`, or CI's `scu_build=yes` GCC sanitiser editor fails to link it an hour into the run (trap 74).

On GitHub, `🔗 GHA` (`runner.yml`) builds everything on a push to `main` and drafts a release. The Linux sanitiser editors (ASan/UBSan/TSan, `linux_builds.yml`'s `sanitizers-linux` job) run in the same workflow, but the release does not wait for them, since they ship nothing; the release does ship a Linux `precision=double` editor (`-linux-double.zip`) alongside the three standard editors. To build only an editor, run `🐧 Linux editor`, `🍎 macOS editor`, `🏁 Windows editor` or `🖥️ All editors` (`.github/workflows/editor_*.yml`) from the Actions tab; each uploads the editor zipped by `.github/actions/package-editor`, exactly as a release ships it. Editors must be zipped on the runner that built them: `actions/upload-artifact` drops Unix permissions, which is how every Linux and macOS release up to v1.5 shipped an editor that could not start (§3 trap 41). Keep the manual workflows' flags in step with the release editor jobs in `*_builds.yml`.

On Linux, `local_ci.sh` re-runs itself under `xvfb-run` so the headed test browsers never take focus or cover the desktop. Headed Chrome keeps the real GPU there and its canvas composites; Firefox gets the real adapter and runs (smoketest, WebRTC), but cannot composite a WebGPU canvas on Xvfb, so its three pixel checks (fog, font, screenshot comparison) report SKIP: run them with `--on-desktop`. Headless Chrome gets no WebGPU adapter at all since Chrome 156.0.8078.79. Run other window-opening tiers the same way: `xvfb-run -a -s "-screen 0 1920x1080x24" <command>`.

Every Playwright launch in these tiers must set `headless` explicitly (`headless: isCI`, or `false` for real-GPU runs): Playwright defaults to headless, where Chrome gets only the swiftshader fallback adapter and loses the WebGPU device at the first canvas present. A failure that comes and goes with startup time, which is how `webrtc_parity` bisected to an innocent commit (`webgpu_notes/TASKS.md` §3 trap 43).

SPIR-V dump validation and the smoke/scene-smoketest tiers need a full editor + web template build first (see `webgpu_tests/README.md` for exact commands and `GODOT_DUMP_SPIRV` env var usage). `webgpu_tests/shader_corpus/expected_failures.json` is the baseline of known/accepted conversion failures (Vulkan-only shader variants never used by the WebGPU runtime, each with its reason): CI only fails on failures *not* in that baseline.

With Tint gone there is no second converter to compare against, so the interface checks compare with **stored references** made from Tint's output when SPIRV-Cross replaced it: `webgpu_tests/spirv_cross_eval/interface_reference.json` (bindings, kinds and override ids of every engine variant, 311 on 2026-10-28, read by `compare_interface.py`) and `webgpu_tests/wgsl_text_scan/scan_reference.txt` (the driver's WGSL text-scan facts, read by `wgsl_text_scan/run_tests.sh`). `webgpu_tests/converter_smoke/run.sh` runs both (`webgpu_notes/work/smoke.sh` forwards to it). They are the only check, short of rendering, that bind-group layouts and pipeline constants still line up. A reference module missing from the candidate fails. After a deliberate interface change, regenerate them (`compare_interface.py --write`, `WRITE_REFERENCE=1 run_tests.sh <run>`) and say why in the commit. Every offline tier that drives the converter takes `WGSL_CONVERT_CLI=<path>` (default `bin/wgsl_convert_cli`).

# WebGL 2 deferred shader compile (compiles begun at start-up, read at first bind; task 565, TASKS.md 4.166): five shader paths still draw, a
# shader that fails at the GL level still reports its error at first draw, no status reads before _ready; real-GPU Chrome, hidden display,
# under the gpu lock (~1 min). webgpu_tests/gl_perf/parity.sh <base> <new> for pixel parity of two WebGL templates.
webgpu_tests/gl_perf/deferred_compile.sh <webgl template zip> <work dir> [editor] --max-boot-reads 10

# How the WebGL 2 export presents its frame (task 831): no kept drawing buffer or canvas depth buffer, no copy of the canvas per frame, the
# picture kept on frames that draw nothing, direct-to-screen viewports against ordinary ones (web exports have it on by default, so the
# ordinary modes force it off; the autoX ones are the default); real-GPU Chrome, hidden display (~1 min). --browser firefox, --mutate.
webgpu_tests/web_present/run.sh <webgl template zip> <work dir> [editor]

# The same direct-to-screen pictures natively (task 941): a direct-to-screen viewport must be presented, and be the picture the
# ordinary path draws (2D with a clip rect, SCREEN_UV and FRAGCOORD; 3D under it); Compatibility, hidden display (~1 min).
# Also where a viewport attached to part of the window lands, from the top left, also after the window grows (task 977).
webgpu_tests/web_present/native.sh <work dir> [editor]

# rendering/gl_compatibility/direct_to_screen natively (task 856): the main viewport drawn straight into the window takes no texture,
# and looks the same when a screen texture, CanvasGroup, 3D, HDR 2D, transparency, a resize or a screenshot takes it back (~2 min).
# web_present/run.sh has the same on WebGL 2, with the GL call counts.
webgpu_tests/web_present/auto.sh <work dir> [editor]

# The first read of the root viewport's texture in a WebGL 2 export with the default settings (direct_to_screen on, card 1092):
# get_image_awaitable() before the first frame, on an idle scene and after frame_post_draw, and get_image(); real-GPU Chrome,
# hidden display (~30 s).
webgpu_tests/web_first_read/run.sh <webgl template zip> <work dir> [editor]

# A lost WebGL context in the WebGL 2 export (task 835): no alert, the game keeps running and can save, the page reloads once on
# restore and draws the same 2D and 3D picture, a second loss offers a button, a cancelled event keeps the page; real-GPU Chrome,
# hidden display (~1 min).
webgpu_tests/web_context_lost/run.sh <webgl template zip> <work dir> [editor]

# The WebGL 2 export skips drawing unchanged frames (task 833): no GL draw calls on an idle scene, TIME shaders, particles,
# AnimatedTexture and accumulating viewports go on moving, keys, resizes and `await frame_post_draw` still work, and a control export
# with the setting off draws every frame; real-GPU Chrome, hidden display (~1 min).
webgpu_tests/web_idle_frames/run.sh <webgl template zip> <work dir> [editor]

# The size of the web canvas (task 832): the html/canvas_max_pixel_ratio and canvas_max_pixels ceilings at device pixel ratios 2 and 3, no
# DOM reads on a steady frame, one reallocation per resize, ratio changes, a script resizing the canvas, fullscreen; real-GPU Chrome, hidden
# display (~1 min). --counts-only prints the numbers for a template without the change.
webgpu_tests/web_canvas_size/run.sh <webgl template zip> <work dir> [editor]

# The start of a WebGL 2 and a fallback export (task 837): one throwaway WebGL context (released), one Emscripten glue downloaded
# before the first frame, no WebGL 1 paths in the WebGL glue; real-GPU Chrome, hidden display, needs the editor and both release
# templates (~5 min with the export). --counts-only prints the numbers for a tree without the change.
OUT=<scratch> webgpu_tests/web_light_start/run.sh

# The fixed GL calls of a settled WebGL 2 frame (task 841): element buffers not rebound, no framebuffers made per frame, the
# tone map block and area light tables not resent; real-GPU Chrome, hidden display, under the gpu lock (~1 min):
webgpu_tests/gl_perf/frame_costs.sh <webgl template zip> <work dir> [editor]

# The light and probe lists the Compatibility renderer keeps between frames (task 849): lights and a probe that move, appear,
# disappear and change masks still light the right tiles, with one view and two, and a still frame sends no light or shadow
# block; real-GPU Chrome, hidden display, under the gpu lock (~2 min):
webgpu_tests/gl_perf/light_lists.sh <webgl template zip> <work dir> [editor]

# 2D polygons on WebGL 2 (task 899): 4 GL calls a polygon a frame at 1, 100 and 1,000 polygons, textured and not, and the same
# pixels as meshes with the same vertices (colours, texture, modulate, material, instance uniform, lights, clipping, other
# commands in between); real-GPU Chrome, hidden display, under the gpu lock (~1 min). Run after a change to the canvas
# renderer's polygon draws or canvas.glsl's draw data:
webgpu_tests/gl_polygons/run.sh <webgl template zip> <work dir> [editor]

# Runs of 2D polygons on WebGL 2 (task 943): consecutive polygons of one texture and material are one draw (GL calls a
# polygon for Polygon2D with one texture, per-vertex colours, two textures turn about and Line2D), and the cases picture is
# the same as with each polygon on its own (strips, instance uniforms, VERTEX_ID, lights, clipping, a polygon too large to
# copy); real-GPU Chrome, hidden display, under the gpu lock (~1 min). Run after a change to the canvas renderer's polygon
# draws or canvas.glsl's draw data:
webgpu_tests/gl_polygon_runs/run.sh <webgl template zip> <work dir> [editor]
# Native OpenGL (task 1140): there a polygon of more than 16 vertices joins a run only on a canvas kept from an earlier
# frame, since uploading it every frame costs more than its draw call. Counts the draws of small and large polygons, still
# and moving, and compares the pictures of runs and single polygons; editor only, hidden display (~30 s):
webgpu_tests/gl_polygon_runs/native.sh [editor] [work dir]

# 2D rect batches in the Compatibility renderer (task 900): a batch sets its 8 instance attribute pointers and draws, without
# a vertex array bind, enable or divisor, and rects in shared batches draw the same pixels as rects each in a batch of its
# own (nine-patches, primitives, meshes, multimesh, lights, clipping, more rects than one instance buffer); real-GPU Chrome,
# hidden display, under the gpu lock (~1 min). Then native: the normal, specular and emission maps stay bound across materials
# (task 945). Rects of different textures share a batch of up to 8 (task 916), with the pictures of an export with
# max_batch_textures=1. Run after a change to the canvas renderer's batches, instance attributes or material and map binds:
webgpu_tests/gl_rect_batches/run.sh <webgl template zip> <work dir> [editor]

# What a canvas item costs by its state in the Compatibility renderer (tasks 951, 952): a Polygon2D (a mesh command) costs at
# most 8 GL calls a frame, and 1,000 rects whose modulate changes every 4 are one draw; the same pixels as through the
# per-attribute path (multimeshes) and with every rect its own batch; real-GPU Chrome, hidden display, under the gpu lock
# (~1 min). Run after a change to the canvas renderer's mesh draws, batch splits or blend state:
webgpu_tests/gl_item_state/run.sh <webgl template zip> <work dir> [editor]

# Windows browsers (task 984): a LOCAL tier, on the PC with the Windows 11 VM only. A WebGL 2 export of the html_ui pixel pages
# (filter, backdrop, mask, blend, gradient, text effects, 3D) in the VM's Chrome and Firefox (ANGLE on Direct3D 11, WARP): fails
# on a main thread stall over 5 s, a lost context, a console error, a failed link, or a program that takes over 2 s to link on
# its own. --site <folder> shows any other export instead. It fails on the shader Tuckr was published with (84 s):
# --extra <VM folder>/evidence/tuckr-2026-12-26/programs. ~6 min plus the export. Run after a change to a Compatibility or
# html_ui shader, and once before a release:
webgpu_tests/windows_browsers/run.sh [--template <webgl template zip>] [fixture ...]

# A canvas material whose program does not link is left off, not the item (task 983): a CanvasGroup still shows its children,
# native OpenGL 3 on a hidden display (~20 s). Run after a change to the Compatibility canvas renderer's binds or groups:
webgpu_tests/gl_failed_material/run.sh [editor]

# Canvas groups in the Compatibility renderer (task 901): groups apart from each other (opacity, clip-only, HtmlView) share one
# pass into the back buffer and one on the target, and clear their own area, not the screen; counts on WebGL 2 in real-GPU
# Chrome, then identical native (OpenGL 3) pictures with and without GODOT_NO_CANVAS_GROUP_RUNS=1 (~2 min). Run after a
# change to the canvas renderer's groups, back buffer or item loop:
webgpu_tests/gl_canvas_groups/run.sh <webgl template zip> <work dir> [editor]

# HDR 2D blended in linear light in the Compatibility renderer (task 920): sprites, blend modes, polygons, a CanvasGroup, a 2D
# light, shader colours, screen reads, 3D with a 2D background, glow of bright 2D and HDR viewports on 3D, cell by cell against
# Forward+ on OpenGL 3 and, with TEMPLATE naming a WebGL 2 template, in real-GPU Chrome (~1 min). After a change to the GLES3
# canvas colours, render target formats, the blit to the screen or how 3D and 2D share a render target:
webgpu_tests/gl_hdr_2d/run.sh [editor] [work dir]

# CPU work per 2D canvas command in the Compatibility renderer (task 904): textures looked up once a batch, lights tested near
# each item, a material and the three map units bound once, counted from the renderer's `--verbose` line, and the same picture
# with a texture change at every command; native editor on a hidden display (~20 s). Run after a change to the canvas renderer's
# command recording, light selection or batch binds:
webgpu_tests/gl_canvas_cpu/run.sh [editor] [work dir]

# The Compatibility renderer draws an unchanged canvas from the batches it recorded before (task 917): a HUD with polygons,
# meshes, text, textures, materials, a SubViewport, lights and HtmlView is changed one thing at a time, and every picture,
# the frame right after each change and a settled one, must match the run with GODOT_NO_CANVAS_REPLAY=1. Then the HUD changes
# every frame and every other frame: it must stop being looked at for a change (task 1161), and be replayed again once still.
# Run after any change to what rasterizer_canvas_gles3.cpp records from an item, or to when it replays. GODOT_CANVAS_WORK_LOG=1 prints what each canvas recorded or replayed:
webgpu_tests/gl_canvas_replay/run.sh [editor] [work dir]
# The same on WebGL 2 (a web export in headed system Chrome on the card; PLAYWRIGHT_DIR, `pb lock gpu` first):
WEB_TEMPLATE=<webgl web template zip> webgpu_tests/gl_canvas_replay/run.sh [editor] [work dir]

# The memory of the Compatibility renderer's 2D instance data pool (task 903): under 2 MiB of buffers at start, six more canvases
# and eight viewports add under 1 MiB, a frame that grows the pool draws the same picture, and it is given back after an idle.
# Native OpenGL 3 (also with item_buffer_size 128 and with the instance data textures of task 945) and, with a template, WebGL 2 in
# real-GPU Chrome (~1 min); - instead of a template runs native only. Run after a
# change to the canvas renderer's instance buffers or its item list:
webgpu_tests/gl_canvas_pool/run.sh <webgl template zip | -> <work dir> [editor]

# 2D shadows in the Compatibility renderer (task 902): a light draws only the occluders it reaches and only when something
# changed (8 lights, 500 occluders: 0 occluder draws a frame still); 16 changes to lights, occluders, viewports and the atlas
# give the same picture as made before the first frame. WebGL 2 in real-GPU Chrome and native OpenGL 3 (~3 min). Run after a
# change to the canvas renderer's shadow pass, the viewport's shadow loop or the occluder setters:
webgpu_tests/gl_shadows_2d/run.sh <webgl template zip> <work dir> [editor]

# What WebGL 2 refuses or a weak device lacks, on the Compatibility renderer (task 906): 2D shadows without float linear
# filtering, HDR 2D without float colour buffers, the particle collision heightfield, meshes with normals and no tangents, and
# materials with many textures on 16 texture units, which keep every renderer feature that fits (task 1009: decals, projectors,
# area lights, probes, lightmaps, shadows, screen and depth textures, sky shaders), and the user's 32-bit float textures with
# linear filtering, updated from the same Image (task 1010). The page hides the extension or reports 16 units; every draw is
# followed by getError and every program's samplers are counted. A second export draws canvas items from the instance data
# texture. Real-GPU Chrome, hidden display (~4 min). Run after a change to the 2D shadow atlas, texture format conversion, render
# target formats, engine texture units, scene.glsl or canvas.glsl samplers, or particle collision:
webgpu_tests/gl_limits/run.sh <webgl template zip> <work dir> [editor]

# More than 15 lights on a 2D item in the Compatibility renderer (rendering/2d/lighting/tiled_lights, task 918): 16, 32 and
# 64 lights against Forward+, 12 lights the same with the setting on as off, and with a WebGL 2 template the same pictures
# in real-GPU Chrome and no extra draw (~3 min). After a change to the GLES3 canvas light loop or CanvasLighting2D's tile lists:
webgpu_tests/gl_tiled_lights/run.sh <work dir> [editor binary] [webgl template zip]

# A contact-hardening 2D light compiles its shadow code only into the programs of what it shadows (task 905): counts the canvas
# programs compiled on OpenGL 3. It also checks that the setting rendering/gl_compatibility/fixed_2d_contact_shadow_edge (task
# 1003) compiles no contact code and draws as a PCF13 light does. After a change to GLES3 canvas batching or specializations:
webgpu_tests/gl_contact_variants/run.sh [editor binary]

# The author rule index shared between views that link the same sheet files (task 564, TASKS.md 4.165): share, stale on edit or hot reload,
# equal to a private index:
bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*SharedSheets*,*[NewView]*"

# What a WebGL 2 export allocates and copies (task 880): a render target gets a depth buffer only when 3D is drawn straight into it, depth is
# resolved and copied only for a reader (screen/depth textures, SSAO, light shafts, XR), and glow, light shafts and camera finish buffers go
# when the effect is off (two viewports of different size rebuild nothing). Counts from the page's GL context; real-GPU Chrome, hidden display
# (~1 min). Run after any change to the Compatibility render targets, render buffers or post chain; --shots <dir> saves the pictures.
# Also what is told unread with glInvalidateFramebuffer (task 834): nothing on desktop; with an Android user agent, the calls a frame and what
# each covers, and each scene again with whatever was invalidated cleared to garbage, as a phone's GPU may leave it, which must not change the
# picture (--mutate proves that check can fail):
webgpu_tests/gl_buffers/run.sh <webgl template zip> <work dir> [editor]

# Skinned meshes on the Compatibility renderer (task 876): each skinned pose (4 and 8 weights, normal maps with mirrored tangents, no tangents, blend shapes, 2D) equals the
# same pose skinned in GDScript, and the skinning pass costs 6 GL calls a surface and one skeleton upload a frame (1, 20 and 100
# characters); real-GPU Chrome, hidden display (~1 min). Run after any change to mesh instances, skeletons or skeleton.glsl;
# --shots <dir> and --compare <dir> check the pictures against another template's:
webgpu_tests/gl_skinning/run.sh <webgl template zip> <work dir> [editor]

# Normals recomputed after skinning (ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS, task 1091): bent meshes (4 and 8 weights, a blend
# shape, a UV-split seam, over 65536 vertices) rendered by Forward+, Mobile and Compatibility match a static mesh with worked-out
# normals and tangents, and without the flag they do not; lavapipe and llvmpipe, hidden display (~1 min). With WEB_TEMPLATE
# naming a WebGL 2 template, also in that export in headed system Chrome on the card (`pb lock gpu` first). Run after a
# change to the skinning passes (skeleton*.glsl, skinned_normals.cpp, either MeshStorage::update_mesh_instances):
webgpu_tests/skinned_normals/run.sh [editor]
WEB_TEMPLATE=<webgl template zip> webgpu_tests/skinned_normals/run.sh [editor] [work dir]

# Orthographic cameras shade along their own axis (task 1112): five identical spheres in a row shade alike on Forward+, Mobile
# and Compatibility; lavapipe/llvmpipe, hidden display (~1 min). Run after a change to how a scene shader derives its view
# vector:
webgpu_tests/orthographic_view/run.sh [editor] [picture folder]

# White furnace test (task 1101): spheres under a uniform white sky on Forward+, Mobile and Compatibility; with
# rendering/shading/diffuse_energy_preservation on every row reads 1.00 +/- 0.01 of what it should, without it the
# uncoated dielectrics read above 1.02 and the metal and black rows are unchanged; lavapipe/llvmpipe, hidden display
# (~1 min). Run after a change to how a scene shader weighs diffuse against specular light:
webgpu_tests/furnace/run.sh [editor] [picture folder]
# The sheen rows and lobe check (1103), the layered coat rows and fixtures (1104) and the iridescence rows, film colours
# against the glTF formula and tinted glass by thickness (1111) are part of it. After a change to sheen_directional_albedo() in the
# scene shaders, check the fit against the integral (needs numpy, ~30 s):
python3 webgpu_tests/furnace/sheen_albedo_fit.py
# The same project exported as WebGPU and WebGL 2 and run in a real-GPU Chrome (~3 min, needs this tree's web
# templates, named by WEBGPU_TEMPLATE and WEBGL_TEMPLATE):
OUT=<scratch folder> webgpu_tests/furnace/web.sh [editor]

# MultiMesh and particle draws on the Compatibility renderer (task 848): 1, 50 and 500 of each, still and changing, set up no
# vertex attribute once drawn; scenes reached by freeing and reallocating instance buffers and meshes draw like fresh ones and
# leave no more vertex arrays alive; real-GPU Chrome and native GL, hidden display (~2 min). Run after any change to instance
# buffers, mesh vertex arrays or the draw loop's instanced path; --shots <dir> and --compare <dir> as for gl_skinning:
webgpu_tests/gl_instance_arrays/run.sh <webgl template zip> <work dir> [editor]

# What the Compatibility renderer uploads for particles and MultiMeshes (task 879): a particle step uploads only the attractors and
# colliders in use, nothing uploads zeros to a new buffer on the web, a MultiMesh buffer given twice is dynamic; attractor, collider, 2D SDF
# and MultiMesh buffer pictures, changed after the first steps, match ones built that way; real-GPU Chrome, hidden display (~2 min).
# Run after any change to particles_storage.cpp's step or MultiMesh buffers; --shots <dir> and --compare <dir> as for gl_skinning:
webgpu_tests/gl_instance_uploads/run.sh <webgl template zip> <work dir> [editor]

# Particle draw order and camera alignment on the Compatibility renderer (task 877): view depth order reads positions back
# once a frame for all systems, nothing the GPU is still writing and no console warning (1 and 200 systems), and still particles (2D, rotated emitter, userdata,
# camera-aligned, two cameras) draw as native Forward+ does, in WebGL 2 and native Compatibility, also on the first frame after
# a camera jump and while the camera turns every frame (task 964); real-GPU Chrome, hidden
# display (~2 min). Run after any change to particles_storage.cpp's draw side or particles_copy.glsl:
webgpu_tests/gl_particle_order/run.sh <webgl template zip> <work dir> [editor]

# Particle features on the Compatibility renderer (tasks 878 and 967): vector field attractors, SDF colliders, emit_particle() (3D and
# 2D), emission interpolation and sub-emitters (constant, at end, at collision, 2D) draw as native Forward+ does, in real-GPU Chrome (ANGLE on
# Vulkan, then on OpenGL, whose GLSL compiler is the card's own) and natively, with the GL calls a frame printed; hidden
# display (~3 min). The native Compatibility runs use the NVIDIA GPU where there is one (its compiler has miscompiled the particle
# shader where llvmpipe did not, task 1000) and print the device; GL_PARTICLE_FEATURES_SOFTWARE=1 keeps llvmpipe.
# Run after any change to particles_storage.cpp's process side, particles.glsl or particles_pyramid.glsl:
webgpu_tests/gl_particle_features/run.sh <webgl template zip> <work dir> [editor]

# GPUParticles trails on the Compatibility renderer (task 909): ribbon and tube trails, billboard, local coordinates, the draw
# orders, a custom trail shader, emit_particle() and 2D trails draw as native Forward+ does, natively and in real-GPU Chrome
# (ANGLE on Vulkan, then on OpenGL), with the GL calls a frame of a plain and two trail systems printed; hidden display (~3 min).
# NATIVE_ONLY=1 needs no template. Run after any change to particle trails, particles.glsl, particles_copy.glsl or canvas.glsl's instancing:
webgpu_tests/gl_particle_trails/run.sh <webgl template zip> <work dir> [editor]

# Blend shapes on the Compatibility renderer (task 875): poses against the same ones computed on the CPU, mesh readback,
# and the skinning pass's passes, GL calls and bytes with 1, 8 and 32 shapes, weights changing and still (~1 min):
webgpu_tests/gl_blend_shapes/run.sh <webgl template zip> <work dir> [editor]

# 2D GI radiance-cascade probe and cost gate (task 544, TASKS.md 2.93 phase 7): RenderingDevice compute on native Vulkan, the web export
# and the phone, checked against a brute-force reference; timing through bq:
webgpu_tests/lighting_2d_gi_probe/run_native.sh  # also run_web.sh --burn 3, run_phone.mjs, run_bench_media.sh

# [HtmlUI][Paint][ChunkPainter] "an element whose transform or opacity alone changes ...": a transform or opacity change on a plain layer
# chunk is set in place (Stats::layers_patched), equal to a fresh replay (task 568, TASKS.md 4.174).

# A repeating texture repeats for every texture filter, native and web (task 574, TASKS.md 4.175):
webgpu_tests/sampler_repeat/run.sh   # and web.sh <template.zip>
# lighting_2d also covers tiled lights (task 546): dense_*, overflow_*, masks_* and tiled_* runs, eight tiled_* mutants (tiled_compat
# replaces four on Compatibility).

# 2D GI passes (task 545, TASKS.md 2.93 phase 8): capture, jump flood and radiance cascades read back from the GPU and checked against the
# formulas (one emitter falls off by geometry, a thin wall blocks, the bilinear fix, GI off identical, Compatibility the same numbers as Forward+ by parity.py, task 919), 16 mutants;
# Forward+, Mobile and Compatibility natively, run_web.sh in real-GPU Chrome. Under the gpu lock (~1 min a renderer, ~3 min the web run); also
# part gi and web_gi of lighting_2d/run_all.sh. The cost goes through bq (bench_job.json beside it):
webgpu_tests/lighting_2d_gi/run.sh [editor binary]  # MUTATE=1, RENDERERS="forward_plus mobile compatibility"; run_web.sh

# lighting_2d_gi: GI passes plus consumption (consume_* runs read lit pixels against the shader formula and the physics; leak run native only),
# MUTATE=1 (task 545 phase 9):
webgpu_tests/lighting_2d_gi/run.sh   # and run_web.sh
# HtmlView texture filter (task 580) and typing text glyphs (task 587):
modules/html_ui/tests/pixel/texture_filter_run.sh
# MSDF specks: [HtmlUI][TextServer][MsdfSpecks] with tests/fonts/TestSpikes.otf; HTML_UI_MSDF_FONT=<font> adds a real-font case (task 581).

# [HtmlUI][Paint][Chunks] "a chunk whose transform alone changed is patched in place ..." (task 577) and [HtmlUI][View][Idle] "a settled view runs no
# update ..." (task 576): TASKS.md 4.174 follow-ups.

# lighting_2d_gi also covers a TileMapLayer's gi_mode (consume_wall_tiles, mutant c_tiles). Timing: run_bench_web.mjs with bench_web_job.json
# (queue job, Chrome) and run_bench_phone.mjs (Razr 60) time the GI passes in the engine (task 545 phase 10).

# Agent guides (docs/agents/, tasks 594 and 595): check_rendering_guides.sh and check_engine_guides.sh run every runnable example
# headless and check every API name and default against the engine, in seconds (GUIDES=<dir> or --self-test prove they can fail).
# doc_xml/run.sh (task 596): fails if godot --doctool would change any tracked class XML; run after any class XML or property change.
# sss_world_radius/run.sh [editor] (task 1041): Forward+ subsurface scattering with a radius in meters blurs the same millimetres at 0.5, 1 and 2 m, round, and
# leaves transmittance alone; MetaHuman skin depends on it. Also the Burley skin profile setting (task 1118): shadow edge width, a
# 1 mm line, and the separable blur against the 2D profile. Real GPU, hidden display, under a minute.
# msaa_depth_effects/run.sh [<scratch_dir>] (task 1159): every effect that samples the depth buffer (subsurface scattering, SSAO,
# SSIL, SSR, contact shadows, SDFGI, DOF, DEPTH_TEXTURE) off and on at each MSAA, the web export against native Forward+, and no
# depth binding given a blank texture. Needs a WebGPU web template and a real GPU, under two minutes. Run after a change to the
# depth buffer, the MSAA resolve, or how the driver types depth bindings.

# Alpha hash under temporal antialiasing (task 1071): a half covering quad on native Forward+. No temporal method: two frames identical.
# TAA: under half the grain of the raw hash, which needs a threshold that moves each frame. Any Vulkan device, the CPU one too (seconds).
# Run after any change to the alpha hash in scene_forward_aa_inc.glsl:
webgpu_tests/alpha_hash/run.sh <editor binary> [out dir]
# webgpu_tests/raytracing/run.sh also checks (tasks 1147, 1146, 1095): ray traced shadows leave out what visibility ranges and parents
# hide, work without a WorldEnvironment, and an animated alpha tested mesh keeps one alpha entry.

# lighting_truth (tasks 1124, 1125): two rooms (window, doorway, windowless room, props, head-sized spheres) against a path traced picture,
# brightness and error by region (sunlit floor, sunlit room's shade, windowless room, heads) for no GI, SDFGI, VoxelGI, ray traced GI
# and CinematicPreset's lighting tiers (preset, preset_rt, preset_lighter: room A shade 0.8 to 1.3 of truth, board task 1126)
# (rtgi rows SKIP without ray queries). Where walls meet in the windowless room has its own region (roomB_junction): probes the
# surface cannot see leaked in there as bright seams (task 1128). roomB_seam is the 4 cm along those edges, for a line a few pixels
# wide. Judge every bounce light or sky occlusion change with it. Ranges in expected.json; truth/ is Cycles
# (truth.py). Takes the gpu lock itself; about three minutes on the 4080. --web: SDFGI and VoxelGI in a real-GPU Chrome export:
webgpu_tests/lighting_truth/run.sh <editor binary> [out dir]   # VARIANTS=base,rtgi_high for some; --web <editor binary> [out dir]
# With sdfgi_y75 it also runs the scroll test (task 1156): the windowless room after jumping there, after walking there from room A
# and for a camera that started there must be the same picture (at most 0.1% of pixels over 16 levels at 8 times exposure).

# GTAO's bent normals and visibility bitmask (task 1134): a corner under a two colour sky takes its light from the open
# side, SDFGI ambient follows, a thin rod lets light behind it with the bitmask, bent normals leave the occlusion alone,
# and switching everything off again gives the same picture. Real GPU, takes the gpu lock itself, about a minute
# (--web: the same checks in a web export with bin/'s release dlink template, in real-GPU Chrome):
webgpu_tests/gtao_bent_normals/run.sh [--web] <editor binary> [out dir]

## DLSS in your own game, and no NVIDIA code in a release (task 1113)

```bash
# The Linux and Windows export option "dlss/enabled" (off: no NVIDIA file; on: the .dlss template, rel libraries and licence
# text, or a clear error), misc/scripts/check_no_nvidia.py (the release guard, one check per file name),
# install_dlss.py --platform and build-linux.sh's DLSS template switches (refusals and .tpz). Stand-in templates and
# libraries, no GPU, no display, about a minute with the editor built:
webgpu_tests/dlss_export/run.sh [editor binary]
```
