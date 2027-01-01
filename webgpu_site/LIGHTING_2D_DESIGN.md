# 2D Lighting: Inventory, Gaps and Design

**Status (2026-12-22): phases 0 to 6, tiled lights (phase 11) and 2D global illumination (phases 8 to 10) are built and merged; see `webgpu_notes/TASKS.md` §2.93 for what each phase shipped and §13 here for the decisions. What follows is the original design, kept as the reference.** This is the design for a complete 2D lighting system
in this fork: what Godot's 2D lighting does today (read from the source, not from the docs), what other engines and
the Godot community ask for, the gaps ranked by value against cost, and a phased build that fills them without breaking
a single existing `Light2D` scene. Board task 537 (phase 1, investigation). The numbers marked **estimate** are derived
from texel counts and published figures; none was measured on this fork yet, and §9 says which phase measures what.

The one-paragraph version: Godot's 2D lights are a fast, simple *forward* system. Every canvas item picks at most 15
lights and evaluates them in its own fragment shader, with hard 1D shadow maps and a fixed-width blur. That is cheap and
it keeps per-item light masks and z ranges exact, so **we keep it** and make it better (light selection, soft shadows,
procedural shapes, emission, tile occluders, volumetric beams, SDF ambient occlusion). The one thing the forward model
cannot do is *indirect* light, so global illumination is added beside it as a half-resolution screen-space radiance
cascade pass that writes one irradiance texture the lit items sample. Everything is built from fragment passes, never
compute alone, so it runs on Forward+, Mobile and WebGPU, and the cheap half also on Compatibility.

---

## 1. Constraints that shape the design

| constraint | consequence |
|---|---|
| **Existing scenes must not change.** `Light2D`, `PointLight2D`, `DirectionalLight2D`, `LightOccluder2D`, `CanvasModulate`, `CanvasTexture` and `light()` canvas shaders are in thousands of projects. | Every new property defaults to today's behavior. New shader paths are **specialization constants or defines**, so a scene that does not use a feature pays nothing (`CLAUDE.md`: an unused feature compiles out; shader code costs on Mali even behind a uniform branch). A pixel check of the old fixtures guards each phase (§10). |
| **One canvas renderer for three RD backends.** Forward+, Mobile and the WebGPU export all use `RendererCanvasRenderRD`; Compatibility has its own `RasterizerCanvasGLES3` with a hand-ported `canvas.glsl`. | Each shader change is made twice. Features that need floating point render targets and several passes (GI) are written as fragment passes so a GLES3 port is possible, and are allowed to land on Compatibility later. |
| **WebGPU: no compute-only features, 48 sampled textures and 16 storage buffers per stage, async pipeline compile.** | Fragment passes, not compute, for new effects. New canvas variants are specialization constants (one shader, many cheap pipelines), baked with the export's canvas shaders (as task 522 did for the HTML painter's), and prewarmed. The canvas set 0 already holds the light buffer, the shadow atlas, the SDF and the atlas; each new binding is counted. |
| **Mali phones.** A tile-based GPU pays for every extra pass that writes and reads full-resolution `RGBA16F` and for every texture tap in an item's fragment shader (`CLAUDE.md`; for scale, `RAY_TRACING_DESIGN.md` §3 measured the Razr 60's Mali-G615 at about a hundredth of the desktop's incoherent ray rate). | Effects that need a pass run at a fraction of the screen (half, quarter) and are tiered by project setting; per-pixel additions in the forward shader are counted in texture taps and budgeted (§9). |
| **Upstream sync.** `canvas.glsl`, `renderer_canvas_render_rd.cpp` and `light_2d.cpp` are upstream files with active upstream work (clayjohn's 2024 light culling and shadow batching are in this tree). | New passes live in new files (`renderer_rd/effects/canvas_gi.*`, `shaders/effects/canvas_gi.glsl`, `scene/2d/lighting_environment_2d.*`); edits to upstream files stay small and each hunk is commented. |
| **Docs are part of done** (`CLAUDE.md` standing rule). | Each phase ships class XML, the manual page `tutorials/2d/2d_lights_and_shadows.rst` in `../godotwebgpu-docs`, the differences page when it differs from official Godot, and the wiki. |

## 2. What exists today

Read from the source of this tree (`webgpu-4.8`, 2026-12-22). Nothing in 2D lighting is fork-specific: `git log` on
`scene/2d/light_2d.*`, `light_occluder_2d.*`, `renderer_canvas_render_rd.cpp` and `canvas*.glsl` shows only upstream
changes (clayjohn's `PointLight2D` shadow batching and culling, 2024 to 2025) and this fork's canvas group runs and
`Node2D` layout work, which do not touch light math. `webgpu_notes/TASKS.md` has no 2D lighting entry; the only
tests are one `PointLight2D` in `webgpu_tests/test_project/scripts/shader_coverage.gd` and the smoketest's canvas
scene. So the 2D light path **has no pixel test on the web at all** (phase 0 fixes that).

### 2.1 Nodes and resources

| class | what it offers |
|---|---|
| `Light2D` (base) | `enabled`, `editor_only`, `color`, `energy`, `blend_mode` (Add, Sub, Mix), `range_z_min/max`, `range_layer_min/max`, `range_item_cull_mask`, `shadow_enabled`, `shadow_color`, `shadow_filter` (None, PCF5, PCF13), `shadow_filter_smooth`, `shadow_item_cull_mask`, `height` (for normal maps). |
| `PointLight2D` | `texture` (the light's whole shape and falloff), `texture_scale` (one float), `offset`. A light **without** a texture shows a configuration warning and does nothing. |
| `DirectionalLight2D` | `max_distance`, `height`. Up to 8 (`RSE::MAX_2D_DIRECTIONAL_LIGHTS`). **Ignores `range_item_cull_mask`**; documented in `Light2D.xml`, tracked upstream as godot#48757 (27 reactions). |
| `LightOccluder2D` + `OccluderPolygon2D` | polygon, `closed`, `cull_mode` (disabled, clockwise, counter clockwise), `occluder_light_mask`, `sdf_collision`. Editor: polygon plugin, and Sprite2D's "Create LightOccluder2D Sibling" (bitmap trace). |
| `CanvasModulate` | the one ambient term: multiplies every lit item's base color. One per canvas, no mask. |
| `CanvasTexture` | `diffuse_texture`, `normal_texture`, `specular_texture`, `specular_color`, `specular_shininess`. Normal maps need no extra setup beyond a light with `height`. |
| `CanvasItem.light_mask`, `CanvasItemMaterial.light_mode` | which lights an item answers to; Normal, Unshaded, Light Only. |
| canvas_item `light()` | a custom light function per shader (`LIGHT`, `LIGHT_COLOR`, `SHADOW_MODULATE`, `LIGHT_VERTEX`, ...). The escape hatch every advanced user already uses. |
| `TileSet` occlusion layers | one polygon per tile; `TileMapLayer` creates one occluder instance per tile that has a polygon. |
| canvas SDF | `rendering/2d/sdf/scale` and `oversize`, filled from `LightOccluder2D.sdf_collision`, read by `texture_sdf()` in shaders and by `GPUParticles2D` collision. Nothing built in consumes it for lighting. |

### 2.2 How a frame is lit

1. `RendererViewport::_draw_viewport` collects every enabled light of every canvas into two lists (positional,
   directional). A positional light with a shadow gets `rect_cache` (its texture rect) and enters the shadow pass.
2. **Shadows.** For each shadowing light, `light_update_shadow` renders the occluders that intersect its rect, in four
   90 degree sectors, into one row pair of a `R32F` **shadow atlas** (`rendering/2d/shadow_atlas/size`, default 2048
   wide, `MAX_LIGHTS_PER_RENDER * 2` = 512 rows, 4 MiB). Each sector is 512 texels of angle, so a texel is about 0.18
   degrees: far from the light one texel is wider than a screen pixel (godot#84005). Occluders are drawn as quads
   extruded in a 1D "depth along the sector axis" (`canvas_occlusion.glsl`). `DirectionalLight2D` renders one
   orthographic strip the same way.
3. **Per item.** `_record_item_commands` walks the light list and keeps, for each item, the first lights (in list
   order, not by distance or energy) that pass `item.light_mask & light.item_mask`, the z range, and
   `item.global_rect_cache.intersects(light.rect_cache)`. It stops at **15** (`MAX_LIGHTS_PER_ITEM 16 - 1`), packing the
   light indices as bytes in `InstanceData.lights` and a shadow bit mask next to them. Surplus lights are dropped
   silently (godot#81147, #68812, #92952 "not documented and gives no feedback").
4. **In the fragment shader** (`canvas.glsl`, `sc_use_lighting()`): for each directional light, then each of the item's
   positional lights, in the order listed: sample the light texture from the decal atlas, multiply by color and energy,
   apply normal and specular terms (Blinn) if the item has a normal map, run the shadow lookup (nearest, 5 or 13
   `textureGather`s, then `mix` with `shadow_color`), and **blend into the item's color immediately** (Add, Sub or Mix).
   The result is never stored anywhere but the item's own pixel.
5. A lit item's color is `base * CanvasModulate`, plus the lights. `use_hdr_2d` keeps this in `RGBA16F` so glow and
   tonemapping see values above 1.

What this buys: exact per-item masks, z ranges and shadow masks; custom `light()` shaders; no extra render targets; cost
only where lights and lit items overlap. What it costs: lighting is *per item and per overdrawn fragment* (a background
under three layers pays for all three), the light list is capped, blend modes depend on list order
(godot#77889: "depends on node creation order"), and **no pass ever sees the lit result**, so no effect that needs the
light as an image (bounce, ambient occlusion, volumetrics, blur) is possible.

### 2.3 Limits

| limit | value | where | what happens past it |
|---|---|---|---|
| lights per item | 15 (first in list order) | `_record_item_commands`, `MAX_LIGHTS_PER_ITEM` | the rest are not drawn on that item; big sprites and `TileMap` quadrants hit it first |
| lights per render | 256 (`MAX_LIGHTS_PER_RENDER`), directional counted | `canvas_render_items` | extra lights get `render_index_cache = -1` and do nothing |
| shadowing lights | 256 (atlas rows / 2) | `_update_shadow_atlas` | same |
| directional lights | 8 | `RSE::MAX_2D_DIRECTIONAL_LIGHTS` | ignored |
| shadow resolution | 512 angular texels per sector, one global atlas size | project setting | no per-light quality (the Godot 3 `shadow_buffer_size` is gone) |
| shadow softness | a fixed-width 1D blur, `shadow_filter_smooth` scales the tap spacing | `light_shadow_compute` | the same blur at the foot of a wall and 400 px away; high values streak |
| normal map response | per item, light `height` only; item height does not exist | `light_normal_compute` | flat lighting vector across a sprite |
| occluders | one draw per polygon per sector, culled by light rect | `light_update_shadow` | a tile map's hundreds of per-tile squares are all drawn (godot#84434 style slowdowns) |
| light textures | atlas copy, not live | `decal_atlas_get_texture_rect` | no animated or viewport textures (proposals#9855, 18 reactions) |

### 2.4 Per renderer and on the web

* **Forward+ and Mobile**: the same canvas renderer, identical output. Mobile only differs in how the 3D side runs.
* **WebGPU**: the shadow atlas is an `R32_SFLOAT` color attachment sampled with `textureGather` through a non-filtering
  sampler (valid for `r32float`); the SDF compute shader's `r16_snorm` storage output is remapped to `R16F` then `R32F`
  by the driver (`TASKS.md` §4.14, patch 0006); no canvas shader needs anything beyond base WebGPU. Shadow rendering
  is ordinary render-to-texture. So **2D lighting works on the web and is not slower there for a structural reason**; what the web lacks is
  a test.
* **Compatibility (`gles3`)**: the same limits (16 per item, 256 per render, 2048 shadow atlas) and the same features,
  including the SDF (rendered with raster passes and a shader-based flood), shadows in `USE_RGBA_SHADOWS` mode where
  float targets are missing. Known gaps are bugs, not design (godot#90360 blurry texture, #75594 Android shadows).
  It cannot run anything that needs compute.

## 3. What other engines offer

Sources are the vendors' manuals, read through a research pass and spot-checked (links that returned 404 were dropped).

| engine | lights | shadows | normal / mask maps | emissive, GI | limits and caveats |
|---|---|---|---|---|---|
| **Unity URP 2D Renderer** ([intro](https://docs.unity3d.com/Manual/urp/Lights-2D-intro.html), [properties](https://docs.unity3d.com/Packages/com.unity.render-pipelines.universal@17.0/manual/2DLightProperties.html), [shadows](https://docs.unity3d.com/Manual/urp/2DShadows.html)) | Spot (point and cone, inner and outer radius and angle), Freeform (editable polygon with falloff), Sprite (a sprite as the light shape), Global; volumetric option on the non-global ones | `Shadow Caster 2D` from sprite, collider or shape, `Composite Shadow Caster 2D` to merge tiles, soft shadows via Shadow2D Shader Graph in Unity 6 | secondary textures (normal, mask), per-light normal quality, **light blend styles** (up to 4, each a render texture, mask-map channel selects which style a pixel answers to) | none built in; emissive is HDR plus Bloom or an additive blend style | one light render texture per blend style; batching breaks when sorting layers see different light sets; shadows cost a render texture each |
| **Unreal Paper2D / PaperZD** | none of its own: sprites are lit quads under the 3D lights (point, spot, rect, directional, sky) | full 3D shadows (virtual shadow maps) | secondary sprite textures plus a custom lit material | Lumen and emissive materials | PaperZD only adds animation; flat cards go black when backlit unless two-sided; TAA ghosts pixel art |
| **GameMaker** | no 2D system (8 fixed-function vertex lights); community **Bulb** (MIT, shadows, normal and specular maps, HDR bloom) and **Crystal** (paid, deferred, thousands of lights, materials) | Bulb: static and dynamic occluders | Bulb and Crystal | Crystal: emissive; no GI in either | Bulb does not support HTML5 export |
| **Defold** (since 1.13.1) | Ambient, Directional, Point and Spot light components, packed in a uniform block; `light.max_count` default 64 | none built in; official sample implements 1D shadow maps in a render script | multi-texture sprites, secondary atlases by name pattern | none | forward loop over all lights, so cost is pixels x lights |
| **Construct 3** | Shadow Light plugin plus gradient sprites with blend modes; Shadow Caster behavior; a Normal Map effect | polygon shadows | normal map effect | none | layers need "force own texture" |
| **Godot, today** | point (texture), directional | hard 1D shadow map, fixed blur, hard cap per item | `CanvasTexture` normal and specular | none (HDR 2D plus glow only) | §2.3 |

Two Godot add-ons mark the demand. [`shawndeprey/lit`](https://github.com/shawndeprey/lit) (Godot 4.5 and later, 66
stars, pushed 2026-11-29) exists to **bypass the per-item light cap** and add SDF soft shadows and post-processing.
[`samuelbigos/godot_2d_global_illumination`](https://github.com/samuelbigos/godot_2d_global_illumination) (216 stars)
is a jump flood plus SDF ray marching GI in a viewport pipeline.

### 3.1 Radiance cascades, the state of the art for 2D GI

Alexander Sannikov's radiance cascades (Path of Exile 2; [Osborne and Sannikov, arXiv:2408.14425](https://arxiv.org/abs/2408.14425)
for the formal basis; [Raikiri/RadianceCascadesPaper](https://github.com/Raikiri/RadianceCascadesPaper)) trace many
short rays near the surface and few long rays far away: probe spacing doubles and angular resolution quadruples per
cascade, so **every cascade has the same number of texels** and the whole hierarchy costs `cascades x pixels`,
independent of how many lights and emitters the scene has, with no noise and no temporal accumulation. The 2D
implementations that matter:

* Yaazarai's [GM Shaders part 1](https://mini.gmshaders.com/p/radiance-cascades): GLSL, ping-pong cascades, merging
  top down; the direction-first layout that lets the hardware bilinear filter merge directions (part 2) reaches about
  120 fps on a desktop GPU per its author.
* Jason McGhee's [jason.today/rc](https://jason.today/rc): WebGL2, jump flood SDF then 5 to 6 fragment cascade passes,
  linear-space accumulation (fixes ringing), clamped UVs (fixes leaks), and the **bilinear fix** (4 reprojected rays
  per merge, 4x the ray cost, removes the parallax leak across thin walls).
* [Holographic Radiance Cascades](https://arxiv.org/abs/2505.02041) (Freeman, Sannikov, Margel, 2025): anisotropic
  probes keep full resolution perpendicular to the ray, fixing thin distant occluders, at a published 1.85 ms at 512 x 512
  and 7.67 ms at 1024 x 1024 on a laptop RTX 3080.
* Godot ports exist only as add-ons: [`Sohojoe/radiance-cascades-godot`](https://github.com/Sohojoe/radiance-cascades-godot)
  (77 stars, last push 2024-08, a shadertoy port) and itch.io tools. No engine ships it.
* Production alternatives: Terraria and Starbound propagate light over the tile grid on the CPU (cheap, no arbitrary
  occluders); Noita lights from its pixel simulation; Sunless Skies and Light Fall hand-place blockers and lean on bloom.

Published cost for 2D at 1080p: jump flood SDF 1 to 4 ms at full resolution, cascades 2 to 14 ms depending on the
bilinear fix, and **1 to 3 ms when run at half resolution**; known artifacts are ringing (fix: linear accumulation,
shorter base interval), light leaking (clamp, bilinear fix) and penumbra banding (align intervals). Memory at half
resolution is about 8 MiB for two `RGBA16F` ping-pong buffers. WebGL2 and WebGPU implementations exist
([jason.today](https://jason.today/rc), [tmpvar](https://tmpvar.com/poc/radiance-cascades/)).

## 4. What game makers ask for

Verified against GitHub on 2026-12-22 (state and reaction counts from the API; the research pass got several of
these wrong, so only checked items are listed).

| theme | requests (open unless noted) |
|---|---|
| More than 15 lights, and knowing when it fails | godot#81147 (TileMap quadrants drop lights), #68812 (closed: all lights vanish near 16), #92952 (limit undocumented, no feedback); the `lit` add-on exists for this |
| Directional light that obeys masks | godot#48757, 27 reactions |
| Blend modes that do not depend on creation order, peak-brightness modes | godot#77889 (Mix depends on node creation order), proposals#7026 Min and Max (14), #7367 OR blend, #891 clamped additive (closed) |
| Soft and contact-hardening shadows | no 2D proposal, only 3D (#3643, #4661); workarounds are SDF ray marching shaders; godot#84005 shadow pixelation; proposals#8217 nearest filtering for pixel art (9) |
| Shadow opacity per receiver, shadow-only lights | proposals#9541 (11), #4807 |
| Emissive that is visible in the dark | proposals#1478 emissive output in canvas shaders |
| 2D global illumination | proposals#9977 (closed, moved to a discussion; no engine plan) |
| Light shapes and cookies | proposals#3444 procedural light textures (closed), #11005 freeform light (9), #9855 dynamic light textures (18) |
| Tile map occluders | godot#111463 and proposals#1320 (self-shadowing walls), #564 (occluders from collision shapes); a polygon-merge request for tile occluders |
| Height and normals | proposals#8339 isometric light vectors (closed), #4587 `CanvasTexture` in a TileSet (closed) |
| Gizmos and editor feedback | proposals#6431 gizmos for `Light2D` (7) |
| Lights from particles | proposals#7606 (29), godot#87957 |
| Mask workflows removed in Godot 4 | proposals#4282 `Mask2D` (488 reactions, not strictly lighting), #7924 (closed) |

## 5. The gaps, ranked

Value is what a game maker feels; cost is worker-days for Forward+, Mobile and WebGPU plus the Compatibility port of
the cheap parts. Rank is value per cost, with GI placed by its size.

| # | gap | value | cost | note |
|---|---|---|---|---|
| 1 | No pixel tests, no stats and no feedback when lights are dropped; web path untested | high | 1 d | everything below needs this baseline (phase 0) |
| 2 | **Light selection is "first 15 in list order"**; blend order depends on list order; `DirectionalLight2D` ignores item masks | high | 1 d | popping and wrong results in busy scenes; cheapest big win (phase 1) |
| 3 | **No procedural light shapes**: a texture is mandatory, no cone, rect, line, freeform, no falloff curve | high | 1.5 d | most 2D projects author one gradient PNG per light (phase 2) |
| 4 | **Hard 1D shadows with a constant blur**, no contact hardening, no light size | high | 1.5 d | the look gap against every other 2D engine (phase 3) |
| 5 | **Tile map occluders**: one polygon per tile, internal edges self-shadow | high for tile games | 1.5 d | merge adjacent polygons per chunk, runtime sprite occluders (phase 4) |
| 6 | **Emissive**: no `EMISSION`, no emission map; sprites cannot glow in the dark | high | 1 d | HDR 2D plus glow already gives the bloom half (phase 5) |
| 7 | **Ambient occlusion and volumetric beams** (the SDF exists and nothing uses it) | medium | 2 d | one environment node, SDF AO, light shafts (phase 6) |
| 8 | **Global illumination and bounce light** | very high, the headline | 5.5 d | radiance cascades; gated by a probe (phases 7 to 10) |
| 9 | More than 15 lights per pixel, tiled | medium | 2 d | needed only by dense scenes once selection is good (phase 11) |
| 10 | Item height and height maps for 3D-ish lighting | medium | 2 d | cut for now (§12) |
| 11 | Dynamic and animated light textures (#9855) | medium | 1 d | cut for now (§12): procedural shapes answer most of it |
| 12 | Compatibility parity for the expensive features | low-medium | 3 d | cut (§12): GI and tiled lights stay off on `gles3` |

## 6. Design

### 6.1 Principles

1. **Keep forward direct lighting; add an indirect layer beside it.** Per-item masks, z ranges and `light()` shaders
   are the reason Godot's 2D lights are usable in real games, and a screen-space light buffer (Unity's model) cannot
   honor them without one buffer per mask combination. Indirect light is a property of the *scene*, not of an item, so a
   screen-space texture is the right shape for it.
2. **Everything is opt-in and compiles out.** A scene with no new property set draws with the same pipelines and the same
   pixels as before.
3. **Fragment passes, fixed formats.** `RGBA16F` render targets (core on all four renderers, `EXT_color_buffer_half_float`
   on WebGL2) and `textureGather`/`texelFetch`; no storage images, no atomics. The SDF's compute path stays as is.
4. **Server first.** Every feature is a `RenderingServer` canvas call that scene nodes drive, so GDExtensions and
   custom nodes get the same abilities, as with `canvas_light_*` today.

### 6.2 Direct lighting improvements

**Light selection and blending (phase 1).** In `_record_item_commands`, when more than 15 lights reach an item, keep the
15 with the highest importance `energy * color.max * overlap_area / (distance + 1)` (computed on the CPU from
`rect_cache` and the item's rect, only for items over the cap, so the common path is untouched), stable across frames
by tie-breaking on the light's creation index. Blend modes stop depending on order: the shader accumulates Add and Sub
lights first, then applies Mix lights, so the result is the same whatever order the lights are listed in (this fixes
godot#77889's "depends on node creation order"; the editor/runtime difference it reports is the same bug).
`DirectionalLight2D` honors `range_item_cull_mask`: the light struct gets its item mask and the instance data its
`light_mask` (the spare `pad` in `InstanceData`), checked in the directional loop (godot#48757). New blend mode
`Light2D.BLEND_MODE_LIGHTEN` (per channel max of the light and what is already there) for torches that must not blow
out (proposals#7026). `RenderInfo` gets `canvas_lights_dropped` and the editor's Debug overlay prints it; a one-time
warning names the first item that lost lights (godot#92952).

**Procedural shapes and falloff (phase 2).** `PointLight2D.shape`:

| `shape` | extra properties | notes |
|---|---|---|
| `TEXTURE` (default) | `texture`, `texture_scale` | exactly today's behavior |
| `RADIAL` | `radius`, `inner_radius`, `falloff` (`Curve`, default the engine's soft quadratic) | replaces the 256 x 256 `GradientTexture2D` everyone makes |
| `SPOT` | `radius`, `inner_radius`, `cone_angle`, `cone_inner_angle`, `falloff` | |
| `RECT` | `size`, `corner_radius`, `falloff_distance`, `falloff` | an emitting rectangle (a window, a screen) |
| `LINE` | `length`, `width`, `falloff` | a capsule: a neon tube, a laser |
| `POLYGON` (stretch) | `polygon`, `falloff_distance` | the freeform light of Unity and proposals#11005; reuses the polygon editor of `LightOccluder2D` |

The node **generates the light texture** (a small `ImageTexture`, 128 to 512 pixels on the long side, cached by
parameters and shared between lights with equal parameters) and hands it to the existing server path. This is a
deliberate choice: it needs **no shader or server change, works identically on all four renderers, and
costs the same per pixel as a textured light today** (one atlas tap). Its price is texture memory (a 256 x 256 `R8`
falloff ramp is 64 KiB per unique shape) and that very hard edges are limited by the texture size, which the
`texture_size` property (Low 128, Medium 256, High 512) controls. Editor gizmos (proposals#6431): a radius handle, cone
handles, size handles, a falloff preview in the inspector.

**Soft shadows (phase 3).** A new `ShadowFilter` value, `SHADOW_FILTER_CONTACT`, plus `Light2D.shadow_source_size` (the
light's physical radius in pixels, default 0) and `shadow_softness_max` (cap on penumbra width). The shadow map is a
1D depth along the angle, so **percentage-closer soft shadows are cheap here**: a blocker search of 4
`textureGather`s (8 texels across the angle) estimates the average blocker distance `d_b`; the penumbra width in texels
is `source_size * (d_r - d_b) / d_b` converted to angle at the receiver's distance, clamped; the filter then runs 7
gathers at that width. About 11 gathers against PCF13's 13, and the penumbra grows with the gap between occluder and
receiver (the contact-hardening look), which today's fixed kernel cannot give. Area lights (`RECT`, `LINE`) set
`shadow_source_size` from their extent by default, so their shadows soften in the right direction. Receivers that
sit closer than any blocker get no blur. An optional `shadow_pixel_snap` (nearest-neighbor shading, proposals#8217)
rounds the shadow lookup to the screen grid for pixel art.

**Occluders (phase 4).** `TileMapLayer` gets `occlusion_merge` (off by default): per physics-quadrant chunk, adjacent
tile occluder polygons are unioned with `Geometry2D.merge_polygons` into one `LightOccluder2D` per chunk, which removes the
inner edges (the self-shadow seams of godot#111463, with the layer's `cull_mode`) and cuts occluder draws by the
chunk's edge-to-area ratio (an estimate: a 16 x 16 tile chunk of solid wall goes from 256 squares to 1 polygon of 4 to 64
points). `Sprite2D.create_light_occluder_from_alpha()` (runtime counterpart of the editor action, same bitmap trace with
`epsilon` and `grow`), and `LightOccluder2D.from_collision_shape(CollisionShape2D)` (proposals#564).

### 6.3 Emission (phase 5)

* canvas_item shaders get an `EMISSION` output (`vec3`, default `vec3(0)`): added to the final color **after** lighting
  and ignoring `CanvasModulate`, so a sprite stays visible in the dark (proposals#1478). With `use_hdr_2d` the value
  can exceed 1 and feed glow; without it, `glow_hdr_threshold` below 1 is the documented route (it already is).
* `CanvasTexture` gets `emission_texture` and `emission_energy` (sampled at binding 5 of the item texture set only when
  the texture has one, selected by a batch flag like the normal and specular maps). The default `EMISSION` is
  `emission_texture * emission_energy`. Costs one texture tap on items that use it, nothing on the rest.
* `emission` is also what the GI capture pass reads (§6.5), so a glowing sprite lights its neighbors with no extra
  authoring.

### 6.4 The lighting environment, ambient occlusion and volumetric beams (phase 6)

A new node `LightingEnvironment2D` (one per viewport, like `WorldEnvironment`; the nearest to the viewport wins)
carries the global 2D lighting settings, so `CanvasModulate` stays the plain ambient color it is:

| property | meaning |
|---|---|
| `ambient_occlusion_enabled`, `_radius`, `_intensity`, `_power` | darken the ambient term near occluders, from the canvas SDF |
| `gi_enabled`, `gi_quality`, `gi_bounce_strength`, `gi_range`, `gi_item_mask` | §6.5 |
| `volumetric_enabled`, `volumetric_dust` (texture and speed) | global switch and a scrolling noise that makes beams read as haze |

**Ambient occlusion** reads `sdf_texture` (already bound at set 0 binding 7) once per lit fragment: `ao = smoothstep(0, radius,
sdf_distance)` raised to `power`, multiplied into the `CanvasModulate` term only, so lights still punch through. The
SDF is rendered when any item or the environment uses it (`r_sdf_used`), at the existing `rendering/2d/sdf/scale`
(50% by default). Cost: one tap, gated by a specialization constant. Limitation, to be documented: only
`LightOccluder2D`s with `sdf_collision` (the default) occlude.

**Volumetric beams.** `Light2D.volumetric_intensity` (default 0) draws the light's own shape **additively over the
scene after lit items** at the light's `z` position: one light-only quad per volumetric light, evaluating the same
light texture and, when `shadow_enabled`, the same shadow map, so a beam is cut by walls and by occluders in front of
it. `volumetric_dust` modulates it with scrolling noise. Cost: the light's area times one atlas tap and one shadow
lookup, on lights that opt in (estimate: under 0.2 ms for a 400 px light on a desktop GPU). This is Unity's "volumetric"
option and the answer to the god-rays requests, in 2D terms.

### 6.5 Global illumination: screen-space radiance cascades (phases 7 to 10)

**What the player sees**: emissive sprites, lights marked as bouncing, and bright areas light the walls and floors near
them, colored by what they bounce off, with soft penumbras and light that turns corners. `gi_bounce_strength` scales
it; it adds to the lit result and never replaces direct light.

**Pipeline** (all fragment passes, run once per viewport per frame before the canvas items that consume it):

1. **Capture** into a `gi_scene` target (`RGBA16F`, `gi_resolution` of the viewport: half on Forward+, Mobile and
   WebGPU desktop, quarter on phone tiers; oversize equal to the SDF's). Draws, in canvas order, with the GI
   variant of the canvas shader (a specialization constant: `EMISSION` and alpha only, no lighting):
   * items with `gi_mode` of `EMITTER` or `BOTH`: `rgb = EMISSION + (self-lit color if gi_emit_color)`, `a = 0`;
   * items with `gi_mode` of `OCCLUDER` or `BOTH`: `a = opacity` (the item's alpha), `rgb = albedo * bounce` so
     occluders tint the light they reflect;
   * lights with `gi_contribute`: their light texture quad drawn additively into `rgb` with `color * energy`, so every
     `PointLight2D` can bounce (cheap: the same quad the item pass draws);
   * `LightOccluder2D`s are rasterized as opaque with `gi_color` (a new property, default dark gray), as they are already
     drawn for the SDF, so existing level geometry blocks GI without touching sprites.
2. **Cascades**, top down. With `C` cascades (5 by default on desktop, 4 on the Low tier) each a full-size `RGBA16F`
   target in the direction-first layout: cascade `c` casts rays of length `[t_c, t_{c+1}]` from probes spaced `2^c` px apart,
   `4^c x 4` directions. **The ray is sphere traced on a jump flood field of the capture, not marched in fixed steps**
   (phase 7 probe, task 544): non-empty capture texels seed a jump flood (about 10 compute passes, each taking the nearest
   seed among the nine texels a jump away), and a ray steps by the distance to the nearest seed and samples the capture
   when it is within 1.5 px of one, at most 24 iterations per interval (12 on the Low tier). The first version of this
   design marched 8 fixed steps per interval; the probe measured the light 42 % short with a falloff of 1/r^1.8 instead of
   1/r, because an interval of cascade 3 is 128 px long and 8 steps stepped over 16 px emitters and 2 px walls. The reason
   for not using a distance field ("it holds occluder polygons only") does not apply to a field built from the capture
   target, which carries emission and opacity of everything. Each cascade then merges the cascade above it with hardware
   bilinear; on the High tier only, with the bilinear fix (one ray per neighboring upper probe), which doubles the cost for
   a small gain (thin wall leak and overshoot). Accumulation is in linear space (§3.1 ringing). The passes are compute
   passes (the probe measured those), so memory is the capture, two jump flood targets, two cascade targets (the last one
   written is the output) and nothing else.
3. **Output** `gi_irradiance` (`RGBA16F`): cascade 0's four direction bins stay separate so a lit item can weigh them by its
   normal (`irradiance(n) = sum_i max(dot(n, d_i), 0) * bin_i`, four taps, only for items with a normal map; others
   take the average, one tap).
4. **Consume**: in `canvas.glsl`, behind `sc_use_gi()` (a new bit of `sc_packed_0`), after the direct lights:
   `color.rgb += base_color.rgb * gi(screen_uv) * gi_bounce_strength` for items whose `light_mask & gi_item_mask`.
   `gi_texture` takes set 0 binding 10, with a nearest-or-linear sampler by tier.

**Per item control**: `CanvasItem.gi_mode` (None default, Emitter, Occluder, Both), `gi_emission_energy`.
`TileMapLayer` and `Sprite2D` need nothing else; `LightOccluder2D` is an occluder by default when GI is on.

**Why not the engine SDF for tracing**: it holds occluder polygons only, at 50% scale with an oversize margin, and it
cannot carry color. The capture target carries emission and opacity of everything, so the distance field the tracing
steps by is built from the capture (the jump flood), not taken from the engine's.

**Phase 8 as built** (task 545): the capture draws the items with a `gi_mode` through the real canvas shader (a
specialization bit `use_gi_capture`: premultiplied radiance in rgb, opacity in alpha, with a premultiplied blend so emitters
add and occluders cover; the instance's light-count bits carry the item's mode, since no light is drawn there). It is a
nested `canvas_render_items` into an `RGBA16F` render target of the padded GI size, with the items relinked into a list of
their own. Items that are clipped, in a canvas group or reading the screen texture are left out for now. One canvas per
viewport feeds the passes (the last canvas that has marked items wins). The passes are compute passes
(`RendererRD::CanvasGI`, `canvas_gi_jfa.glsl`, `canvas_gi_cascade.glsl`). The output is cascade 0 in `cascades[0]`, in the
direction-first layout (`viewport_get_canvas_gi_info()` names it). Settings: `rendering/2d/gi/enabled`, `resolution`,
`cascades`, `quality`, `occluder_bounce`, and `LightingEnvironment2D`'s `gi_enabled` key for one viewport.

**Cost (measured by the phase 7 probe, task 544, `webgpu_tests/lighting_2d_gi_probe/`)**: half resolution (960 x 540 for a 1080p
viewport), 5 cascades, sphere tracing and the jump flood cost **0.35 ms native and 0.40 ms in Chrome WebGPU on an RTX 4080
SUPER** (0.10 ms of it the flood; the capture and the consume step are not in the probe), 1.5 to 1.6 ms at full 1080p with 6
cascades, and 0.12 to 0.16 ms at quarter resolution with 4 cascades; the bilinear fix doubles it (0.65 ms at half
resolution). The GTX 1080 number was pending when this was written. Phone, Razr 60 (Mali-G615): 10.2 ms at quarter
resolution and 4 cascades, 4 times the 2 to 3 ms this design aimed at, so **GI is off by default on mobile adapters and
the phone setting is an opt-in at an eighth resolution** (an extrapolation, not a measurement). Memory: five `RGBA16F`
targets of the padded GI size (4.2 MiB each at half resolution, about 21 MiB; 5 MiB at quarter). Zero cost when `gi_enabled`
is off (no passes, no targets, the specialization constant off).

**Phases 9 and 10 as built, and the tier matrix** (task 545): items take the light in `canvas.glsl` (`sc_use_gi`, binding 10,
the item mask and `gi_bounce_strength`; `CanvasItem.gi_mode`, `gi_emission_energy`, `gi_emit_color`; a `TileMapLayer` copies the three
to the canvas items of its quadrants). Checked against the code on 2026-12-22, the matrix is:

| tier | `rendering/2d/gi/enabled` default | when it is turned on | resolution, cascades, quality |
|---|---|---|---|
| desktop, Forward+ or Mobile renderer | off | runs | Half, 5, Medium (project settings) |
| web, desktop browser, WebGPU | off | runs; same cost as native | same |
| phone: the `mobile` feature, or a web export with `web_android` or `web_ios` | off | nothing unless `rendering/2d/gi/allow_on_mobile` | the same defaults; the opt-in user sets Eighth |
| Compatibility, web without WebGPU | off | runs as fragment passes (task 919); without float colour buffers nothing, one warning | same |

Differences from what this section planned: GI is off by default **everywhere**, not only on mobile (it is a feature a project turns
on); there is no per-tier default resolution (Half on every tier, Eighth is advice for the phone opt-in, since the phone tier is
unmeasured below the probe's quarter); cascade count and quality are independent settings (no "Low tier = 4 cascades"); the
mobile gate is `allow_on_mobile`, read where the passes are decided (`CanvasGI2D::is_allowed_on_this_device()`), so a
`LightingEnvironment2D.gi_enabled` does nothing on a phone either. Task 592 built both: `Light2D.gi_contribute`
draws each such light into the capture through the lit canvas path, as a compact source at its middle, and every
`LightOccluder2D` with a mask bit is drawn over it with `gi_color` (`canvas_gi_occluder.glsl`; open polygons as a band two GI
pixels wide). Cull mode is ignored.

**Cost as built (phase 10, task 545).** Build queue job 52, GTX 1080 (steadied clocks, 5 pairs), 1280 x 720, a scene of 12 emitters and 40
occluders, 5 cascades, GPU ms of the viewport added over the same scene with GI off (0.017 ms):

| variant | GPU ms | share of 16.7 ms |
|---|---|---|
| quarter | 0.226 | 1.4 % |
| half (default) | 0.759 | 4.6 % |
| half, High (bilinear fix) | 1.468 | 8.8 % |
| full | 3.787 | 22.7 % |
| half, no item taking the light (passes only) | 0.756 | 4.5 % |

The consume step in the item shader costs 0.003 ms in this scene, below anything the queue can separate from the passes. The GTX 1080
is about 4 times slower than the RTX 4080 SUPER of the probe (0.35 ms at half and 1080p, which is 0.16 ms at 720p by pixel count against
0.76 ms here), so a 1080p viewport on a GTX 1080 costs about 1.7 ms at half: inside the budget of §7 for a desktop floor card, with
Full out of it on that card (3.8 ms at 720p). Web, Chrome on the RTX 4080 SUPER: the probe's sphere traced rows are 0.16 ms (quarter, 4
cascades), 0.40 ms (half), 0.70 ms (half, bilinear fix) and 1.62 ms (full, 6 cascades); the engine's own passes in Chrome on WebGPU (job 56, CHI, RTX 4080 SUPER, 1280 x 720, 5 pairs, GPU ms of the viewport, mean of the non-zero
samples) took 0.103 ms at quarter, 0.219 ms at half, 0.417 ms at half High and 0.688 ms at full, with GI off at 0.008 ms and half with no
item taking the light at 0.219 ms. Phone, Razr 60 (Mali-G615, Chrome WebGPU, `run_bench_phone.mjs`, 1280 x 720, `mobile=1`, GPU ms of the viewport, mean of 300 frames): eighth 4.67 ms, quarter 7.56 ms (quality Low 7.55), half 20.9 ms. The `off` baseline page never finished on the phone in two tries (cause not found), so these are totals, not differences; the scene without GI is well under 1 ms. Even Eighth is 28 % of a 16.7 ms frame, above the 2 to 3 ms aim: the phone stays an off-by-default opt-in, and Eighth is the only setting worth offering.

**Failure modes and their fixes** (from §3.1): ringing (linear accumulation, short base interval), leaking through thin
walls (clamped UVs, bilinear fix on High, GI resolution not above occluder thickness), camera-motion shimmer (probe grid
snapped to world, the same trick as `texture_sdf`'s oversize), and a one-frame lag if the capture reads last frame's
transforms (it does not: same frame, same item list).

**Compatibility**: the passes are fragment passes on `RGBA16F`, which WebGL2 supports with `EXT_color_buffer_half_float`;
the port is real work (a GLES3 version of the capture variant and the cascade shader), was cut from v1 and was built for task
919: a pass-for-pass copy of the compute passes (`drivers/gles3/effects/canvas_gi.cpp`), the same numbers as Forward+.

### 6.6 Tiled lights (phase 11, optional)

After phase 1 the per-item cap rarely bites. For scenes that need more than 15 overlapping lights on large items, a
CPU-built screen tile grid (16 px tiles, 120 x 68 at 1080p) lists the lights that touch each tile, up to 64, in a
storage buffer (about 0.5 MiB); the fragment shader reads its tile's list instead of the per-item list and checks
`item.light_mask`, the z range and the shadow mask per light (all moved into the light and instance structs in phase
1). `rendering/2d/lighting/tiled_lights` default off, then on by default one release after it proves out.
Forward+, Mobile and WebGPU only. This is the same idea as `lit`'s uncapped lights, but with the engine's masks intact.

### 6.7 API sketch

```
# Light2D (base)
enum ShadowFilter { NONE, PCF5, PCF13, CONTACT }                    # CONTACT is new (before MAX)
enum BlendMode    { ADD, SUB, MIX, LIGHTEN }                        # LIGHTEN is new
float shadow_source_size = 0.0           # px; 0 keeps the fixed blur
float shadow_softness_max = 64.0         # px, cap on the penumbra
bool  shadow_pixel_snap = false
float volumetric_intensity = 0.0
bool  gi_contribute = false              # the light bounces when GI is on
# PointLight2D
enum Shape { TEXTURE, RADIAL, SPOT, RECT, LINE, POLYGON }
Shape shape = TEXTURE
float radius, inner_radius, cone_angle, cone_inner_angle, falloff_distance, corner_radius
Vector2 size ; float length, width ; PackedVector2Array polygon ; Curve falloff
enum TextureSize { LOW, MEDIUM, HIGH } texture_size = MEDIUM
# CanvasItem
enum GIMode { NONE, EMITTER, OCCLUDER, BOTH } gi_mode = NONE ; float gi_emission_energy = 1.0
# CanvasTexture
Texture2D emission_texture ; float emission_energy = 1.0
# canvas_item shader: vec3 EMISSION
# TileMapLayer: bool occlusion_merge ; Sprite2D.create_light_occluder_from_alpha() ; LightOccluder2D.from_collision_shape()
# LightOccluder2D: Color gi_color
# LightingEnvironment2D (node): ambient_occlusion_*, gi_*, volumetric_*
# RenderingServer: canvas_light_set_shape_params(), canvas_light_set_shadow_source(), canvas_light_set_volumetric(),
#   viewport_set_canvas_lighting(viewport, params), canvas_item_set_gi_mode(), RenderInfo.canvas_lights_dropped
# Project settings: rendering/2d/lighting/tiled_lights, rendering/2d/lighting/light_texture_size,
#   rendering/2d/gi/resolution (Half, Quarter), rendering/2d/gi/cascades, rendering/2d/gi/quality (Low, Medium, High)
```

## 7. Per-feature cost budget

Cost in the item fragment shader is counted in **texture taps per lit pixel per light** (a `textureGather` is one tap;
ALU is secondary on desktop and about half the cost on Mali). Estimates; phase 0 measures the baseline rows.

| feature | extra per lit pixel | extra passes | memory | desktop (estimate) | Mali phone (estimate) |
|---|---|---|---|---|---|
| today: textured light | 1 atlas tap | 0 | atlas | baseline | baseline |
| today: PCF5 / PCF13 shadow | +5 / +13 gathers | 4 sector draws per light | 4 MiB atlas | baseline | baseline |
| light selection, blend order, directional mask | 0 to 1 ALU | 0 | 0 | none | none |
| procedural shapes | 0 (same atlas tap) | 0 | 64 KiB per unique shape | none | none |
| contact-hardening shadows | 11 gathers (vs 13 for PCF13) | 0 | 0 | none to slightly less than PCF13 | same as PCF13 |
| tile occluder merge | 0 | fewer occluder draws | less CPU memory | shadow pass 2 to 10x cheaper on tile maps | same |
| emission | 1 tap on items with an emission map | 0 | map | none | none |
| SDF ambient occlusion | 1 tap | 0 (SDF exists) | SDF | under 0.05 ms at 1080p | about 0.5 ms |
| volumetric beam | light area x (1 atlas + 1 shadow tap) | 0 | 0 | under 0.2 ms per 400 px light | about 1 ms per 400 px light |
| GI | 1 tap (4 for normal-mapped items) | 1 capture + about 10 jump flood + 4 to 6 cascades | 21 MiB desktop (half res), 5 MiB quarter | 0.35 ms RTX 4080 (0.40 Chrome) at half res and 5 cascades; **0.76 ms GTX 1080 at 720p** (job 52), 3.8 ms at full | 10.2 ms measured by the probe at quarter res: off by default, opt-in at an eighth (engine: 4.7 ms at eighth, 7.6 quarter, 20.9 half) |
| tiled lights | 1 buffer read per light, no list cap | 0 (CPU build under 0.1 ms) | 0.5 MiB | saves most on big items | same |

Everything off: no new taps, no new passes (specialization constants, `gi_enabled` false skips the passes).

## 8. Phases

Each phase is a shippable piece of about a worker-day with its own tests and docs, and each lands on Forward+, Mobile and
WebGPU, with the Compatibility port inside the estimate for phases 0 to 6. Order is value per cost, with GI gated by
a probe.

| phase | what | effort | tests | docs |
|---|---|---|---|---|
| **0 Baseline** | fixtures (N lights, shadows, normal-mapped tile map, directional, SDF), reference renders of the unchanged renderer on native Vulkan, GL and WebGPU; frame cost script (CPU and GPU ms) natively and in real-GPU Chrome; `RenderInfo.canvas_lights_dropped`, a once-only warning, an editor overlay of lights per item | 1 d | pixel parity of the fixtures between native and web (the fork's `--parity` pattern), cost rows recorded | manual: a "Limits" table; class XML for `RenderInfo` |
| **1 Selection and blending** | importance-based light choice, order-independent blend, `LIGHTEN`, `DirectionalLight2D` honors the item mask; the light struct and instance data carry the masks (needed again by phase 11) | 1 d | old fixtures unchanged under 1 LSB below the cap; new fixtures: 40 lights over one big sprite chooses the strongest; Mix scene identical for two creation orders; a directional light with a mask | `Light2D.xml`, `DirectionalLight2D.xml`, manual, differences page |
| **2 Shapes** | `PointLight2D.shape` with texture generation, falloff `Curve`, gizmos; polygon shape as a stretch | 1.5 d | generated texture against an analytic reference (max error); old textured lights identical; editor gizmo drag by the Xvfb harness | class XML, manual, wiki |
| **3 Soft shadows** | `SHADOW_FILTER_CONTACT`, `shadow_source_size`, `shadow_pixel_snap`; Compatibility port | 1.5 d | a wall and a post at known distances: penumbra width against the geometric formula within a texel; existing filters identical; cost against PCF13 | class XML, manual, wiki |
| **4 Occluders** | `TileMapLayer.occlusion_merge`, `Sprite2D.create_light_occluder_from_alpha`, `from_collision_shape` | 1.5 d | merged vs unmerged tile map: identical shadows except seams; occluder draw count; no self-shadow seam | class XML, manual |
| **5 Emission** | `EMISSION`, `CanvasTexture.emission_*`, docs for HDR 2D plus glow | 1 d | emissive sprite visible in a fully dark scene; other items unchanged; shader compile in all variants | class XML, shader reference, manual |
| **6 Environment** | `LightingEnvironment2D`, `viewport_set_canvas_lighting`, SDF ambient occlusion, volumetric beams | 2 d | AO against the SDF value; a beam cut by a wall; both off is pixel identical | class XML, manual |
| **7 GI probe (gate)** | the capture and cascade passes as a standalone probe on Forward+, WebGPU Chrome, and the phone (Razr 60 over adb): ms per pass at three resolutions, leaks and ringing on a fixture | 1 d | the numbers go in this file, §7 replaced by measurements; **decision point** for phases 8 to 10 | this file |
| **8 GI passes** | capture variant, cascade shaders, ping-pong targets, `RendererRD::CanvasGI`, `rendering/2d/gi/*` settings, spec constant | 2 d | pass-level checks: a single emitter in an empty scene falls off as 1/r; a thin wall blocks light (leak check); the bilinear fix on and off | class XML |
| **9 GI consumption** | `sc_use_gi`, `gi_texture` binding, normal-aware bins, `gi_mode`, `gi_contribute`, `gi_color`, tiers | 1.5 d | GI against a brute-force 2D path-traced reference of the same fixture (mean error under a tolerance, set from the probe), camera pan stability, old fixtures unchanged with GI off | class XML, manual, wiki, differences page |
| **10 GI validation** (built 2026-12-22; job 56 pending) | web and phone cost runs, matrix of tiers, the manual's GI page with authoring guidance | 1 d | cost rows against §7, real-GPU Chrome parity with native | manual, wiki |
| **11 Tiled lights (optional)** | tile grid build, shader path, setting | 2 d | 200 lights over one background; no dropped light; cost against the per-item path | manual |

Total: 17 worker-days with everything; 15 without the optional tiled lights; 9.5 for phases 0 to 6 (no GI); the GI block (phases 7 to 10) is 5.5 d.

## 9. Measurements not taken, and what takes them

The task asked for a rough native count of a scene with N lights. It was **not taken**: the media server's GPU lock
(`media-gpu`) was held by another task for the whole session, with two more queued behind it, and the rule is that
benchmarks run there and nowhere else. The fixture is ready: `/tmp/claude-1000/s/261321234883/scratchpad/w537/proj`
(a 1920 x 1080 field of 510 sprites, `N` point lights with shadows 0 or 1, `K` occluders, normal maps 0 or 1, prints CPU
and GPU milliseconds; run with `-- <lights> <shadow> <occluders> <normal>`). Phase 0 should adopt it. Until then every
cost in §7 is an estimate from tap counts and published numbers.

## 10. Testing

* **Pixel tests against stored references**, the fork's standing pattern: native Vulkan Forward+ is the reference, the
  web export (real GPU Chrome on Xvfb) is compared with `--parity`-style tolerances, Compatibility compared with its own
  reference. Fixtures: 12 lights over a tile map, normal-mapped sprites under a moving light, a shadow-casting
  room, a directional light with masks.
* **Backward compatibility**: phases 1 to 6 reuse the phase 0 references; with no new property set the images must
  match to within one 8-bit step. A test must be able to fail: each phase proves its new test fails when the feature
  is broken (the repo's rule).
* **Behavior over text**: GI is checked against a brute-force reference render of the same fixture (a small CPU path
  tracer in the test, 2D, a few hundred rays per pixel at low resolution), not against its own previous output.
* **Cost tests**: the §7 rows, GPU time through `RenderingServer.viewport_get_measured_render_time_gpu`, on the media
  server natively and in Chrome, and on the phone for the phone tier. A specialization constant that is off must show no
  difference to the baseline within noise.
* **Doc checks**: the class XML is complete (every new entry has a description); the manual page builds.

## 11. Risks and open questions

* **Upstream drift.** Godot's 2D lighting has had active upstream work for two years; a sync will conflict in
  `canvas.glsl`. Mitigation: new code in new files, small commented hunks, and a conflict note in the phase commit.
* **GI quality vs pixel art.** Radiance cascades at half resolution blur the light across a pixel-art grid. The GI
  resolution is a setting and the output sampler can be nearest; pixel-art games may want Full. Decide with a pixel-art
  fixture in phase 7.
* **The probe may say no on phones.** Then GI ships Desktop and Web (WebGPU) only, mobile opt-in, as designed.
* **WebGPU texture count.** The canvas set 3 already holds color, normal and specular; emission is a fourth; a
  generous but finite budget (48), checked by the existing limit tests.
* **Shader permutations on the web.** Each new specialization bit multiplies baked pipelines; first paint on the web must
  not compile at runtime (task 522). The bit count added is two (`gi`, `ao`), the rest are uniform-driven.
* **`CanvasModulate` semantics.** Ambient occlusion multiplies it, so a project with a `CanvasModulate` of white and
  no lights sees AO on everything; AO is therefore off by default and documented.

## 12. What I would cut

* **Item height and height maps** (3D-ish self-shadowing, parallax): a large authoring burden for a niche; normal maps plus
  `Light2D.height` and GI normals cover the look. Revisit after v1.
* **Dynamic and animated light textures** (#9855): procedural shapes answer most of it, and a live viewport texture
  in the decal atlas is an atlas redesign. Offer a `texture` that is re-uploaded when an `AnimatedTexture` frame
  changes only if cheap.
* **GI and tiled lights on Compatibility**: needs a second implementation of the capture and cascade shaders; leave
  the warning.
* **Holographic radiance cascades and temporal reuse**: better thin-wall behavior and cost, but a research
  implementation and not necessary; keep the hooks.
* **Baked 2D light maps and Terraria-style tile propagation**: static-scene features better built as an add-on
  on top of the capture pass; the server API does not prevent it.
* **A fixed light buffer for blend styles** (Unity's model): breaks per-item masks and `light()` shaders; the
  order-independent forward blend plus `LIGHTEN` covers what blend styles are used for.
* **Polygon light** can slip out of phase 2 if the editor work is more than a day.

## 13. Decisions log

| date | decision |
|---|---|
| 2026-12-22 | Keep forward per-item direct lighting; indirect light is a separate screen-space layer. |
| 2026-12-22 | Procedural light shapes generate textures in the node, not new shader paths. |
| 2026-12-22 | GI traces a capture target, not the engine SDF; fragment passes only. |
| 2026-12-22 | GI is gated by a probe (phase 7) and off by default on mobile adapters. |
| 2026-12-22 | Project owner: build GI, behind the phase 7 probe (board task 544; GI itself is 545). |
| 2026-12-22 | Project owner: scene-wide settings live in a `LightingEnvironment2D` node, not in `Environment`. |
| 2026-12-22 | Project owner: light shapes are a `PointLight2D.shape` property, not separate node classes. |
| 2026-12-22 | Project owner: Compatibility gets phases 0 to 6; GI and tiled lights warn and do nothing there; GI is off by default on mobile until the probe shows it fits. |
| 2026-12-22 | Phase 7 probe (task 544, `webgpu_tests/lighting_2d_gi_probe/`): GO WITH LIMITS. GI costs 0.35 ms (native) to 0.40 ms (Chrome WebGPU) per frame at half resolution and 5 cascades on an RTX 4080 SUPER, 1.5 to 1.6 ms at 1080p, and 0.12 to 0.16 ms at quarter resolution with 4 cascades. The design's 8 fixed march steps per interval do not work (light 42 % short, wrong falloff); the trace must be sphere tracing on a jump flood field of the capture (+0.1 ms at half resolution). Razr 60 (Mali-G615): 10.2 ms at quarter resolution with 4 cascades and sphere tracing, 4 times the 2 to 3 ms target, so GI is NO-GO on phones by default (opt-in at lower resolution only). GTX 1080 number pending (bq job 41). |
| 2026-12-22 | Phase 8 (task 545): GI traces a capture target with a jump flood and sphere tracing; five cascades, `rendering/2d/gi/*`; GTX 1080 cost measured (job 51: 0.76 ms at half, 720p). |
| 2026-12-22 | Phase 9 (task 545): items take GI in `canvas.glsl` (`sc_use_gi`, binding 10); `gi_mode` on `CanvasItem`; user approved the look "a glowing sprite lights the walls and floor". `Light2D.gi_contribute` not built: it needs a capture-only item in the canvas shader, which task 588 is changing. |
| 2026-12-22 | Phase 10 (task 545): GI is off by default on every tier, and a phone needs `allow_on_mobile` (checked against the code); no per-tier default resolution; a `TileMapLayer` passes `gi_mode` to its tile items (found by writing the authoring guide: a tile map set to Occluder blocked nothing); the manual gets its own page, `tutorials/2d/2d_global_illumination.rst`. Phone run taken (4.7 ms at eighth: still opt-in only). Open: `gi_contribute`, `LightOccluder2D` as a GI occluder, more than one canvas. |
| 2026-12-25 | Task 592: `gi_contribute` and occluders in GI built; occluders block by default (`gi_color.a` opts out). Open: more than one canvas. |
| 2026-12-27 | Task 919: GI on Compatibility and WebGL 2, as fragment passes (not a probe grid, so the look matches). |


## 14. References

* Engines: [Unity URP 2D lights](https://docs.unity3d.com/Manual/urp/Lights-2D-intro.html), [2D light properties](https://docs.unity3d.com/Packages/com.unity.render-pipelines.universal@17.0/manual/2DLightProperties.html),
  [2D shadows](https://docs.unity3d.com/Manual/urp/2DShadows.html); [Defold lights](https://defold.com/manuals/light/),
  [defold/sample-lights-and-shadows](https://github.com/defold/sample-lights-and-shadows); [Bulb for GameMaker](https://github.com/JujuAdams/Bulb);
  [Crystal](https://foxyofjungle.itch.io/crystal-2d-lighting-engine); [Paper 2D sprites](https://dev.epicgames.com/documentation/en-us/unreal-engine/paper-2d-sprites-in-unreal-engine).
* Radiance cascades: [Raikiri/RadianceCascadesPaper](https://github.com/Raikiri/RadianceCascadesPaper), [arXiv:2408.14425](https://arxiv.org/abs/2408.14425),
  [Holographic RC, arXiv:2505.02041](https://arxiv.org/abs/2505.02041), [GM Shaders part 1](https://mini.gmshaders.com/p/radiance-cascades), [jason.today/rc](https://jason.today/rc),
  [radiance.wiki](https://radiance.wiki/), [tmpvar WebGPU](https://tmpvar.com/poc/radiance-cascades/).
* Godot add-ons: [shawndeprey/lit](https://github.com/shawndeprey/lit), [samuelbigos/godot_2d_global_illumination](https://github.com/samuelbigos/godot_2d_global_illumination),
  [Sohojoe/radiance-cascades-godot](https://github.com/Sohojoe/radiance-cascades-godot).
* Godot issues (checked 2026-12-22): [godot#81147](https://github.com/godotengine/godot/issues/81147), [#68812](https://github.com/godotengine/godot/issues/68812),
  [#92952](https://github.com/godotengine/godot/issues/92952), [#48757](https://github.com/godotengine/godot/issues/48757), [#77889](https://github.com/godotengine/godot/issues/77889),
  [#84005](https://github.com/godotengine/godot/issues/84005), [#111463](https://github.com/godotengine/godot/issues/111463), [#87957](https://github.com/godotengine/godot/issues/87957);
  proposals [#7026](https://github.com/godotengine/godot-proposals/issues/7026), [#9855](https://github.com/godotengine/godot-proposals/issues/9855), [#9541](https://github.com/godotengine/godot-proposals/issues/9541),
  [#1478](https://github.com/godotengine/godot-proposals/issues/1478), [#8217](https://github.com/godotengine/godot-proposals/issues/8217), [#11005](https://github.com/godotengine/godot-proposals/issues/11005),
  [#6431](https://github.com/godotengine/godot-proposals/issues/6431), [#7606](https://github.com/godotengine/godot-proposals/issues/7606), [#564](https://github.com/godotengine/godot-proposals/issues/564),
  [#9977](https://github.com/godotengine/godot-proposals/issues/9977), [#4282](https://github.com/godotengine/godot-proposals/issues/4282).
* In this tree: `servers/rendering/renderer_rd/renderer_canvas_render_rd.cpp`, `shaders/canvas.glsl`, `canvas_occlusion.glsl`,
  `canvas_sdf.glsl`, `canvas_uniforms_inc.glsl`, `servers/rendering/renderer_viewport.cpp`, `drivers/gles3/rasterizer_canvas_gles3.cpp`,
  `scene/2d/light_2d.*`, `light_occluder_2d.*`, `doc/classes/Light2D.xml`; `../godotwebgpu-docs/tutorials/2d/2d_lights_and_shadows.rst`;
  `webgpu_site/RAY_TRACING_DESIGN.md` for the probe-then-build pattern.
