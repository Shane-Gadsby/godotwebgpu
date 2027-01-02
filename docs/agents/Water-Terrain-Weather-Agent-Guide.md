# Water, terrain, weather, and sky: agent guide

For coding agents building outdoor 3D scenes with this fork: `WaterSurface3D` and the things that float and swim in it
(`Buoyancy3D`, `ShipPropulsion3D`, `Swimmer3D`, `SandMaterial3D`), `HeightmapTerrain3D`, `Weather3D`, the physical atmosphere
(`AtmospherePreset`, `AtmosphereTimeOfDay`), the `.cube` LUT importer, and `Spotlight` (a tutorial helper, in section 8). None of it
exists in official Godot. It is complete enough to work from without the human docs.

- **Last checked against:** commit `283b19100ab` (`webgpu-4.8`, 2026-12-22).
- **Checked by:** `docs/agents/tests/check_rendering_guides.sh`: the `gdscript check` blocks run, every class member and project
  setting in backticks exists, and the defaults in section 10 match the engine.
- **When sources disagree**, trust: the engine, `modules/water/doc_classes`, `modules/terrain/doc_classes`,
  `modules/weather/doc_classes`, `doc/classes/Atmosphere*.xml`, then this guide, then the docs site.
- Human docs (docs site `tutorials/3d/outdoor_environments/`): https://shane-gadsby.github.io/estragon-docs/tutorials/3d/outdoor_environments/water.html,
  `floating_and_swimming.html`, `heightmap_terrain.html`, `weather_and_wet_surfaces.html`, `atmosphere.html`, `volumetric_clouds.html`;
  `tutorials/ui/spotlight.html`; `tutorials/3d/color_grading.html`. Tests: `webgpu_tests/atmosphere_phase2/`,
  `webgpu_tests/atmosphere_web/`, `webgpu_tests/clouds/`, `webgpu_tests/clouds_web/`, `webgpu_tests/buoyancy/`,
  `modules/terrain/tests/`, `webgpu_tests/CATALOGUE.md`.

## 1. The rules

1. **Water, atmosphere, clouds, and wet surfaces are Forward+ only.** On Mobile and Compatibility the atmosphere, clouds, and wet
   surfaces do nothing (the environment's own sky and fog are used) and `WaterSurface3D` draws a flat, simply shaded plane. All of
   them work in a **WebGPU web export** (Forward+), and on a software adapter (which runs Mobile) they do not: see
   `Web-Export-Agent-Guide.md`. Ask first with `RenderingServer.is_water_supported()`, `is_atmosphere_supported()`,
   `is_weather_supported()`, `is_volumetric_clouds_supported()`, and `is_terrain_supported()` before you offer an option.
2. **Quality is a project-wide setting, not a node property.** `RenderingServer.water_set_quality()`,
   `terrain_set_quality()`, `environment_set_atmosphere_quality()`, `weather_set_quality()`. Changing water quality rebuilds the
   ocean and shows the flat plane for a few frames: set it from a menu, never every frame.
3. **Height queries never wait for the GPU.** `WaterSurface3D.get_height_at()` and `get_heights_at()` are computed on the CPU, match
   the drawn waves to within a few percent of the wave height, and work even while the flat fallback plane is drawn. Use them for
   gameplay; never read the GPU displacement texture back (it returns nothing on the web).
4. **Keep floating things out of the water's ground capture.** With `shore_waves` above 0 the sea photographs the scene's opaque
   geometry from above to find the floor. A boat in that photo reads as a shoal: the waves flatten around it and a shore wave rises
   beside it. Put the boat's visuals on a render layer that is **not** in `WaterSurface3D.shore_capture_mask` (and keep the layer on
   for the camera), or set `shore_waves = 0`.
5. **Only one of each per viewport matters.** The terrain follows the camera of its viewport. The weather draws in the viewport's
   camera (or `Weather3D.camera`). The environment has one atmosphere. Each `WaterSurface3D` runs its own simulation: several seas
   cost several simulations.
6. **Do not name your own script class or autoload `AtmospherePreset`, `AtmosphereTimeOfDay`, or `Spotlight`.** Yours wins in scripts
   with a warning and hides the engine class; the engine's stays reachable through `ClassDB.instantiate()`.
7. **Weather3D, WaterSurface3D, and the terrain collision body do nothing in the editor.** Run the scene to see them.

## 2. A complete outdoor scene to copy

A sea with a floating crate, a terrain from a generated heightmap, a storm that you blend in, and a physical sky with a sun and a
moon placed from a date and a place. It is built from code so it can be pasted into a `Node3D` scene.

```gdscript check
extends Node3D


func _ready() -> void:
	# The sun and the moon: two directional lights, aimed by AtmosphereTimeOfDay.
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	add_child(sun)
	var moon := DirectionalLight3D.new()
	add_child(moon)

	# The sky: the atmosphere replaces a Sky resource. Forward+ only.
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.atmosphere_enabled = true
	env.atmosphere_moon_enabled = true
	env.atmosphere_stars_intensity = 1.0
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)

	var clock := AtmosphereTimeOfDay.new()
	add_child(clock)
	clock.sun_path = clock.get_path_to(sun)
	clock.moon_path = clock.get_path_to(moon)
	clock.environment = env  # the stars turn with the sidereal time
	clock.latitude = 52.0
	clock.longitude = 0.0
	clock.hour = 18.5
	clock.day_length = 0.0  # 0 leaves the clock still; set seconds per day and playing = true to run it

	# The sea: sea_state is a starting point, the wave properties tune it. Any wave property you change after makes it CUSTOM.
	var sea := WaterSurface3D.new()
	sea.name = "Sea"
	sea.sea_state = WaterSurface3D.SEA_STATE_CHOPPY
	sea.wind_speed = 12.0
	sea.refraction_strength = 0.05  # how far waves bend what lies under the surface
	add_child(sea)

	# A crate that floats on it. Buoyancy3D is a child of the RigidBody3D.
	var crate := RigidBody3D.new()
	crate.mass = 200.0
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(1.6, 1.0, 1.6)
	shape.shape = box
	crate.add_child(shape)
	var buoyancy := Buoyancy3D.new()
	buoyancy.mode = Buoyancy3D.MODE_VOLUME  # cheap: sample points through the volume. MODE_HULL needs a closed low-poly hull_mesh
	buoyancy.volume_size = Vector3(1.6, 1.0, 1.6)
	crate.add_child(buoyancy)
	crate.position = Vector3(0, 2, 0)
	add_child(crate)

	# Terrain from a heightmap image. Use a float image for fine steps: an 8-bit image gives 256 terraces.
	var img := Image.create(129, 129, false, Image.FORMAT_RF)
	for y in 129:
		for x in 129:
			img.set_pixel(x, y, Color(0.5 + 0.5 * sin(x * 0.08) * cos(y * 0.08), 0, 0))
	var terrain := HeightmapTerrain3D.new()
	terrain.heightmap = ImageTexture.create_from_image(img)
	terrain.height_scale = 12.0  # meters per unit of the red channel (1.0 if the image already holds meters)
	terrain.texel_size = 2.0
	terrain.position = Vector3(400, -4, 0)
	var grass := TerrainLayer.new()  # layer 0 is the base and takes whatever the others leave
	var rock := TerrainLayer.new()
	rock.rule_enabled = true
	rock.rule_min_slope = 30.0
	terrain.layers = [grass, rock]
	add_child(terrain)

	# Weather: a preset is just numbers; transition_to blends from the current one over seconds.
	var weather := Weather3D.new()
	weather.name = "Weather"
	weather.preset = WeatherPreset.new()  # dry
	add_child(weather)
	var storm := WeatherPreset.new()
	storm.rain_intensity = 1.0
	storm.wetness = 1.0
	storm.puddles = 0.8
	storm.wind = Vector3(7, 0, -3)
	storm.lens_drops = 0.7
	weather.transition_to(storm, 30.0)


func check() -> String:
	var sea: WaterSurface3D = get_node("Sea")
	# The height query works even when the GPU ocean is not drawn (the headless renderer cannot, so this is the flat plane).
	var h := sea.get_height_at(Vector3(10, 0, 10))
	if is_nan(h):
		return "get_height_at returned NaN"
	if sea.sea_state != WaterSurface3D.SEA_STATE_CUSTOM:
		return "changing wind_speed should have made the sea state CUSTOM, got %d" % sea.sea_state
	var weather: Weather3D = get_node("Weather")
	if not weather.is_transitioning():
		return "the transition should be running"
	return ""
```

Remove the `check` marker and the `check()` function when you copy the block.

## 3. Water

`WaterSurface3D` is a sea that fills the horizon around the camera at the node's height (only its height is used: rotation, scale,
and sideways movement are ignored, and the waves are in world space). On Forward+ it simulates a wave spectrum on the GPU (an FFT
ocean in cascades from swell to ripples), tints by depth, refracts and reflects, foams on crests and shores, and draws the sun's
glitter as an anisotropic Gaussian that is stable under TAA.

**Look, in the order you will need it:**

| Property | Default | What it does |
| --- | --- | --- |
| `WaterSurface3D.sea_state` | `1` CHOPPY | `SEA_STATE_CALM`, `_CHOPPY`, `_STORM` set `wind_speed`, `fetch`, `swell`, `choppiness`, `foam_amount`; changing any of those makes it `SEA_STATE_CUSTOM` |
| `wind_speed` | `10.0` | m/s at 10 m. About 3 is a breeze, 10 fresh, 20 or more a gale |
| `wind_direction`, `swell_direction` | `0.0`, `40.0` | degrees in the horizontal plane (0 is towards +x, 90 towards +z) |
| `fetch`, `swell`, `choppiness`, `wave_height` | `100.0`, `0.3`, `1.0`, `1.0` | open water in km, how much of the sea is long swell, crest sharpness, a multiplier on every wave |
| `time_scale`, `wave_time` | `1.0`, advancing | speed of the waves; `wave_time` can be set to put the sea in a known state (repeats after 512 s) |
| `random_seed` | `0` | which sea you get. Same seed, same waves on every device and quality |
| `shallow_color`, `deep_color`, `scatter_rate`, `absorption` | see class | color by depth; red is absorbed first |
| `refraction_strength` | `0.05` | how far waves bend what lies under the surface. Undisturbed water shows the floor as it is whichever way the camera is pitched; the bend fades towards the screen edges |
| `reflection_strength` | `1.0` | screen-space reflection of the surface. `0` leaves the sky and probes |
| `crest_scattering`, `crest_color` | `1.0`, turquoise | light through thin crests with the sun behind |
| `glitter_strength`, `slope_filtering`, `ambient_glow`, `normal_strength` | `0.6`, `1.0`, `0.12`, `1.0` | the sun's highlight, kept roughness, hue under any light, small-wave slope |
| `foam_amount`, `foam_color`, `foam_persistence` | `1.0`, white, `1.5` s | crest foam |
| `caustics`, `caustics_strength`, `caustics_scale`, `caustics_speed` | `1.0`, `0.8`, `0.4`, `1.0` | sun caustics on what lies under the water. Needs a directional light (`sun_path`, else the first visible one) |
| `shore_waves`, `shore_foam`, `shore_wave_height`, `shore_wave_period` | `1.0`, `1.0`, `1.0`, `7.0` | waves that rise and break on a beach. `0` turns the shore (and its ground capture) off. Only near a coast; Low quality has no shore |
| `underwater_effect`, `underwater_visibility` | `true`, `1.0` | fog, absorption, and a split waterline when the camera is under. Also `rendering/water/underwater_effect` |
| `receive_fog` | `true` | turn off if the environment's fog washes the far sea out |
| `view_distance` | `12000.0` | keep beyond the fog or the camera far plane |

**Quality** (project-wide; `rendering/water/quality`, default `1` Medium; `RenderingServer.WATER_QUALITY_LOW` to `_ULTRA`):

| Quality | Draws |
| --- | --- |
| Low | two cascades of 128 by 128, a coarse mesh, a short reflection search, no caustics from above, no shore |
| Medium (default) | three cascades of 256 by 256 |
| High | four cascades of 256 by 256 |
| Ultra | four cascades of 512 by 512, densest mesh, longest reflection search |

Switching it off for a whole project: `rendering/water/enabled = false` or `RenderingServer.water_set_enabled(false)`: a flat plane,
no wave cost, queries still work. `RenderingServer.is_water_supported()` is `false` on Mobile and Compatibility.

**Queries** (CPU, always available): `get_height_at(world_pos)`, `get_heights_at(PackedVector3Array)` (cheaper than a loop),
`get_normal_at()`, `get_surface_position_at()`, `is_underwater(pos)`, `is_camera_underwater()`, `get_camera_depth()`,
`get_water_level()`, `get_query_accuracy()`. A query costs about 20 microseconds a point. `is_simulation_active()` tells whether the
GPU ocean or the flat plane is drawn. The `camera_submerged_changed` signal is for sound and post effects.

**Costs and limits.** Creating the sea compiles pipelines on first use: a few hundred ms on the first frames. The simulation needs
compute shaders, 16 KiB of workgroup memory and 256 invocations per workgroup at Ultra; every WebGPU adapter has that, but a web
export that fell back to Forward Mobile (a software adapter) draws the flat plane. Wakes, spray, and bow waves are not part of it:
the simulation is read-only to the scene. On the web the waves bend the seabed about ten times less than natively in one measured
scene (`webgpu_notes/TASKS.md` §4.172, open); judge refraction on a real GPU in Chrome, not by the native look.

### Floating, steering, and swimming

| Node | Put it | Does |
| --- | --- | --- |
| `Buoyancy3D` | child of a `RigidBody3D` | floats it. `MODE_VOLUME` (default): a grid of sample points, a few microseconds, for debris, barrels, crates. `MODE_HULL`: cuts a closed low-poly `hull_mesh` (50 to 300 triangles) at the waterline, adds pressure, friction, bow pressure, stern suction, and slams: a real boat |
| `ShipPropulsion3D` | at the propeller, a child of the floating body | `throttle` -1..1 and `rudder` -1..1 drive thrust and a rudder, as forces. Pair it with `Buoyancy3D` |
| `Swimmer3D` | under a `CharacterBody3D`, origin at the feet | `get_state()` is `STATE_DRY`, `STATE_WADING`, `STATE_SWIMMING`, `STATE_SUBMERGED`; `compute_swim_velocity()` does a swim step; `state_changed` is where splash sounds go |
| `SandMaterial3D` | material on a beach mesh | wet and dry sand from the sea's swash map; `wetness_override` wets it by hand |

- The body's `mass` and shape are its own: give a body a density by giving it a mass. `Buoyancy3D.get_total_volume()` divided into the mass
  gives the density; a body floats when it is under `fluid_density` (1025 for sea water).
- A hull mesh may be wound either way; fewer triangles are cheaper and a smooth hull needs no more. `rebuild()` rebuilds on demand.
- It only uses generic force calls, so it behaves the same on Box3D, Jolt, and GodotPhysics3D.
- A body that sleeps while floating stops reacting to waves: leave `keep_awake` on.
- `Buoyancy3D.get_submerged_fraction()`, `is_in_water()`, and `get_update_time_usec()` are the debugging handles.
- `ShipPropulsion3D`: positive `rudder` turns to starboard; thrust is zero when the propeller is out of the water.

## 4. Terrain

`HeightmapTerrain3D` draws a heightmap as a geometry clipmap (nested rings, each twice as coarse as the one inside it, no cracks,
no popping), blends up to eight `TerrainLayer`s, and makes a `StaticBody3D` with a `HeightMapShape3D` for collision **when the game
runs** (not in the editor). The heightmap is centered on the node; only the node's position is used.

- `heightmap`: red channel is the height. At least 2 by 2, at most 64 million texels. **Use a float image (`Image.FORMAT_RF`, an
  OpenEXR file) for fine steps**: 8-bit gives 256 terraces. `height_scale` (100.0) multiplies the red channel into meters (use 1 for
  an image that already holds meters); `texel_size` (1.0) is meters per texel.
- The whole heightmap lives in video memory (about 14 bytes a texel plus the splat maps) and main memory (4 bytes a texel). **There
  are no chunks and no streaming**, so this is not yet a terrain to sculpt at run time. After changing the pixels in place call
  `regenerate()`.
- **Layers**: `layers` (up to `HeightmapTerrain3D.MAX_LAYERS` = 8). Layer 0 is the base. Layers 1 to 7 take their share by rules
  (`rule_enabled`, `rule_min_height`, `rule_max_height`, `rule_min_slope`, `rule_max_slope` with falloffs and noise) when
  `use_layer_rules` is on and no splat map is assigned. Or paint weights: `splat_map_a` (layers 0 to 3, RGBA) and `splat_map_b`
  (4 to 7); a splat map overrides the rules. The normal map is OpenGL convention (green up). Missing textures become white, a flat
  normal, and a neutral height. `height_blend` (0.25) is how far apart two layers may be and still show through each other.
- **Asking it**: `get_height_at(world_pos)` (same triangles as the mesh at full detail), `get_normal_at()`, `get_height_range()`,
  `get_terrain_size()`, `is_position_inside()`, `get_collision_body()`, `get_clipmap_info()`.
- **Collision**: `collision_enabled` (true), `collision_downsample` (1 matches the mesh; 2 or 4 saves memory and physics time),
  `collision_layer`, `collision_mask`.
- **Quality** (project-wide, `rendering/terrain/quality`, default 1 Medium; `RenderingServer.TERRAIN_QUALITY_HIGH` and so on): clipmap
  block 16, 32, 48, 64 cells; layers a pixel blends 2, 4, 4, 8; High adds side mapping so cliffs do not stretch; Ultra adds a rotated
  second lookup that hides tiling. On a high-end GPU at 1080p over an 8 km terrain it took 0.25 ms (Low) to about 0.5 ms (Ultra),
  nearly all pixel work.
- **Limits**: no foliage (use multimeshes), no decals or roads except by painting the splat maps, no brushes or sculpt tool, no
  chunk streaming or per-chunk occlusion. Tested on Forward+; every renderer can draw it (it is an ordinary spatial shader with
  vertex texture fetch), but only the dummy renderer reports `is_terrain_supported()` as false.
- It works on the web; the whole heightmap is in the download, so size matters (a 4097 by 4097 float image is about 67 MB uncompressed).

## 5. Weather and wet surfaces

`Weather3D` puts rain, wind, lens drops, and wet surfaces into a scene. Give it a `WeatherPreset` (a resource of numbers: `rain_intensity`
0..1, `rain_brightness`, `wetness` 0..1, `puddles` 0..1, `wind` in m/s, `lens_drops` 0..1) or blend with
`transition_to(preset, seconds)` (eased; `is_transitioning()`, `get_transition_progress()`, signal `transition_finished`). Read state back
with `get_rain_intensity()`, `get_wetness()`, `get_puddles()`, `get_wind()`, `get_lens_drops()`.

- **Rain** is one draw of streak quads placed by the GPU as a function of the drop index, the time and the camera, so the rain volume
  follows the camera and a camera at 250 m/s has no gap and no popping. It works on any renderer. `rain_quality`
  (`Weather3D.RAIN_QUALITY_LOW`, `_MEDIUM`, `_HIGH`: about 0.25, 0.6, 1.2 drops per cubic meter), `rain_volume_size`, `rain_fall_speed`.
- **Wet surfaces** (Forward+ only; on the web only if the project uses the weather): every lit material darkens and smooths with no
  per-material edits, flat ground gets puddles that reflect, and rain ripples puddles. The ground wets over `wetting_time` (90 s) and
  dries over `drying_time` (600 s). To start a race already wet: `set_surface_state(wetness, puddles)`.
- **Quality** of the wet term: `Weather3D.surface_quality` is `0` damp only, `1` Medium adds puddles (the default), `2` High adds
  puddle ripples and the authored `puddle_mask`. The project default is `rendering/environment/weather/quality` (1). Wetness itself
  costs 0.005 to 0.023 ms on a high-end GPU; the cost to watch is that smoother surfaces give SSR more pixels to trace.
  `rendering/environment/weather/enabled = false` turns wet surfaces off for the project (read at startup).
- **Indoors: add a `WeatherExclusion3D` per room, porch, or tunnel.** It is a box (`size`, turned and scaled with the node).
  In it no rain is drawn (a streak that would cross it is dropped, so none pokes through a wall), surfaces stay dry and no
  drops land on a lens inside. Make it reach the middle of the walls, so inner faces are dry and outer faces wet, and a
  little below the floor. `edge_fade` (metres) softens the dry edge outside the box. At most 32 boxes a world, the nearest
  to the camera. Nothing is detected for you: a roof without a box lets rain through. The box has no editor gizmo.
  Tell the game code with `has_point(position)` (rain sound, for example).
- **Opt a surface out** with `BaseMaterial3D.disable_wetness` (a shader's `render_mode no_wetness;`), or a whole set of
  meshes with `Weather3D.dry_layers` (render layers).
- **Your own shaders** can read the global shader parameters `weather_wind`, `weather_rain`, and `weather_wetness`.
- **Vehicle spray**: add a `VehicleSpray3D` (a `GPUParticles3D`) to each wheel; it emits by speed (`speed_threshold` 8 m/s, `full_speed`
  60 m/s) and by how wet the ground is. Call `set_vehicle_velocity()` when a physics engine moves the vehicle without moving the node.
- **Limits**: skinned and translucent materials get no special wet look; no splashes where rain lands on dry ground; rain is not
  blocked by roofs and bridges unless they have a `WeatherExclusion3D`. Rain and drops draw only in the camera of the node's viewport.

## 6. Atmosphere, time of day and clouds

- **Atmosphere** is on the `Environment`: `atmosphere_enabled`, with `background_mode = Environment.BG_SKY` and a
  `DirectionalLight3D` as the sun (a light whose sky mode is Light Only does not count; without a sun the sky is black). One
  physical model gives the sky, the sunlight color, and the distance haze together. Forward+ only; orthogonal and XR cameras use the
  environment's own sky. One sun and one moon.
- **Overcast and storms use the same sky.** `Environment.atmosphere_overcast` (0 to 1) turns the clear sky into a grey
  dome, brighter overhead, that the clouds, the sky's ambient light, and the haze take too. It is lit by the day, not by the
  sun's energy: with the sun at energy 0 it is still grey and lit, and it goes dark at night.
  `atmosphere_overcast_brightness` is about 1 for a bright cloudy day and 0.3 for a heavy storm. From fair to storm, move
  `volumetric_clouds_coverage` to 1, `atmosphere_overcast` to 1, the brightness down, and the sun's `light_energy` to 0
  together. Do not hide the sun light or set its sky mode to Light Only: its height is the time of day.
- **`AtmospherePreset`** (a resource) holds what makes a planet's sky: radius, scattering colors, aerosols, ozone. Built in:
  `AtmospherePreset.PRESET_EARTH`, `PRESET_MARS_DUST`, `PRESET_ALIEN_GREEN`; `load_preset(preset)` fills it, then tweak; assign it
  to `Environment.atmosphere_preset` or copy it into one environment with `apply_to(environment)`.
- **`AtmosphereTimeOfDay`** (a `Node`) places the sun and the moon from `latitude`, `longitude`, a date (`year`, `month`, `day`),
  a local `hour` and `utc_offset`, aims the two lights named by `sun_path` and `moon_path`, scales the moon's light by its lit
  fraction, and turns the star sphere of `environment`. `day_length` seconds per day with `playing = true` runs the clock in the
  game (not in the editor); `time_scale` multiplies it. `north_angle` (radians) turns the world; at 0 north is -Z and east +X.
  `AtmosphereTimeOfDay.calculate(...)` gives the sky for any place and moment without a node (`sun_direction`, `sun_elevation`,
  `moon_phase`, `moon_illumination`, ...).
- **Quality** is project-wide, `rendering/environment/atmosphere/quality` (default 1 Medium), or
  `RenderingServer.environment_set_atmosphere_quality()` at run time. Cost is low: 0.02 to 0.08 ms a frame on a high-end GPU, Low to
  Ultra; nothing recomputes when nothing moves.
- **Volumetric clouds** are `Environment.volumetric_clouds_enabled` with `volumetric_clouds_coverage`, `_density`, `_altitude`,
  `_thickness`, and the rest; quality `rendering/environment/volumetric_clouds/quality` (default 2). Forward+ only. See the docs
  site page `volumetric_clouds.html` and `Environment.xml`.
- **On the web** the sky, sun, moon, and stars always work. The distance haze, light shafts, and the moon's volume need two more
  textures in the scene shader, which the export adds only if its scan finds `atmosphere_enabled` or
  `RenderingServer.environment_set_atmosphere()` in the project. Switch the atmosphere on from a string-built name and you get a sky
  with no haze: add Aerial Perspective to `rendering/webgpu/scene_feature_textures` by hand.
- **The far sea turns white or gray** when fog color washes it out: turn `WaterSurface3D.receive_fog` off.

## 7. Color grading lookup tables (`.cube`)

`ResourceImporterCubeLUT` (importer name `cube_lut`) imports Adobe or Resolve `.cube` LUT files (3D tables, 1D tables, and a 1D
shaper followed by a 3D table, with `DOMAIN_MIN` and `DOMAIN_MAX`, and Resolve's `LUT_1D_INPUT_RANGE` and `LUT_3D_INPUT_RANGE`) as a
`CompressedTexture3D` (`.ctex3d`). It has no import options. The texture stores uncompressed half floats, so outputs outside 0 to 1
are kept; a table over a domain other than 0 to 1 is resampled on a 3D grid (at least 33 entries a side, 65 for a 1D table) and
inputs outside the domain are clamped.

Use the result in either of two places:

- `CameraAttributes.lut_texture` with `CameraAttributes.lut_enabled = true`. This is the camera's LUT, applied **before** the
  environment's adjustments. `CameraAttributes.lut_strength` blends it; `CameraAttributes.lut_input` says what the LUT expects:
  `LUT_INPUT_DISPLAY` for creative LUTs made for sRGB images, or a camera log encoding for a manufacturer's "log to Rec.709" LUT
  (then the environment's tonemapper is not used and you must set exposure so middle gray lands where the camera expects).
- `Environment.adjustment_color_correction`, the environment's own LUT, applied after.

On Compatibility, enabling a camera LUT enables the post-processing pass. The LUT is not applied in debug draw modes or in
reflection probes.

## 8. Spotlight: pointing things out to new players

`Spotlight` is a UI help helper, not a light. It darkens the screen except for one target and explains it. The target is an
`HtmlElement`, a `CanvasItem`, or a `Node3D`; the hole follows it. `Spotlight.start(steps, options)` returns a `Spotlight`; its
`finished` signal passes `false` when skipped.

```gdscript
# Each step: target, text, until (a Signal or a Callable returning true; without it the bubble has a Next button), drag_to,
# shape ("rect" or "circle"), margin (8 px), block. Options: id (show once per player), skip (false removes the Skip button),
# color, theme, next_text, skip_text.
await Spotlight.start([
	{ "target": $Page.get_element_by_id("apple"), "text": "Drag the apple to the customer.", "drag_to": $Customer, "until": $Customer.served },
	{ "target": $Page.get_element_by_id("money"), "text": "This is what you have earned." },
], { "id": "first_day" }).finished
```

With an `id`, help the player has seen is not shown again (and `finished` still emits, so the code after `await` is the same). Show
it again with `Spotlight.forget(id)`; ask with `Spotlight.was_seen(id)`. The keyboard, gamepads and screen readers work in it, and
`ui_cancel` skips it. Other methods: `next()`, `skip()`, `is_running()`, `get_step()`, `get_step_count()`.

## 9. Traps

- **`Weather3D.surface_quality` has no "use the project setting" value.** The class reference and the docs site page both say `-1`
  uses `rendering/environment/weather/quality` and call it the default. The setter clamps to 0..2, so `-1` becomes Low, and the real
  default is 1 (Medium). Set an explicit 0, 1, or 2.
- **A wave property changed after `sea_state` flips it to `SEA_STATE_CUSTOM`.** Set the state first, then tune.
- **Water that looks dead and flat** is the fallback plane: Mobile, Compatibility, a software adapter, the project setting off, or
  the first frames while pipelines compile. Check `is_simulation_active()`.
- **A boat with a bump of calm water beside it** is in the ground capture. See rule 4.
- **`get_height_at()` is not the GPU surface to the centimeter**: 0.05 m on a one-meter sea and 0.14 m on a four-meter storm.
  Floating logic is fine; do not snap a camera to it.
- **A sea whose pattern repeats** when seen from high up: `tile_size` (400 m) is the distance the longest cascade repeats over. A short one shows; a longer one allows longer waves.
- **Terrain 256 terraces**: an 8-bit heightmap. Use `Image.FORMAT_RF`.
- **Terrain collision absent in the editor and before the first frame.** `get_collision_body()` is `null` then.
- **Rain drawn in the editor**: it is not; it only draws in a running game.
- **Atmosphere black sky**: no sun, or Background Mode is not Sky, or the renderer is not Forward+.
- **A web build with a sky but no haze or dry rainy ground** means `rendering/webgpu/scene_feature_textures` missed the feature
  (see section 6), or a software adapter ran Mobile.
- **Timing:** quality settings for water, terrain, atmosphere, and weather are one project-wide value each. Offer them in a graphics
  menu and apply with the `RenderingServer` setters.

## 10. API index and defaults

Classes: `WaterSurface3D`, `Buoyancy3D`, `ShipPropulsion3D`, `Swimmer3D`, `SandMaterial3D`, `HeightmapTerrain3D`, `TerrainLayer`,
`Weather3D`, `WeatherPreset`, `WeatherExclusion3D`, `VehicleSpray3D`, `AtmospherePreset`, `AtmosphereTimeOfDay`, `Spotlight`, `ResourceImporterCubeLUT`,
`Environment`, `CameraAttributes`, `RenderingServer`.

```defaults
WaterSurface3D.sea_state = 1
WaterSurface3D.wind_speed = 10.0
WaterSurface3D.fetch = 100.0
WaterSurface3D.swell = 0.3
WaterSurface3D.choppiness = 1.0
WaterSurface3D.refraction_strength = 0.05
WaterSurface3D.reflection_strength = 1.0
WaterSurface3D.caustics = 1.0
WaterSurface3D.shore_waves = 1.0
WaterSurface3D.tile_size = 400.0
WaterSurface3D.view_distance = 12000.0
WaterSurface3D.receive_fog = true
WaterSurface3D.underwater_effect = true
Buoyancy3D.mode = 1
Buoyancy3D.fluid_density = 1025.0
Buoyancy3D.keep_awake = true
Swimmer3D.swim_speed = 3.0
Swimmer3D.float_height = 1.35
ShipPropulsion3D.max_thrust = 20000.0
HeightmapTerrain3D.height_scale = 100.0
HeightmapTerrain3D.texel_size = 1.0
HeightmapTerrain3D.collision_enabled = true
HeightmapTerrain3D.collision_downsample = 1
HeightmapTerrain3D.use_layer_rules = true
HeightmapTerrain3D.height_blend = 0.25
TerrainLayer.tile_size = 4.0
TerrainLayer.rule_enabled = false
Weather3D.surface_quality = 1
Weather3D.rain_quality = 1
Weather3D.wetting_time = 90.0
Weather3D.drying_time = 600.0
WeatherPreset.rain_intensity = 0.0
WeatherExclusion3D.size = Vector3(4, 3, 4)
WeatherExclusion3D.edge_fade = 0.0
AtmosphereTimeOfDay.latitude = 45.0
AtmosphereTimeOfDay.hour = 12.0
AtmosphereTimeOfDay.moon_light_energy = 0.15
Environment.atmosphere_enabled = false
Environment.atmosphere_moon_enabled = false
Environment.atmosphere_overcast = 0.0
Environment.atmosphere_overcast_brightness = 1.0
StandardMaterial3D.disable_wetness = false
CameraAttributes.lut_enabled = false
CameraAttributes.lut_strength = 1.0
rendering/water/enabled = true
rendering/water/quality = 1
rendering/water/underwater_effect = true
rendering/terrain/quality = 1
rendering/environment/atmosphere/quality = 1
rendering/environment/weather/enabled = true
rendering/environment/weather/quality = 1
rendering/environment/volumetric_clouds/quality = 2
```

## 11. Where to read more

- Docs site: `tutorials/3d/outdoor_environments/*.rst`, `tutorials/ui/spotlight.rst`, `tutorials/3d/color_grading.rst`.
- Design and status in `webgpu_notes/TASKS.md`: search for "atmosphere", "water", "terrain", "weather", "clouds".
- Class reference: `modules/water/doc_classes/`, `modules/terrain/doc_classes/`, `modules/weather/doc_classes/`,
  `doc/classes/Atmosphere*.xml`, `doc/classes/Spotlight.xml`, `doc/classes/ResourceImporterCubeLUT.xml`.
