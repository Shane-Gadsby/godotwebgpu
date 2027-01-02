# 2D lighting: agent guide

For coding agents building 2D games with this fork's lighting: `PointLight2D` shapes, contact-hardening shadows, emission,
`LightingEnvironment2D` (ambient occlusion, light beams, 2D global illumination), tiled lights, and the lighting project settings. It
is complete enough to work from without the human docs. Official Godot has none of what is marked **fork** below; everything else
is stock behavior.

- **Last checked against:** commit `283b19100ab` (`webgpu-4.8`, 2026-12-22).
- **Checked by:** `docs/agents/tests/check_rendering_guides.sh`. It runs every `gdscript check` block here, checks each name in
  backticks against `ClassDB` and `ProjectSettings`, and checks each default in section 12 against the engine.
- **When sources disagree**, trust in this order: the engine (section 12 is checked), `doc/classes/*.xml`, this guide, the docs site
  and the wiki, the design document. `webgpu_site/LIGHTING_2D_DESIGN.md` still says "designed, not started" at the top. Phases 0 to
  6, tiled lights, and 2D global illumination are built (`webgpu_notes/TASKS.md` §2.93); read the design for the why, not the status.
- Human docs: https://shane-gadsby.github.io/estragon-docs/tutorials/2d/2d_lights_and_shadows.html and
  https://shane-gadsby.github.io/estragon-docs/tutorials/2d/2d_global_illumination.html. Tests: `webgpu_tests/lighting_2d/`,
  `webgpu_tests/lighting_2d_shapes/`, `webgpu_tests/lighting_2d_gi/`, `webgpu_tests/lighting_2d_occluders/`.

## 1. The rules

1. **Everything new is off by default and free while off.** A scene that uses none of it renders as in official Godot, bit for bit.
   You turn each thing on; nothing changes under you.
2. **Light a scene in this order.** `CanvasModulate` for the dark ambient color, then lights for what you aim, then emission for
   things that glow, then `LightingEnvironment2D` for ambient occlusion and beams, then global illumination for the soft spill.
   Stop when it looks right: each step costs more than the last.
3. **Use a shape, not a texture, for a plain light.** `PointLight2D.shape = PointLight2D.SHAPE_RADIAL` needs no texture file. The
   default `SHAPE_TEXTURE` still needs `texture`: a `PointLight2D` with the default shape and no texture lights nothing.
4. **A canvas item draws at most 15 lights.** More are silently dropped, the weakest first. Check the counter (section 9) in a busy
   scene, then split big sprites and tile maps, or turn on tiled lights.
5. **Global illumination is a viewport effect, not a light.** It costs the same for one glowing sprite or a hundred. Mark what
   glows or blocks with `CanvasItem.gi_mode`; a `PointLight2D` bounces only with `gi_contribute`, and `LightOccluder2D`s
   block the bounce.
6. **Never make GI or beams a phone default.** GI does nothing on phones unless `rendering/2d/gi/allow_on_mobile` is on, and it
   costs 4.7 to 20.9 ms there (section 8). Author the scene so it reads well without it.
7. **Do not read the screen back to check a look.** On the web a synchronous `get_image()` of a viewport returns `null`; use
   `await get_viewport().get_texture().get_image_awaitable()` (see `Web-Export-Agent-Guide.md`).

## 2. A complete scene to copy

A dark room: a lamp that glows and lights its surroundings, a shadow-casting torch with a beam, a window of light, ambient
occlusion, and global illumination. Everything is built from code so it can be pasted into any `Node2D` scene. All of it works on every
renderer, Compatibility and WebGL 2 included.

```gdscript check
extends Node2D


func _ready() -> void:
	# 1. Ambient: everything not lit goes this dark.
	var ambient := CanvasModulate.new()
	ambient.color = Color(0.12, 0.14, 0.22)
	add_child(ambient)

	# 2. A wall that casts shadows (the occluder) and, for GI, blocks and tints bounced light.
	var wall := Sprite2D.new()
	wall.texture = PlaceholderTexture2D.new()
	(wall.texture as PlaceholderTexture2D).size = Vector2(32, 160)
	wall.position = Vector2(220, 0)
	wall.gi_mode = CanvasItem.GI_MODE_OCCLUDER  # GI: this blocks light by its alpha
	add_child(wall)
	var occluder := LightOccluder2D.new()
	var poly := OccluderPolygon2D.new()
	poly.polygon = PackedVector2Array([Vector2(-16, -80), Vector2(16, -80), Vector2(16, 80), Vector2(-16, 80)])
	occluder.occluder = poly
	wall.add_child(occluder)

	# 3. A torch: a radial light from code, no texture file, with soft contact-hardening shadows.
	var torch := PointLight2D.new()
	torch.shape = PointLight2D.SHAPE_RADIAL
	torch.radius = 260.0
	torch.inner_radius = 24.0
	torch.energy = 1.4
	torch.color = Color(1.0, 0.75, 0.45)
	torch.shadow_enabled = true
	torch.shadow_filter = Light2D.SHADOW_FILTER_CONTACT
	torch.shadow_source_size = 10.0  # the light's own radius in pixels: bigger means softer shadows
	torch.volumetric_intensity = 0.6  # draws a beam, needs volumetric_enabled on the environment
	torch.volumetric_use_energy = true  # the beam follows energy, so a flicker flickers the beam too
	torch.position = Vector2(-100, 0)
	add_child(torch)

	# 4. A window of light: a rectangle with a soft edge, no shadows.
	var window := PointLight2D.new()
	window.shape = PointLight2D.SHAPE_RECT
	window.size = Vector2(120, 80)
	window.falloff_distance = 40.0
	window.color = Color(0.6, 0.7, 1.0)
	window.position = Vector2(0, -240)
	add_child(window)

	# 5. A lamp that glows by itself and lights the walls around it through GI.
	var lamp := Sprite2D.new()
	lamp.texture = PlaceholderTexture2D.new()
	(lamp.texture as PlaceholderTexture2D).size = Vector2(24, 24)
	lamp.modulate = Color(1.0, 0.55, 0.2)
	lamp.position = Vector2(-100, 120)
	lamp.gi_mode = CanvasItem.GI_MODE_EMITTER
	lamp.gi_emission_energy = 3.0
	add_child(lamp)

	# 6. The scene-wide settings: one per viewport, the first in the tree wins.
	var env := LightingEnvironment2D.new()
	env.ambient_occlusion_enabled = true
	env.volumetric_enabled = true
	env.gi_enabled = true
	add_child(env)


func check() -> String:
	var lights := 0
	for c in get_children():
		if c is PointLight2D:
			lights += 1
	if lights != 2:
		return "expected 2 lights, got %d" % lights
	var env: LightingEnvironment2D
	for c in get_children():
		if c is LightingEnvironment2D:
			env = c
	if env == null or not env.gi_enabled or not env.volumetric_enabled:
		return "environment missing or its switches are off"
	return ""
```

The `gdscript check` marker is for the checker only; remove it when you copy the block.

## 3. Lights

`PointLight2D` (fork: `shape`, the shaped-light properties, and the volumetric ones) and `DirectionalLight2D` are the lights;
`CanvasModulate` is the ambient color. A light's **color**, **energy**, **blend_mode**, and the masks are stock.

### Shapes (fork)

`PointLight2D.shape` chooses what gives the light its outline. Shaped lights draw a texture for you (white, the shape in its alpha),
so they are lit, shadowed, blended, and normal-mapped exactly like a textured light, and cost the same to draw. The texture is made
when the shape changes, not each frame, and lights with the same parameters share one. A radial or spot light of any radius shares
its texture with every other of the same softness, so a hundred torches cost one texture.

| `shape` | Properties that matter | Use it for |
| --- | --- | --- |
| `PointLight2D.SHAPE_TEXTURE` (default) | `texture`, `texture_scale` | An authored light picture. `texture_scale` only applies here |
| `PointLight2D.SHAPE_RADIAL` | `radius`, `inner_radius`, `falloff` | Torches, lamps, explosions |
| `PointLight2D.SHAPE_SPOT` | as radial, plus `cone_angle`, `cone_inner_angle` | Flashlights, car lights. Points along the node's `+x`: rotate the node to aim |
| `PointLight2D.SHAPE_RECT` | `size`, `corner_radius`, `falloff_distance` | A window, a screen, a doorway |
| `PointLight2D.SHAPE_LINE` | `length`, `width` | Neon tubes, lasers |
| `PointLight2D.SHAPE_POLYGON` | `polygon`, `falloff_distance` | A room, a bay window, a flame. May be concave |

- A shaped light is as large as its `radius`, `size` or `length` says, in pixels. Scale the node to change it; `texture_scale` is ignored.
- `falloff` is a `Curve`; `null` gives the built-in soft quadratic `(1 - t)^2`. Its x runs from `inner_radius` to `radius` (radial,
  spot) or from the shape's edge to `falloff_distance` (rect, line, polygon).
- A polygon of fewer than 3 points lights nothing and shows a node warning. A self-crossing polygon has holes (even-odd rule).
- `texture_size` (`PointLight2D.TEXTURE_SIZE_LOW`, `_MEDIUM`, `_HIGH`: 128, 224, 480 texels along the long side) only matters for a
  hard edge on a large light. The default `_MEDIUM` is right for almost everything; `_HIGH` costs atlas memory.
- A hard edge (`falloff_distance = 0`, `cone_inner_angle == cone_angle`) is up to one texel soft when the light is bigger on screen
  than `texture_size`.
- `offset` moves the light's picture; shadows still start from the node's position.

### Several lights, one item: the 15-light limit

Lights are applied in each canvas item's own fragment shader, so the limit is per item. A large sprite or a `TileMapLayer`
quadrant is one item and meets the limit first.

| Limit | Value | Past it |
| --- | --- | --- |
| Positional lights per canvas item | 15 | the rest are not drawn on that item |
| Lights per render (one viewport's canvas) | 256 (64 on Compatibility with small uniform buffers) | the rest do nothing |
| Directional lights | 8 | the rest are ignored |
| Shadow-casting lights | 256 | the rest cast no shadow |

- **fork:** when more than 15 reach an item, it keeps the 15 that matter most (brighter, closer, covering more of it), stable from
  frame to frame. `rendering/2d/lighting/light_selection` is `0` Importance (default) or `1` List Order, the official behavior.
- **fork, tiled lights:** `rendering/2d/lighting/tiled_lights = true` finds lights per 16 by 16 screen tile (up to 64 per tile)
  instead of per item, so one pixel can take more than 15. Range and shadow masks, Z range still apply. Use it when you cannot
  split the scene (one big background under 40 lights). It is **not a speed-up**: each lit pixel pays for the lights in its tile, the
  tile lists are built on the CPU each frame, and they take about 0.5 MiB at 1080p. Off: every scene renders as before. On every
  renderer. Compatibility reads the tile lists only for the items which more than 15 lights reach, so other items cost what they
  did; an item whose material reads nine textures or more may keep 15 there on 16-texture-unit devices.
- **fork:** `rendering/2d/lighting/order_independent_blend = true` makes the result independent of the order lights were created in:
  Add and Subtract first, then Lighten (the per-channel maximum), then Mix (averaged by alpha). Off by default. Official Godot
  applies lights in list order, so a Mix light before an Add light differs from the reverse.
- **fork:** `Light2D.BLEND_MODE_LIGHTEN` (value 3) takes the per-channel maximum of the light and the pixel: a bright torch cannot
  blow a pixel past the light's own color.
- **fork:** `rendering/2d/lighting/directional_lights_use_item_mask = true` makes a `DirectionalLight2D` respect
  `Light2D.range_item_cull_mask` and `CanvasItem.light_mask` like every other light. In official Godot it lights every item.

## 4. Shadows

A light needs `shadow_enabled = true` and `LightOccluder2D` nodes (with an `OccluderPolygon2D`) on the layers its
`shadow_item_cull_mask` names. `Light2D.shadow_color` tints shadowed areas (alpha is how much).

| `shadow_filter` | Cost | Look |
| --- | --- | --- |
| `Light2D.SHADOW_FILTER_NONE` (default) | cheapest | hard edge, good for pixel art |
| `Light2D.SHADOW_FILTER_PCF5` | more | soft, same blur everywhere, `shadow_filter_smooth` softens (streaks if too high) |
| `Light2D.SHADOW_FILTER_PCF13` | most | softer. Use on a few lights |
| `Light2D.SHADOW_FILTER_CONTACT` (**fork**) | about 16 shadow-map reads per lit pixel in a penumbra, fewer in the open or deep inside a shadow | sharp where the shadow starts at the occluder, softer further away |

**Contact hardening.** Penumbra width on each side of the edge is `shadow_source_size * (receiver_distance - occluder_distance) /
occluder_distance`. `shadow_source_size` is the light's radius in pixels; `0` (default) casts hard shadows even with this filter.
`shadow_softness_max` (default 64) caps the penumbra and it is also capped at 4 times the source size. `shadow_filter_smooth` does
nothing for this filter. A `DirectionalLight2D` has no source distance and draws PCF13 instead. A bigger
`rendering/2d/shadow_atlas/size` makes a very soft shadow's edge finer.

**Occluders from code (fork):**

- `Sprite2D.create_light_occluder_from_alpha(epsilon, grow, shrink)` returns `LightOccluder2D` nodes for the opaque pixels of the
  frame the sprite shows, in the sprite's local space. Add them as children of the sprite. It reads the texture's image back, which
  **does not work right away on the web**: build occluders in the editor for textures loaded from the project.
- `TileMapLayer.occlusion_merge = true` unions the occluder polygons of neighboring tiles per physics quadrant into one outline
  (with holes). This removes the dark seams between tiles when `OccluderPolygon2D.cull_mode` is not disabled, and far fewer
  occluders are drawn. `TileMapLayer.get_occluder_count()` shows what it saved. Open polygons are not merged; a seam remains at a
  quadrant border (raise `physics_quadrant_size`); changing a tile rebuilds its whole quadrant. Off by default.

## 5. Emission: things that glow in the dark (fork)

Emission is a color added after all lights, ignoring `CanvasModulate`. A sprite with emission is visible in a black room. It is
faded by the item's alpha. It does not light its neighbors; for that, make the item a GI emitter (section 8).

- **An emission map:** put the sprite's art in a `CanvasTexture` (`diffuse_texture`), then set `CanvasTexture.emission_texture` and
  `CanvasTexture.emission_energy`. Black texels add nothing, so the map can mark only the windows or the screen. One extra texture
  sample, only on items that use it.
- **A shader:** a `canvas_item` shader has a `vec3 EMISSION` output and `EMISSION_TEXTURE`. `EMISSION` starts as the map times its
  energy (or `vec3(0.0)`). In a `VisualShader` it is the **Emission** port.

```glsl
shader_type canvas_item;
uniform vec3 glow_color : source_color = vec3(1.0, 0.6, 0.2);
void fragment() {
	EMISSION = glow_color * smoothstep(0.6, 1.0, texture(TEXTURE, UV).r) * (1.5 + sin(TIME * 2.0));
}
```

- **Glow:** values above `1.0` bloom with `Viewport.use_hdr_2d` on (Forward+ and Mobile) and a `WorldEnvironment` with glow on its
  canvas background mode; `Environment.glow_hdr_threshold` sets how bright a pixel must be. Compatibility has no HDR 2D: emission
  stays within 0 to 1 and glow is not available.

## 6. The lighting environment (fork)

`LightingEnvironment2D` is a `Node`, the 2D counterpart of `WorldEnvironment`. Each viewport uses the **first one in the tree**; a
second has no effect and shows a configuration warning. A `SubViewport` has its own or none. With none, or with its switches off
(the defaults), nothing is drawn, computed, or compiled.

| Effect | Switch | Settings |
| --- | --- | --- |
| Ambient occlusion | `LightingEnvironment2D.ambient_occlusion_enabled` | `ambient_occlusion_radius` (48 px), `_intensity` (0.6), `_power` (1.0) |
| Volumetric beams | `LightingEnvironment2D.volumetric_enabled` | `volumetric_dust_texture`, `_dust_scale` (256), `_dust_speed`, `_dust_strength` (0.5); per light `PointLight2D.volumetric_intensity`, `PointLight2D.volumetric_use_energy` |
| Global illumination | `LightingEnvironment2D.gi_enabled` | `gi_bounce_strength` (1.0), `gi_item_mask` (1); project settings in section 8 |

- **Ambient occlusion** darkens the `CanvasModulate` term near occluders, using the viewport's signed distance field. Only
  occluders with `LightOccluder2D.sdf_collision` (default true) count. Lights are not darkened, they still punch through. **A canvas
  with no `CanvasModulate` has a white ambient term, so turning AO on darkens everything near an occluder:** add a
  `CanvasModulate` first. **Only canvases that hold occluders take it:** the viewport's canvas and each `CanvasLayer` are separate
  canvases, and one with no enabled `LightOccluder2D` (with `sdf_collision`) of its own, such as a HUD layer, is left alone, whatever lies
  behind it. Put the occluders on the same layer as the items they should darken. The SDF is kept rendered while AO is on, at `rendering/2d/sdf/scale` (read only at startup).
- **Volumetric beams** need the environment switch, a light with `volumetric_intensity > 0`, and `shadow_enabled` on the light if
  occluders should cut the beam. The beam is the light's own texture drawn over the scene, so a shaped light gives a shaped beam.
  A beam's brightness is `volumetric_intensity` regardless of `energy`, unless `volumetric_use_energy` is on (then it is also
  multiplied by `energy`, live). The beam is drawn at the light's Z index and tree position. Give `volumetric_dust_texture` a
  seamless `NoiseTexture2D` for drifting haze.
- Ambient occlusion and beams work on every renderer, including Compatibility and the web.

## 7. Compatibility behavior in one table

| Feature | Forward+ | Mobile | Compatibility | Web (WebGPU) | Web (WebGL 2) |
| --- | --- | --- | --- | --- | --- |
| Light shapes, contact shadows, emission, AO, beams | yes | yes | yes | yes | yes |
| Light selection, order independent blend, Lighten | yes | yes | yes | yes | yes |
| Tiled lights | yes | yes | warns once, keeps 15 | yes | warns once, keeps 15 |
| 2D global illumination | yes | yes | yes | yes (desktop browsers) | yes (desktop browsers) |
| HDR 2D and glow | yes | yes | no | yes | no |

On a phone (the `mobile` feature, or `web_android` or `web_ios` in a browser) GI additionally does nothing unless
`rendering/2d/gi/allow_on_mobile` is on.

## 8. 2D global illumination (fork)

Radiance cascades in screen space. The marked items are drawn into a capture, passes trace light between them (compute shaders on Forward+ and Mobile, full-screen fragment passes on Compatibility, with the same result), and every
item whose `light_mask` meets `gi_item_mask` adds the result to its color: `color * arriving light * gi_bounce_strength`. It is
added to direct light, never replaces it.

**Turn it on** with `LightingEnvironment2D.gi_enabled` for one viewport, or `rendering/2d/gi/enabled = true` for every viewport.

**Mark what gives light** on every `CanvasItem` with `gi_mode`. Every item takes the light whatever its mode; the mode only says
what it gives:

| `gi_mode` | Gives | Use for |
| --- | --- | --- |
| `CanvasItem.GI_MODE_NONE` (default) | nothing, blocks nothing | floor, background, the player |
| `CanvasItem.GI_MODE_EMITTER` | light, blocks none | lamps, lava, a screen, a spell |
| `CanvasItem.GI_MODE_OCCLUDER` | blocks by alpha, bounces a little of its color | walls, crates, tiles |
| `CanvasItem.GI_MODE_BOTH` | blocks and emits | a lamp shade, a monitor |

- `CanvasItem.gi_emission_energy` (1.0) scales what an emitter sends, above 1 for a lamp that lights a big area. The scene is HDR.
- `CanvasItem.gi_emit_color` (true): an emitter sends its texture times `modulate`. Turn it off to send only its `EMISSION`.
- **On a `TileMapLayer` set `gi_mode` on the layer itself**; its tiles follow it.
- An item with a normal map takes more light from the side the glow is on. Unshaded items take none.

**Project settings** (all fork-only; none matter until GI is on):

| Setting | Default | Notes |
| --- | --- | --- |
| `rendering/2d/gi/enabled` | `false` | every viewport |
| `rendering/2d/gi/resolution` | `1` (Half) | `0` Full, `1` Half, `2` Quarter, `3` Eighth |
| `rendering/2d/gi/cascades` | `5` | 2 to 6. Each reaches 4 times as far as the one below. Default reaches about 1360 screen pixels at Half |
| `rendering/2d/gi/quality` | `1` (Medium) | `0` Low (12 trace steps), `1` Medium (24), `2` High (24 plus a bilinear fix, about twice the cost, stops leaks through thin walls) |
| `rendering/2d/gi/occluder_bounce` | `0.1` | how much of an occluder's color it sends back. `0` makes pure shadow casters |
| `rendering/2d/gi/allow_on_mobile` | `false` | phones only. Pair with resolution `3` (Eighth) |

**Cost.** A fixed number of GPU passes a frame (one capture, about ten jump flood passes, one pass per cascade). It depends on the
viewport size and these settings, **not** on the number of lights, emitters, or occluders. Five 16-bit float textures of the capture's
size: about 21 MiB at 1080p Half, 5 MiB at Quarter. Turning it off frees them.

| Resolution | GTX 1080, 1280 by 720 | RTX 4080 SUPER, 1080p, native | RTX 4080 SUPER, 1080p, Chrome |
| --- | --- | --- | --- |
| Quarter | 0.23 ms | 0.12 to 0.16 ms (4 cascades) | 0.16 ms (4 cascades) |
| Half (default) | 0.76 ms | 0.35 ms | 0.40 ms |
| Half, High quality | 1.47 ms | 0.65 ms | 0.70 ms |
| Full | 3.79 ms | 1.5 to 1.6 ms (6 cascades) | 1.62 ms (6 cascades) |

Phone (Razr 60, Mali-G615, Chrome WebGPU, 1280 by 720): the engine's passes take 4.7 ms at Eighth, 7.6 ms at Quarter, and 20.9 ms at
Half. That is more than a 60 fps game can spare even at Eighth: treat the opt-in as experimental and measure the target.

**Limits (check before you promise it):**

- **One canvas.** Only the last canvas drawn that has marked items is captured. Items on a `CanvasLayer` drawn after it still take
  light but give none. Keep glowing and blocking items on the main canvas.
- **A light bounces only if `Light2D.gi_contribute` is on** (fork, off by default). Its color, energy, texture, and shadows then
  go into the GI, with no item needed under it, as a source at the middle of its texture (the texture shrunk to a quarter of its
  size, 4 to 32 px from middle to edge); a bigger or brighter light bounces further. It is not limited by `range_item_cull_mask`; a `BLEND_MODE_SUB` light sends nothing and a `DirectionalLight2D` has no effect.
- **Every `LightOccluder2D` blocks GI** (enabled, with an `occluder_light_mask` bit), whether or not any light casts shadows from
  it. `LightOccluder2D.gi_color` (default dark gray) is its surface: alpha is how much it blocks, `occluder_bounce` of the color
  comes back. Alpha `0` leaves it out of GI. `OccluderPolygon2D.cull_mode` does not apply to GI. Open polygons block as a band
  two GI pixels wide.
- Items that clip children (`clip_children` or a clipping parent), sit in a `CanvasGroup`, or read the screen texture give and block
  nothing, but still take light.
- Light stops past the last cascade and comes only from what is on screen: an emitter off screen lights nothing.
- A wall must be thicker than one GI pixel (two screen pixels at Half, four at Quarter) or light leaks through. Thicken it, raise
  the resolution, or use quality High.
- Nothing happens? In order: is GI enabled; does the item's `light_mask` share a bit with `gi_item_mask`; is the item unshaded; on a
  phone is `allow_on_mobile` on; on Compatibility, does the device have float color buffers (a warning says so).

## 9. Seeing what happened

- `RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_CANVAS_LIGHTS_DROPPED_IN_FRAME)` is the number of lights
  dropped last frame (zero in a scene within limits). The debugger monitor **Raster > Canvas Lights Dropped** shows it over time.
  With tiled lights on it counts lights a tile could not hold (64 or more overlapping in one tile).
- The first drop also prints one warning naming the item's position and size and how many lights reached it. On the web that is a
  `console.warn`.
- `RenderingServer.canvas_item_set_gi_mode()` is what `CanvasItem.gi_mode` calls. Use the node property in game code.

## 10. Traps

- **AO without a `CanvasModulate` makes the scene darker, not richer.** The ambient term is white until you add one.
- **A light that does nothing:** `shape` is `SHAPE_TEXTURE` and `texture` is empty. Or `enabled` is off, or the item's `light_mask`
  shares no bit with the light's `range_item_cull_mask`, or the item is `CanvasItemMaterial.LIGHT_MODE_UNSHADED`.
- **A `DirectionalLight2D` ignores masks** unless `rendering/2d/lighting/directional_lights_use_item_mask` is on.
- **Shadows need occluders on matching layers:** `LightOccluder2D.occluder_light_mask` must share a bit with the light's
  `shadow_item_cull_mask`.
- **`shadow_source_size = 0` is hard.** `SHADOW_FILTER_CONTACT` with the default source size looks like no filter.
- **Pixel-art lighting is at viewport resolution, not texel resolution.** `Nearest` filtering does not make lights blocky. Snap
  `LIGHT_VERTEX` and `SHADOW_VERTEX` in a canvas item shader.
- **`gi_mode` on a `TileMapLayer` child tile does nothing**; set it on the layer.
- **A tween on `energy` does not move a beam** unless `volumetric_use_energy` is on.
- **Several `LightingEnvironment2D` nodes in one viewport:** only the first counts. Tweaking the second is a silent no-op.
- **`rendering/2d/sdf/scale` is read once, at startup.** Changing it at run time does nothing.

## 11. Testing a lighting change

- A look needs a window: `xvfb-run -a -s "-screen 0 1920x1080x24" godot --path <project> -s <script>`, then
  `await get_viewport().get_texture().get_image_awaitable()` and `save_png`. A `--headless` run draws nothing.
- Compare renderers with `--rendering-method forward_plus`, `mobile`, and `gl_compatibility`. The repo's tier does this:
  `webgpu_tests/lighting_2d/run_native.sh bin/godot.linuxbsd.editor.x86_64`, and on the web `webgpu_tests/lighting_2d/run_web.sh`.
- Timing goes through the build queue (`pb proc media-bench`), never by hand.

## 12. API index and defaults

Classes: `PointLight2D`, `Light2D`, `DirectionalLight2D`, `LightOccluder2D`, `OccluderPolygon2D`, `LightingEnvironment2D`,
`CanvasModulate`, `CanvasTexture`, `CanvasItem`, `TileMapLayer`, `Sprite2D`, `RenderingServer`, `ProjectSettings`.

The defaults below are read from a fresh instance and compared by the checker.

```defaults
PointLight2D.shape = 0
PointLight2D.radius = 128.0
PointLight2D.inner_radius = 0.0
PointLight2D.falloff_distance = 32.0
PointLight2D.texture_size = 1
PointLight2D.cone_angle = 60.0
PointLight2D.cone_inner_angle = 30.0
PointLight2D.size = Vector2(160, 96)
PointLight2D.length = 256.0
PointLight2D.width = 32.0
PointLight2D.volumetric_intensity = 0.0
PointLight2D.volumetric_use_energy = false
Light2D.shadow_filter = 0
Light2D.shadow_source_size = 0.0
Light2D.shadow_softness_max = 64.0
Light2D.energy = 1.0
LightingEnvironment2D.ambient_occlusion_enabled = false
LightingEnvironment2D.ambient_occlusion_radius = 48.0
LightingEnvironment2D.ambient_occlusion_intensity = 0.6
LightingEnvironment2D.ambient_occlusion_power = 1.0
LightingEnvironment2D.volumetric_enabled = false
LightingEnvironment2D.volumetric_dust_strength = 0.5
LightingEnvironment2D.gi_enabled = false
LightingEnvironment2D.gi_bounce_strength = 1.0
LightingEnvironment2D.gi_item_mask = 1
Light2D.gi_contribute = false
LightOccluder2D.gi_color = Color(0.25, 0.25, 0.25, 1)
CanvasItem.gi_mode = 0
CanvasItem.gi_emission_energy = 1.0
CanvasItem.gi_emit_color = true
CanvasTexture.emission_energy = 1.0
TileMapLayer.occlusion_merge = false
rendering/2d/gi/enabled = false
rendering/2d/gi/resolution = 1
rendering/2d/gi/cascades = 5
rendering/2d/gi/quality = 1
rendering/2d/gi/occluder_bounce = 0.1
rendering/2d/gi/allow_on_mobile = false
rendering/2d/lighting/tiled_lights = false
rendering/2d/lighting/light_selection = 0
rendering/2d/lighting/order_independent_blend = false
rendering/2d/lighting/directional_lights_use_item_mask = false
```

## 13. Where to read more

- Docs site: `tutorials/2d/2d_lights_and_shadows.rst` (lights, shapes, tiled lights, environment, emission, shadows) and
  `tutorials/2d/2d_global_illumination.rst` (when to use GI, cost by resolution, platforms, limits).
- Design and rationale: `webgpu_site/LIGHTING_2D_DESIGN.md`. Status and measurements: `webgpu_notes/TASKS.md` §2.93 and §4.152 and
  §4.155 (shapes and occluders).
- Class reference: `doc/classes/PointLight2D.xml`, `Light2D.xml`, `LightingEnvironment2D.xml`, `CanvasItem.xml`, `CanvasTexture.xml`.
- Why it was added and what it costs: https://github.com/Shane-Gadsby/godotwebgpu/wiki/2D-Lighting.
