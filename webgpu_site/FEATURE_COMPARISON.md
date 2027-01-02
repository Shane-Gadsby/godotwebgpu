# Feature comparison: native, WebGL, and WebGPU

What a web export made with Estragon can do, next to a desktop build and to stock Godot's web export: browsers, rendering
features, performance, and audio. In short, and for everything else Estragon adds, see the [README](../README.md).

## Browser support

| Browser | Status |
| --- | --- |
| Chrome / Edge, desktop | Supported and tested on every change (Linux, RTX 4080 SUPER). On Linux, start Chrome with `--enable-unsafe-webgpu --enable-features=Vulkan`. Windows was checked by hand in September 2026. |
| Firefox, desktop | Supported. The Linux build is tested; it needs `dom.webgpu.enabled` and `gfx.webgpu.ignore-blocklist` in `about:config`. 69 of 71 Forward+ features match native; SDFGI differs on Firefox only. |
| Chrome, Android | Supported and tested (Motorola Razr 60, Mali-G615). Forward+ runs; heavy scenes are GPU-bound. |
| Safari, macOS, and iOS | Untested. No Mac is available to this project. |
| Firefox, Android | Not supported. |

A browser without WebGPU cannot run a WebGPU export. The Web preset's **Renderer** option (`variant/renderer`) decides what
an export does about that:

| Renderer | The export runs | Templates it needs |
| --- | --- | --- |
| **WebGPU** (the default) | The project's own renderer, Forward+ or Mobile, on WebGPU. A browser without WebGPU shows an error. | `web*` |
| **WebGL 2 (Compatibility)** | The Compatibility renderer on WebGL 2, whatever the project's web renderer says. No shader baking, no shader packs; VRAM compression as in stock Godot. | `web_webgl*` |
| **WebGPU with WebGL 2 fallback** | Both builds in one export with one main `.pck`. The page asks for a WebGPU adapter and runs WebGPU on a hardware one; with no WebGPU, no adapter, a software ("fallback") adapter, or a device that cannot be created, it runs the WebGL 2 build with Compatibility, and prints one console line saying which renderer and why. | both |

The WebGL 2 templates are separate builds of the engine (`webgpu=no opengl3=yes`), so a WebGPU export carries no GLES3 code
and a WebGL 2 export no WebGPU driver. In a fallback export the WebGPU shader packs are downloaded only on the WebGPU path,
and the texture pack (BC or ETC2/ASTC) is chosen from the formats of whichever renderer runs. Compatibility lacks Forward+
features such as VoxelGI, SDFGI, screen-space reflections and ambient occlusion, volumetric fog, TAA, and compute shaders in
scripts; the export warns about the ones the project uses. `?godot_renderer=webgl` or `?godot_renderer=webgpu` in the
page's address forces one renderer of a fallback export.

## Compatibility: native, WebGL, and WebGPU

"WebGL 2" is stock Godot's web export (Compatibility renderer). "WebGPU" is this fork's web export.

| | Native (Vulkan) | WebGL 2 (stock Godot) | WebGPU (this fork) |
| --- | :---: | :---: | :---: |
| Forward+ renderer | ✔ | ✘ | ✔ |
| Mobile renderer | ✔ | ✘ | ✔ |
| Compatibility renderer | ✔ | ✔ | ✘ |
| Compute shaders, `RenderingDevice` | ✔ | ✘ | ✔ |
| Shaders converted before the game runs | ✔ (pipeline cache) | ✘ (compiled at load) | ✔ (WGSL baked at export) |
| Threads | ✔ | ✔ (needs COOP/COEP) | ✔ (needs COOP/COEP) |
| Rendering on its own thread | ✔ | ✘ | ✔ |
| GDExtension | ✔ | ✔ | ✔ |
| VRAM texture compression | ✔ | ✔ | ✔ (BC and ETC2/ASTC in separate packs, one downloaded) |
| Synchronous GPU readback | ✔ | ✔ | ✘ (one frame late) |
| MSAA | 2x, 4x, 8x | 2x, 4x (3D) | 4x (2x and 8x use 4x) |
| HDR output | ✔ | ✘ | ✘ |
| XR | ✔ | ✔ (WebXR) | ✘ |
| Variable rate shading | ✔ | ✘ | ✘ |
| Recovers from a lost GPU device | ✔ | ✘ | ✘ (reload the page) |

## Rendering features

The Forward+ test matrix renders each feature on WebGPU and on native Vulkan from the same fixture, then compares the
frames. ✔ in the WebGPU column means the frames match within the matrix's tolerance (mean absolute difference 0.05 out
of 255, 0.08 for SDFGI, 0.3 for FSR 2). The latest run, on 26 October 2026, passed all 87 in Chrome, unbaked and with baked shaders. The WebGL 2
column is the Compatibility renderer, from Godot's
[renderer comparison](https://docs.godotengine.org/en/latest/tutorials/rendering/renderers.html).

| Feature | Native (Vulkan) | WebGL 2 (stock Godot) | WebGPU (this fork) |
| --- | :---: | :---: | :---: |
| **Lights and shadows** | | | |
| Directional, omni, and spot lights, negative lights, specular | ✔ | ✔ | ✔ |
| Directional shadows, CSM splits, shadow blur | ✔ | ✔ | ✔ |
| Omni shadows (cube and dual paraboloid), spot shadows | ✔ | ✔ | ✔ |
| Soft shadows (PCSS) | ✔ | ✘ | ✔ |
| Light projector textures | ✔ | ✘ | ✔ |
| Screen-space contact shadows | ✔ | ✘ | ✔ |
| **Global illumination** | | | |
| SDFGI, including a moving camera | ✔ | ✘ | ✔ (Chrome; differs in Firefox) |
| VoxelGI | ✔ | ✘ | ✔ |
| SSIL | ✔ | ✘ | ✔ |
| Reflection probes | ✔ | ✔ (2 per mesh) | ✔ |
| Decals | ✔ | ✔ | ✔ |
| LightmapGI | ✔ | ◐ (rendering only) | ✔ (rendering; bake in the editor) |
| **Environment** | | | |
| Ambient and sky light, procedural sky | ✔ | ✔ | ✔ |
| Tonemapping, exposure, adjustments, colour correction LUT | ✔ | ✔ | ✔ |
| Depth fog, height fog, aerial perspective | ✔ | ✔ | ✔ |
| Volumetric fog, FogVolume nodes, and fog shaders | ✔ | ✘ | ✔ |
| Glow, glow map | ✔ | ✔ | ✔ |
| SSAO | ✔ | ✔ | ✔ |
| SSR | ✔ | ✘ | ✔ |
| **Post-processing, antialiasing, and scaling** | | | |
| Depth of field (near and far) | ✔ | ✘ | ✔ |
| Auto exposure | ✔ | ✘ | ✔ |
| TAA | ✔ | ✘ | ✔ |
| FSR 2.2 | ✔ | ✘ | ✔ |
| FXAA | ✔ | ✘ | ✔ |
| Debanding | ✔ | ✘ | ✔ |
| 3D resolution scaling | ✔ | ✔ | ✔ |
| MSAA | ✔ | ◐ | ◐ (4x) |
| SMAA | ✔ | ✘ | ✔ |
| **Materials** | | | |
| Normal maps, emission, rim, clearcoat, anisotropy, backlight | ✔ | ✔ | ✔ |
| Height maps (parallax), triplanar mapping | ✔ | ✔ | ✔ |
| Alpha blend, scissor, and hash, proximity and distance fade | ✔ | ✔ | ✔ |
| Refraction, `DEPTH_TEXTURE`, and screen textures | ✔ | ✔ | ✔ |
| Subsurface scattering | ✔ | ✘ | ✔ |
| Stencil modes (outline, x-ray), bent normal maps | ✔ | ✔ | ✔ |
| Texture arrays indexed at run time | ✔ | ✔ | ✔ |
| **Meshes and particles** | | | |
| MultiMesh, blend shapes, mesh LOD, visibility ranges | ✔ | ✔ | ✔ |
| Skeletal animation (GPU skinning) | ✔ | ✔ | ✔ |
| Occlusion culling | ✔ | ✘ | ✔ |
| GPU particles, collision, attractors | ✔ | ✔ | ✔ |
| Particle trails | ✔ | ✘ | ✔ |
| Compositor effects (compute) | ✔ | ✘ | ✔ |
| Wireframe debug draw | ✔ | ✘ | ✘ (draws filled) |

The matrix leaves out only what WebGPU itself lacks: multiview (XR), variable rate shading, and MSAA 2x and 8x. It
also covers this fork's camera white balance, and a single NaN pixel fed through depth of field, glow, SSR, and auto
exposure: in this fork each of those effects counts a non-finite colour as black, natively and on the web, where stock
Godot spreads one bad pixel into a black bokeh shape, a glow blob, or a blank frame.

## Performance

<!-- perf-table:begin -->
Measured on 2026-12-22: AMD Ryzen 9 7900X 12-Core Processor, 61 GB RAM, NVIDIA GeForce RTX 4080 SUPER (driver 620.73.04), Zorin OS 18.2, Google Chrome 159.0.8154.112, Playwright Firefox 1555; engine 4.8.stable.webgpu.custom_build.4a388120b, WebGL from the official Godot 4.8 template.

**Method:** each ramp adds one kind of content until the frame rate falls to 20 fps, at 1280x720 with the frame-rate cap lifted, and the table gives how much content that took (higher is better; median of 2 runs). "1.50x (+50%)" means WebGPU Forward+ carried 1.5 times the other leg's load at 20 fps. `>=` marks a lower bound: the leg hit a cap first; `(mem)` means the cap was the 2 GB web heap's memory budget, i.e. memory-limited rather than slowed to the target. Source: `webgpu_tests/benchmark/run_ramp.sh` (one unit of N per ramp is in `webgpu_tests/README.md`).

| Content ramped | Native (Vulkan) | Native (Compatibility) | WebGL 2 (stock Godot 4.8) | WebGPU, Mobile | WebGPU, Forward+ | WebGPU, Forward+ (Firefox) | WebGPU vs WebGL | WebGPU vs native |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Draw calls (a mesh with its own material) | >=85,440 (mem) | 47,138 | 29,053 | 53,564 | 45,412 | 26,560 | 1.56x (+56%) | <=0.53x (-47%) |
| Moving nodes (draw + GDScript update) | 48,890 | 31,449 | 21,467 | 35,562 | 32,743 | 21,439 | 1.53x (+53%) | 0.67x (-33%) |
| Full-screen shader layers (fill) | 1,080 | 1,071 | 1,077 | 764 | 734 | 701 | 0.68x (-32%) | 0.68x (-32%) |
| PBR spheres under 7 shadowed lights | 27,070 | 7,047 | 4,349 | 34,366 | 26,596 | 21,389 | 6.12x (+512%) | 0.98x (-2%) |
| GPU particle emitters (2048 each) | 6,517 | 1,547 | 1,490 | 2,314 | 2,222 | 621 | 1.49x (+49%) | 0.34x (-66%) |

Run-to-run spread over 10%, read these with care: WebGPU, Mobile nodes (10%).
<!-- perf-table:end -->

In short:
- **Draw calls and moving nodes:** WebGPU carries about 1.5 times WebGL's load, and half to two thirds of native. The gap to native
  is CPU time: wasm, and the JavaScript calls into WebGPU.
- **Shadowed, lit scenes:** WebGPU matches native Vulkan. The 6.1× over WebGL is mostly Forward+ against the
  Compatibility renderer, which draws each shadowed light in an extra pass: natively, Compatibility manages a quarter of
  Forward+'s load on that ramp.
- **Full-screen fill and GPU particles:** WebGPU trails every other leg. Both gaps are being worked on.

Threaded exports move rendering off the main thread, which then does 82% less work per frame.

On a mid-range phone (Razr 60, Mali-G615), a full Forward+ scene with DOF and soft shadows runs at about 20 fps at
1080p. Rendering at a lower internal resolution, with the project's own Android settings, brings it to 55 fps.

Full numbers and methods: [Performance and optimisation](PERFORMANCE_AND_OPTIMIZATION.md).

## Web audio

Web exports play sounds through Web Audio by default (**Sample** playback): the engine renders each sound once and the
browser plays it. Sample playback bypasses Godot's mixer, so the fork reimplements the mixer's behaviour in the web
driver. Tests compare it sample by sample with ports of the native code, and end to end with a native run.

| Feature | Native | Web, Stream playback | Web, Sample playback (default) |
| --- | :---: | :---: | :---: |
| 5.1 and 7.1 volume vectors | ✔ | ✔ | ✔ |
| Loop modes (forward, ping-pong, backward) | ✔ | ✔ | ✔ |
| Volume ramps, fades on pause, resume, and stop | ✔ | ✔ | ✔ |
| Bus routing (solo, mute, sends, moving buses) | ✔ | ✔ | ✔ |
| 3D attenuation and the high-shelf filter | ✔ | ✔ | ✔ |
| Pitch scale, including polyphonic streams | ✔ | ✔ | ✔ |
| Playback position after loops, seeks, and pauses | ✔ | ✔ | ✔ |
| Bus effects (reverb, EQ, compressor, and others) | ✔ | ✔ | ✘ (warns) |
| Capture and spectrum analysis | ✔ | ✔ | ✘ |
| Streaming long files | ✔ | ✔ | ✘ (decoded whole; warns over 30 s) |
| Generators, microphone, script streams | ✔ | ✔ | Uses Stream |

A player that needs bus effects or streaming can set `playback_type` to Stream. The fork also fixes several upstream
audio bugs found along the way, such as mono microphone input playing at double speed and stream output truncated to
16 bits.
