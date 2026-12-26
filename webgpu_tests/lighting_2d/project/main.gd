extends Node
# 2D lighting test fixture (webgpu_tests/lighting_2d, board tasks 538 and 537). Builds each run's scene in code, renders a few
# frames, saves the viewport as a PNG and records the "lights dropped" count. Natively it writes <out>/<run>.png and
# <out>/stats.json (arguments after "--": --out <dir> [--only run,run]); on the web it hands them to the page
# (window.__lighting2d[run] = base64 PNG, window.__lighting2d_stats = JSON, window.__lighting2d_done = true).

const W := 640
const H := 360
const FRAMES := 6
# A browser compiles a shader variant in the background and draws without the light until it has it: the first run that needs
# one (contact shadows, tiled lights) was caught in that state with 6 frames (task 1013).
const WEB_FRAMES := 40

# Which of the fork's project settings a run uses. "legacy" is Godot's behavior before the fork's 2D lighting work (so the
# stored references of those runs were rendered by an engine that predates it); "default" leaves every setting at the
# engine's default.
const LEGACY := { "tiled_lights": false, "light_selection": 1, "order_independent_blend": false, "directional_lights_use_item_mask": false }
const DEFAULT := { "tiled_lights": false, "light_selection": 0, "order_independent_blend": false, "directional_lights_use_item_mask": false }
const ORDER_INDEPENDENT := { "tiled_lights": false, "light_selection": 0, "order_independent_blend": true, "directional_lights_use_item_mask": false }
const DIRECTIONAL_MASK := { "tiled_lights": false, "light_selection": 0, "order_independent_blend": false, "directional_lights_use_item_mask": true }

# Tiled lights (phase 11, board task 546): the defaults with rendering/2d/lighting/tiled_lights on.
const TILED := { "tiled_lights": true, "light_selection": 0, "order_independent_blend": false, "directional_lights_use_item_mask": false }

# LightingEnvironment2D properties of the environment runs.
const AO := { "ambient_occlusion_enabled": true, "ambient_occlusion_radius": 48.0, "ambient_occlusion_intensity": 1.0, "ambient_occlusion_power": 1.0 }
# Under a camera zoom of 2 the radius is in canvas units: 24 of them are 48 pixels.
const AO_ZOOM := { "ambient_occlusion_enabled": true, "ambient_occlusion_radius": 24.0, "ambient_occlusion_intensity": 1.0, "ambient_occlusion_power": 1.0 }
const BEAMS := { "volumetric_enabled": true }
# Dust: a texture of horizontal stripes (red 0.25 and 0.75), 64 px a repeat, not moving.
const BEAMS_DUST := { "volumetric_enabled": true, "volumetric_dust_strength": 1.0, "volumetric_dust_scale": 64.0, "volumetric_dust_speed": Vector2(0, 0), "dust": true }

# [run name, scene function, settings, argument for the scene function]
var runs := [
	["lights12", "scene_lights12", LEGACY, null],
	["lights12_default", "scene_lights12", DEFAULT, null],
	["shadows", "scene_shadows", LEGACY, null],
	["shadows_default", "scene_shadows", DEFAULT, null],
	["normal", "scene_normal", LEGACY, null],
	["normal_default", "scene_normal", DEFAULT, null],
	["blend_modes", "scene_blend_modes", LEGACY, false],
	["blend_modes_default", "scene_blend_modes", DEFAULT, false],
	["blend_modes_rev", "scene_blend_modes", LEGACY, true],
	["blend_modes_oi", "scene_blend_modes", ORDER_INDEPENDENT, false],
	["blend_modes_rev_oi", "scene_blend_modes", ORDER_INDEPENDENT, true],
	["blend_single", "scene_blend_modes", LEGACY, "single"],
	["blend_single_oi", "scene_blend_modes", ORDER_INDEPENDENT, "single"],
	["directional", "scene_directional", LEGACY, null],
	["directional_default", "scene_directional", DEFAULT, null],
	["directional_mask", "scene_directional", DIRECTIONAL_MASK, null],
	["over_cap_list", "scene_over_cap", LEGACY, null],
	["over_cap", "scene_over_cap", DEFAULT, null],
	["lighten_add", "scene_lighten", LEGACY, 0],
	["lighten", "scene_lighten", LEGACY, 3],
	["lighten_oi", "scene_lighten", ORDER_INDEPENDENT, 3],
	# Tiled lights (phase 11, board task 546). "dense": 40 lights over one item (it draws 15); "_overflow": 70 lights on one spot, 64 fit
	# in a tile. "_off" are the same scenes with the setting off. "tiled_*": scenes that draw the same with it on as with it off.
	["dense_off", "scene_dense", DEFAULT, 40],
	["dense_tiled", "scene_dense", TILED, 40],
	["overflow_off", "scene_dense", DEFAULT, 70],
	["overflow_tiled", "scene_dense", TILED, 70],
	["tiled_lights12", "scene_lights12", TILED, null],
	["tiled_shadows", "scene_shadows", TILED, null],
	["tiled_normal", "scene_normal", TILED, null],
	["tiled_blend_modes", "scene_blend_modes", TILED, false],
	["tiled_directional", "scene_directional", TILED, null],
	["tiled_directional_mask", "scene_directional", { "tiled_lights": true, "light_selection": 0, "order_independent_blend": false, "directional_lights_use_item_mask": true }, null],
	["tiled_lighten", "scene_lighten", TILED, 3],
	["masks_off", "scene_tiled_masks", DEFAULT, null],
	["masks_tiled", "scene_tiled_masks", TILED, null],
	["tiled_ao", "scene_env", TILED, { "env": AO, "light": true }],
	["tiled_beam", "scene_beam", TILED, { "intensity": 0.5, "env": BEAMS, "wall": true }],
	# LightingEnvironment2D (board task 543): ambient occlusion and volumetric beams. The scenes take a dictionary (see scene_env()).
	["env_base", "scene_env", DEFAULT, {}],
	["env_off", "scene_env", DEFAULT, { "env": {} }],
	["ao_on", "scene_env", DEFAULT, { "env": AO }],
	["lit", "scene_env", DEFAULT, { "light": true }],
	["ao_lit", "scene_env", DEFAULT, { "env": AO, "light": true }],
	["ao_zoom", "scene_env", DEFAULT, { "env": AO_ZOOM, "zoom": 2.0 }],
	["ao_two", "scene_env", DEFAULT, { "env": {}, "env2": AO }],
	["ao_two_removed", "scene_env", DEFAULT, { "env": {}, "env2": AO, "remove_first": true }],
	["ao_subviewport", "scene_env", DEFAULT, { "env": AO, "subviewport": true }],
	# Ambient occlusion stays on the canvas that holds the occluders (board task 602): a flat HUD on its own CanvasLayer over the square.
	["ao_hud", "scene_env", DEFAULT, { "env": AO, "hud": true }],
	["beam_plain_off", "scene_beam", DEFAULT, { "intensity": 0.0, "env": BEAMS }],
	["beam_plain", "scene_beam", DEFAULT, { "intensity": 0.5, "env": BEAMS }],
	["beam_wall_off", "scene_beam", DEFAULT, { "intensity": 0.0, "env": BEAMS, "wall": true }],
	["beam_wall", "scene_beam", DEFAULT, { "intensity": 0.5, "env": BEAMS, "wall": true }],
	["beam_env_off", "scene_beam", DEFAULT, { "intensity": 0.5, "env": {}, "wall": true }],
	["beam_noenv", "scene_beam", DEFAULT, { "intensity": 0.5, "wall": true }],
	["beam_dust", "scene_beam", DEFAULT, { "intensity": 0.5, "env": BEAMS_DUST }],
	# A beam that follows its light's energy (board task 571): two lights at energy 0.5 and 1.5, volumetric_intensity 0.2. "_base" has no beams.
	# "_live_energy" starts both lights at energy 1 and sets them to 0.5 and 1.5 after a few frames; "_live_toggle" turns volumetric_use_energy on then.
	["beam_en_base", "scene_beam_energy", DEFAULT, { "intensity": 0.0, "use_energy": false, "env": BEAMS }],
	["beam_en_plain", "scene_beam_energy", DEFAULT, { "intensity": 0.2, "use_energy": false, "env": BEAMS }],
	["beam_en_use", "scene_beam_energy", DEFAULT, { "intensity": 0.2, "use_energy": true, "env": BEAMS }],
	["beam_en_live_energy", "scene_beam_energy", DEFAULT, { "intensity": 0.2, "use_energy": true, "env": BEAMS, "live_energy": true }],
	["beam_en_live_toggle", "scene_beam_energy", DEFAULT, { "intensity": 0.2, "use_energy": false, "env": BEAMS, "live_toggle": true }],
	# A beam on a shaped PointLight2D (board task 562): the beam covers the shape. "_none" has no light, "_off" the light and no beam.
	["beam_shape_none", "scene_beam_shape", DEFAULT, { "shape": -1, "intensity": 0.0 }],
	["beam_shape_radial_off", "scene_beam_shape", DEFAULT, { "shape": 1, "intensity": 0.0 }],
	["beam_shape_radial", "scene_beam_shape", DEFAULT, { "shape": 1, "intensity": 0.5 }],
	["beam_shape_spot_off", "scene_beam_shape", DEFAULT, { "shape": 2, "intensity": 0.0 }],
	["beam_shape_spot", "scene_beam_shape", DEFAULT, { "shape": 2, "intensity": 0.5 }],
	["beam_shape_rect_off", "scene_beam_shape", DEFAULT, { "shape": 3, "intensity": 0.0 }],
	["beam_shape_rect", "scene_beam_shape", DEFAULT, { "shape": 3, "intensity": 0.5 }],
	["beam_shape_line_off", "scene_beam_shape", DEFAULT, { "shape": 4, "intensity": 0.0 }],
	["beam_shape_line", "scene_beam_shape", DEFAULT, { "shape": 4, "intensity": 0.5 }],
	["beam_shape_polygon_off", "scene_beam_shape", DEFAULT, { "shape": 5, "intensity": 0.0 }],
	["beam_shape_polygon", "scene_beam_shape", DEFAULT, { "shape": 5, "intensity": 0.5 }],
	# Emission (phase 5, board task 542): EMISSION in canvas shaders and CanvasTexture.emission_texture / emission_energy. Eight swatches
	# (scene_emission()); a run with emission and the same scene without it. "dark": no ambient and no light, so a pixel of a swatch is its
	# emission; "lit": ambient and a light, which must not change the emission.
	["emission_dark_off", "scene_emission", DEFAULT, { "emission": false, "dark": true }],
	["emission_dark", "scene_emission", DEFAULT, { "emission": true, "dark": true }],
	["emission_lit_off", "scene_emission", DEFAULT, { "emission": false, "dark": false }],
	["emission_lit", "scene_emission", DEFAULT, { "emission": true, "dark": false }],
	# Contact-hardening shadows (phase 3, board task 541). The contact_* runs are the geometry fixture: one light, a thin wall, a
	# flat white light, black shadow, no ambient, so a pixel's value is the lit fraction. [filter, source size, softness max]
	["contact_r4", "scene_contact", DEFAULT, [Light2D.SHADOW_FILTER_CONTACT, 4.0, 64.0]],
	["contact_r8", "scene_contact", DEFAULT, [Light2D.SHADOW_FILTER_CONTACT, 8.0, 64.0]],
	["contact_r16", "scene_contact", DEFAULT, [Light2D.SHADOW_FILTER_CONTACT, 16.0, 64.0]],
	["contact_capped", "scene_contact", DEFAULT, [Light2D.SHADOW_FILTER_CONTACT, 16.0, 12.0]],
	["contact_point", "scene_contact", DEFAULT, [Light2D.SHADOW_FILTER_CONTACT, 0.0, 64.0]],
	["contact_pcf13", "scene_contact", DEFAULT, [Light2D.SHADOW_FILTER_PCF13, 0.0, 64.0]],
	["contact_none", "scene_contact", DEFAULT, [Light2D.SHADOW_FILTER_NONE, 0.0, 64.0]],
	["contact_post", "scene_contact_post", DEFAULT, 8.0],
	["contact_wall", "scene_contact_wall", DEFAULT, 12.0],
	["contact_seam", "scene_contact_seam", DEFAULT, 8.0],
	["contact_scene", "scene_contact_looks", DEFAULT, Light2D.SHADOW_FILTER_CONTACT],
	["contact_scene_pcf13", "scene_contact_looks", DEFAULT, Light2D.SHADOW_FILTER_PCF13],
	["contact_directional", "scene_contact_directional", DEFAULT, Light2D.SHADOW_FILTER_CONTACT],
	["contact_directional_pcf13", "scene_contact_directional", DEFAULT, Light2D.SHADOW_FILTER_PCF13],
]

var out_dir := ""
var only: PackedStringArray = []
var stats := {}
var root: Node2D
var is_web := OS.has_feature("web")
var light_tex_cache := {}


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		if args[i] == "--out" and i + 1 < args.size():
			out_dir = args[i + 1]
			i += 1
		elif args[i] == "--only" and i + 1 < args.size():
			only = args[i + 1].split(",")
			i += 1
		i += 1
	if is_web:
		JavaScriptBridge.eval("window.__lighting2d = {}; window.__lighting2d_done = false;")
	else:
		DirAccess.make_dir_recursive_absolute(out_dir)
	_run_all()


func _run_all() -> void:
	for r in runs:
		if only.size() > 0 and not only.has(r[0]):
			continue
		for key in r[2]:
			ProjectSettings.set_setting("rendering/2d/lighting/" + key, r[2][key])
		root = Node2D.new()
		add_child(root)
		RenderingServer.set_default_clear_color(ProjectSettings.get_setting("rendering/environment/defaults/default_clear_color"))
		var after = call(r[1], r[3])
		for f in (WEB_FRAMES if is_web else FRAMES):
			await get_tree().process_frame
			if f == 2 and after is Callable:
				after.call() # a change made to the scene once it has rendered a few frames
		await RenderingServer.frame_post_draw
		var image: Image = await get_viewport().get_texture().get_image_awaitable()
		# 12 is RenderingServer.RENDERING_INFO_CANVAS_LIGHTS_DROPPED_IN_FRAME (written as a number: engines before the fork's
		# 2D lighting work, which rendered the legacy references, do not have the constant).
		var dropped := int(RenderingServer.get_rendering_info(12 as RenderingServer.RenderingInfo))
		stats[r[0]] = { "dropped": dropped }
		if image == null:
			push_error("%s: no image" % r[0])
		else:
			image.convert(Image.FORMAT_RGBA8)
			_save(r[0], image)
		root.queue_free()
		await get_tree().process_frame
	if is_web:
		JavaScriptBridge.eval("window.__lighting2d_stats = %s; window.__lighting2d_done = true;" % JSON.stringify(stats))
	else:
		var file := FileAccess.open(out_dir.path_join("stats.json"), FileAccess.WRITE)
		file.store_string(JSON.stringify(stats))
		file.close()
		get_tree().quit()


func _save(run_name: String, image: Image) -> void:
	if is_web:
		var b64 := Marshalls.raw_to_base64(image.save_png_to_buffer())
		JavaScriptBridge.eval("window.__lighting2d['%s'] = '%s';" % [run_name, b64])
	else:
		image.save_png(out_dir.path_join(run_name + ".png"))


# ---------------------------------------------------------------- helpers

# A falloff light texture: rgb = the falloff and alpha 1 (Add, Subtract, Lighten), or rgb 1 and alpha = the falloff (Mix).
func light_texture(size: int, power: float, in_alpha: bool) -> ImageTexture:
	var key := "%d_%s_%s" % [size, power, in_alpha]
	if light_tex_cache.has(key):
		return light_tex_cache[key]
	var image := Image.create(size, size, false, Image.FORMAT_RGBA8)
	var half := size * 0.5
	for y in size:
		for x in size:
			var d := Vector2(x + 0.5 - half, y + 0.5 - half).length() / half
			var f := pow(clampf(1.0 - d, 0.0, 1.0), power)
			image.set_pixel(x, y, Color(1, 1, 1, f) if in_alpha else Color(f, f, f, 1.0))
	var texture := ImageTexture.create_from_image(image)
	light_tex_cache[key] = texture
	return texture


func point_light(pos: Vector2, color: Color, energy: float, texture_scale := 1.0, size := 128, in_alpha := false) -> PointLight2D:
	var light := PointLight2D.new()
	light.texture = light_texture(size, 1.5, in_alpha)
	light.texture_scale = texture_scale
	light.color = color
	light.energy = energy
	light.position = pos
	root.add_child(light)
	return light


# A 32 x 32 tile with a hue and a diagonal pattern, so light on it is easy to read.
func tile_texture(hue: float) -> ImageTexture:
	var image := Image.create(32, 32, false, Image.FORMAT_RGBA8)
	for y in 32:
		for x in 32:
			var v := 0.62 if ((x + y) / 4) % 2 == 0 else 0.5
			var edge := 0.8 if (x == 0 or y == 0) else 1.0
			image.set_pixel(x, y, Color.from_hsv(hue, 0.35, v * edge))
	return ImageTexture.create_from_image(image)


func floor_tiles(mask := 1, x_from := 0, x_to := 20) -> void:
	var textures: Array[ImageTexture] = [tile_texture(0.08), tile_texture(0.35), tile_texture(0.6), tile_texture(0.85)]
	for ty in 12:
		for tx in range(x_from, x_to):
			var sprite := Sprite2D.new()
			sprite.texture = textures[(tx + ty * 3) % 4]
			sprite.centered = false
			sprite.position = Vector2(tx * 32, ty * 32)
			sprite.light_mask = mask
			root.add_child(sprite)


func ambient(color: Color) -> void:
	var modulate_node := CanvasModulate.new()
	modulate_node.color = color
	root.add_child(modulate_node)


func occluder(pos: Vector2, half: Vector2) -> void:
	var node := LightOccluder2D.new()
	var polygon := OccluderPolygon2D.new()
	polygon.polygon = PackedVector2Array([-half, Vector2(half.x, -half.y), half, Vector2(-half.x, half.y)])
	node.occluder = polygon
	node.position = pos
	root.add_child(node)


# ---------------------------------------------------------------- scenes

# Twelve point lights, no shadows, over a lit floor.
func scene_lights12(_arg) -> void:
	floor_tiles()
	ambient(Color(0.25, 0.25, 0.32))
	var colors := [Color(1, 0.3, 0.2), Color(0.3, 1, 0.3), Color(0.3, 0.4, 1), Color(1, 0.9, 0.3)]
	for i in 12:
		var pos := Vector2(80 + (i % 4) * 160, 60 + (i / 4) * 120)
		point_light(pos, colors[i % 4], 0.7 + 0.1 * (i % 3), 1.0 + 0.25 * (i % 2))


# Shadow casting lights with each filter, occluders of several sizes, a shadow color.
func scene_shadows(_arg) -> void:
	floor_tiles()
	ambient(Color(0.2, 0.2, 0.25))
	occluder(Vector2(120, 100), Vector2(14, 22))
	occluder(Vector2(200, 160), Vector2(30, 10))
	occluder(Vector2(430, 80), Vector2(18, 18))
	occluder(Vector2(520, 150), Vector2(8, 34))
	occluder(Vector2(300, 250), Vector2(40, 12))
	occluder(Vector2(90, 270), Vector2(12, 12))
	var filters := [Light2D.SHADOW_FILTER_PCF5, Light2D.SHADOW_FILTER_PCF13, Light2D.SHADOW_FILTER_NONE]
	var positions := [Vector2(160, 130), Vector2(480, 110), Vector2(300, 200)]
	var colors := [Color(1, 0.85, 0.6), Color(0.6, 0.8, 1), Color(0.8, 1, 0.7)]
	for i in 3:
		var light := point_light(positions[i], colors[i], 1.1, 3.2, 128)
		light.shadow_enabled = true
		light.shadow_filter = filters[i]
		light.shadow_color = Color(0, 0, 0, 0.7)


func normal_textures() -> CanvasTexture:
	var diffuse := Image.create(64, 64, false, Image.FORMAT_RGBA8)
	var normal := Image.create(64, 64, false, Image.FORMAT_RGBA8)
	var specular := Image.create(64, 64, false, Image.FORMAT_RGBA8)
	for y in 64:
		for x in 64:
			diffuse.set_pixel(x, y, Color(0.75, 0.7, 0.6) if ((x / 8) + (y / 8)) % 2 == 0 else Color(0.6, 0.65, 0.7))
			var dx := (x % 16) - 8.0
			var dy := (y % 16) - 8.0
			var v := Vector3(dx, dy, 6.0).normalized()
			normal.set_pixel(x, y, Color(v.x * 0.5 + 0.5, v.y * 0.5 + 0.5, v.z * 0.5 + 0.5))
			specular.set_pixel(x, y, Color(0.9, 0.9, 0.9, 0.55))
	var canvas_texture := CanvasTexture.new()
	canvas_texture.diffuse_texture = ImageTexture.create_from_image(diffuse)
	canvas_texture.normal_texture = ImageTexture.create_from_image(normal)
	canvas_texture.specular_texture = ImageTexture.create_from_image(specular)
	canvas_texture.specular_color = Color(1, 1, 1)
	canvas_texture.specular_shininess = 0.6
	return canvas_texture


# Normal and specular mapped sprites under lights at different heights.
func scene_normal(_arg) -> void:
	var canvas_texture := normal_textures()
	for ty in 6:
		for tx in 10:
			var sprite := Sprite2D.new()
			sprite.texture = canvas_texture
			sprite.centered = false
			sprite.position = Vector2(tx * 64, ty * 64)
			root.add_child(sprite)
	ambient(Color(0.3, 0.3, 0.35))
	var heights := [10.0, 40.0, 90.0]
	var positions := [Vector2(110, 110), Vector2(320, 190), Vector2(520, 100)]
	for i in 3:
		var light := point_light(positions[i], Color(1, 0.95, 0.85), 1.0, 2.5, 128)
		light.height = heights[i]


# Add, Mix and Subtract lights overlapping each other: the result depends on the order they are listed in (godot#77889).
func scene_blend_modes(reverse) -> void:
	floor_tiles()
	ambient(Color(0.5, 0.5, 0.5))
	var specs := [
		[Vector2(240, 170), Color(1, 0.4, 0.3), 1.2, Light2D.BLEND_MODE_ADD, false],
		[Vector2(310, 190), Color(0.3, 1, 0.4), 1.0, Light2D.BLEND_MODE_MIX, true],
		[Vector2(380, 170), Color(0.3, 0.5, 1), 0.8, Light2D.BLEND_MODE_SUB, false],
		[Vector2(310, 130), Color(1, 0.9, 0.2), 1.0, Light2D.BLEND_MODE_MIX, true],
		[Vector2(310, 230), Color(1, 0.5, 1), 1.0, Light2D.BLEND_MODE_ADD, false],
	]
	if reverse is String:
		# One Mix light, listed after the others (what the order independent blend does with Mix), so both blends must agree.
		specs = [specs[0], specs[2], specs[4], specs[1]]
	elif reverse:
		specs.reverse()
	for spec in specs:
		var light := point_light(spec[0], spec[1], spec[2], 2.6, 128, spec[4])
		light.blend_mode = spec[3]


# A directional light over items that answer to light layer 1 (left half) and to layer 2 only (right half).
func scene_directional(_arg) -> void:
	floor_tiles(1, 0, 10)
	floor_tiles(2, 10, 20)
	ambient(Color(0.3, 0.3, 0.4))
	var sun := DirectionalLight2D.new()
	sun.color = Color(1, 0.8, 0.5)
	sun.energy = 0.8
	sun.rotation = 0.5
	sun.height = 0.3
	sun.range_item_cull_mask = 1
	root.add_child(sun)
	point_light(Vector2(320, 180), Color(0.5, 0.7, 1), 0.8, 2.0)


# 24 lights over one big item (one item draws 15): the weakest are first in the list, the strongest last.
func scene_over_cap(_arg) -> void:
	var image := Image.create(64, 36, false, Image.FORMAT_RGBA8)
	for y in 36:
		for x in 64:
			image.set_pixel(x, y, Color(0.55 + 0.2 * float(x % 8 < 4), 0.6, 0.55 + 0.2 * float(y % 8 < 4)))
	var sprite := Sprite2D.new()
	sprite.texture = ImageTexture.create_from_image(image)
	sprite.centered = false
	sprite.scale = Vector2(10, 10)
	root.add_child(sprite)
	ambient(Color(0.1, 0.1, 0.12))
	for i in 24:
		var color := Color.from_hsv(float(i % 6) / 6.0, 0.5, 1.0)
		point_light(Vector2(24 + i * 25.5, 150 + 60 * sin(i * 1.3)), color, 0.15 + i * 0.07, 1.5)


# Tiled lights: one flat item under many lights, so a pixel's value is ambient + the sum of the lights' textures (check.py repeats the
# arithmetic). count 40: eight by five lights of energy 0.15, 80 by 67.5 px apart, each reaching 192 px; count 70: seventy lights on one
# spot, the last six twice as strong as the others.
func scene_dense(count) -> void:
	var image := Image.create(64, 36, false, Image.FORMAT_RGBA8)
	image.fill(Color(0.6, 0.6, 0.6))
	var sprite := Sprite2D.new()
	sprite.texture = ImageTexture.create_from_image(image)
	sprite.centered = false
	sprite.scale = Vector2(10, 10)
	root.add_child(sprite)
	ambient(Color(0.1, 0.1, 0.1))
	if count == 40:
		for i in 40:
			point_light(Vector2(40 + (i % 8) * 80, 45 + (i / 8) * 67.5), Color(1, 1, 1), 0.15, 3.0)
	else:
		for i in 70:
			point_light(Vector2(320, 180), Color(1, 1, 1), 0.02 if i >= 64 else 0.01, 3.0)


# Tiled lights: light masks, z ranges and shadow masks, which a tile's list has to honor per item. Four sprites (light mask 1, 2,
# 1 at z 3, and 3) under three lights that reach all of them, and two occluders for a light whose shadow only falls on items of mask 2.
func scene_tiled_masks(_arg) -> void:
	var image := Image.create(32, 18, false, Image.FORMAT_RGBA8)
	image.fill(Color(0.6, 0.6, 0.6))
	var texture := ImageTexture.create_from_image(image)
	var specs := [[Vector2(0, 0), 1, 0], [Vector2(320, 0), 2, 0], [Vector2(0, 180), 1, 3], [Vector2(320, 180), 3, 0]]
	for spec in specs:
		var sprite := Sprite2D.new()
		sprite.texture = texture
		sprite.centered = false
		sprite.scale = Vector2(10, 10)
		sprite.position = spec[0]
		sprite.light_mask = spec[1]
		sprite.z_index = spec[2]
		root.add_child(sprite)
	ambient(Color(0.1, 0.1, 0.1))
	var white := point_light(Vector2(320, 180), Color(1, 1, 1), 0.5, 5.0)
	white.range_item_cull_mask = 1
	var red := point_light(Vector2(200, 100), Color(1, 0.2, 0.2), 0.7, 5.0)
	red.range_item_cull_mask = 2
	var blue := point_light(Vector2(440, 260), Color(0.3, 0.4, 1), 1.0, 5.0)
	blue.range_z_min = -10
	blue.range_z_max = 0
	blue.range_item_cull_mask = 3
	blue.shadow_enabled = true
	blue.shadow_item_cull_mask = 2
	blue.shadow_color = Color(0, 0, 0, 1)
	occluder(Vector2(530, 260), Vector2(10, 40))
	occluder(Vector2(300, 120), Vector2(10, 40))


# Lights over a floor that is already lit: Add (blend mode 0) or Lighten (blend mode 3), whose lights cannot add up.
func scene_lighten(mode) -> void:
	floor_tiles()
	ambient(Color(0.45, 0.45, 0.5))
	var positions := [Vector2(180, 120), Vector2(250, 150), Vector2(420, 220), Vector2(480, 190), Vector2(330, 280)]
	for i in positions.size():
		var light := point_light(positions[i], Color(1, 0.8, 0.5), 1.0, 2.2)
		light.blend_mode = mode as Light2D.BlendMode


# ---------------------------------------------------------------- LightingEnvironment2D (board task 543)

# A flat floor, a dim ambient colour and a few occluders: what ambient occlusion and the beams are measured on. The argument:
# "env" (properties of a LightingEnvironment2D to add; absent adds none), "env2" (a second environment after it), "remove_first"
# (frees the first environment after a few frames), "light" (one point light), "zoom" (a Camera2D), "subviewport" (the right half
# is the same scene in a SubViewport that has no environment), "hud" (a flat grey panel on a CanvasLayer over the square, x 260 to
# 460, y 100 to 260).
func scene_env(arg: Dictionary):
	env_content(root, arg.get("zoom", 1.0), not arg.has("subviewport"))
	if arg.has("light"):
		point_light(Vector2(250, 130), Color(1, 0.9, 0.7), 0.45, 2.0, 128)
	if arg.get("zoom", 1.0) != 1.0:
		var camera := Camera2D.new()
		camera.position = Vector2(320, 180)
		camera.zoom = Vector2(arg["zoom"], arg["zoom"])
		root.add_child(camera)
	var first: Node = null
	if arg.has("env"):
		first = add_environment(arg["env"])
	if arg.has("env2"):
		add_environment(arg["env2"])
	if arg.has("hud"):
		var hud := CanvasLayer.new()
		hud.layer = 1
		var panel := ColorRect.new()
		panel.color = Color(0.6, 0.6, 0.6)
		panel.position = Vector2(260, 100)
		panel.size = Vector2(200, 160)
		hud.add_child(panel)
		root.add_child(hud)
	if arg.has("subviewport"):
		var container := SubViewportContainer.new()
		container.position = Vector2(420, 0)
		container.size = Vector2(220, 360)
		container.stretch = true
		var viewport := SubViewport.new()
		viewport.size = Vector2i(220, 360)
		container.add_child(viewport)
		var content := Node2D.new()
		content.position = Vector2(-420, 0)
		viewport.add_child(content)
		# The same floor and occluders as the main viewport, moved over so the right of the picture is the same. The main viewport leaves the
		# wall to the SubViewport: its own AO would darken the container too (the container is an item of the main canvas).
		var saved_root := root
		root = content
		env_content(content, 1.0)
		root = saved_root
		var ambient_in_sub := CanvasModulate.new()
		ambient_in_sub.color = AMBIENT
		viewport.add_child(ambient_in_sub)
		# The main canvas's CanvasModulate tints the container's picture too: twice the brightness cancels it.
		container.modulate = Color(2, 2, 2)
		root.add_child(container)
	if arg.has("remove_first"):
		return func(): first.queue_free()


const AMBIENT := Color(0.5, 0.5, 0.5)


func env_content(parent: Node, _zoom: float, wall := true) -> void:
	var floor_rect := ColorRect.new()
	floor_rect.color = Color(0.8, 0.8, 0.8)
	floor_rect.position = Vector2(-320, -180) if _zoom != 1.0 else Vector2.ZERO
	floor_rect.size = Vector2(1280, 720) if _zoom != 1.0 else Vector2(640, 360)
	parent.add_child(floor_rect)
	if parent == root:
		ambient(AMBIENT)
	# A square (right edge at x = 360 or, zoomed, 340), a small one and a thin wall.
	var half := Vector2(40, 40) if _zoom == 1.0 else Vector2(20, 20)
	occluder_in(parent, Vector2(320, 180), half)
	occluder_in(parent, Vector2(120, 100), Vector2(12, 12) / _zoom)
	if wall:
		occluder_in(parent, Vector2(500, 280), Vector2(60, 6) / _zoom)


func occluder_in(parent: Node, pos: Vector2, half: Vector2) -> void:
	var saved := root
	root = parent
	occluder(pos, half)
	root = saved


func add_environment(props: Dictionary) -> Node:
	var env: Node = ClassDB.instantiate("LightingEnvironment2D")
	for key in props:
		if key == "dust":
			env.set("volumetric_dust_texture", dust_texture())
		else:
			env.set(key, props[key])
	root.add_child(env)
	return env


# Horizontal stripes, 4 px each, red 0.25 and 0.75.
func dust_texture() -> ImageTexture:
	var image := Image.create(64, 64, false, Image.FORMAT_RGBA8)
	for y in 64:
		for x in 64:
			var v := 0.75 if (y / 4) % 2 == 0 else 0.25
			image.set_pixel(x, y, Color(v, v, v, 1.0))
	return ImageTexture.create_from_image(image)


# A light with a beam over a floor in the dark. "intensity": the light's volumetric_intensity, "env": a LightingEnvironment2D's
# properties (absent adds none), "wall": an occluder to the right of the light and shadows on.
func scene_beam(arg: Dictionary) -> void:
	var floor_rect := ColorRect.new()
	floor_rect.color = Color(0.3, 0.3, 0.3)
	floor_rect.size = Vector2(640, 360)
	root.add_child(floor_rect)
	ambient(Color(0.5, 0.5, 0.55))
	var light := point_light(Vector2(260, 180), Color(1, 1, 1), 1.0, 2.5, 128)
	light.set("volumetric_intensity", arg["intensity"])
	if arg.has("wall"):
		occluder(Vector2(330, 180), Vector2(6, 70))
		light.shadow_enabled = true
		light.shadow_filter = Light2D.SHADOW_FILTER_PCF5
	if arg.has("env"):
		add_environment(arg["env"])


# Two lights over a floor in the dark, at x = 160 (energy 0.5) and x = 480 (energy 1.5), 320 px across each. "intensity", "use_energy": their
# volumetric_intensity and volumetric_use_energy, "env": the environment. "live_energy": the lights start at energy 1 and take their energy
# later; "live_toggle": use_energy is set later. Both return what changes the scene once it has rendered a few frames.
func scene_beam_energy(arg: Dictionary):
	var floor_rect := ColorRect.new()
	floor_rect.color = Color(0.3, 0.3, 0.3)
	floor_rect.size = Vector2(640, 360)
	root.add_child(floor_rect)
	ambient(Color(0.5, 0.5, 0.55))
	var energies := [0.5, 1.5]
	var lights := []
	for i in 2:
		var start: float = 1.0 if arg.has("live_energy") else energies[i]
		var light := point_light(Vector2(160 + 320 * i, 180), Color(1, 1, 1), start, 2.5, 128)
		light.set("volumetric_intensity", arg["intensity"])
		light.set("volumetric_use_energy", arg["use_energy"])
		lights.append(light)
	add_environment(arg["env"])
	if arg.has("live_energy") or arg.has("live_toggle"):
		return func() -> void:
			for i in 2:
				lights[i].energy = energies[i]
				if arg.has("live_toggle"):
					lights[i].set("volumetric_use_energy", true)
	return null


# A light of each shape (PointLight2D.shape: 1 radial, 2 spot, 3 rect, 4 line, 5 polygon; -1 none) over a floor in the dark, with beams
# on. The light sits off the middle and the spot is turned, so a beam that is placed on the texture rect of a light with no texture
# (empty) or on the wrong side of the light's origin is cut short or missing.
func scene_beam_shape(arg: Dictionary) -> void:
	var floor_rect := ColorRect.new()
	floor_rect.color = Color(0.3, 0.3, 0.3)
	floor_rect.size = Vector2(640, 360)
	root.add_child(floor_rect)
	ambient(Color(0.5, 0.5, 0.55))
	add_environment(BEAMS)
	var shape: int = arg["shape"]
	if shape < 0:
		return
	var light := PointLight2D.new()
	light.position = Vector2(300, 190)
	light.shape = shape as PointLight2D.Shape
	light.energy = 1.0
	match shape:
		1:
			light.radius = 130.0
		2:
			light.radius = 170.0
			light.cone_angle = 80.0
			light.rotation_degrees = 35.0
		3:
			light.size = Vector2(240, 110)
			light.corner_radius = 20.0
		4:
			light.length = 260.0
			light.width = 40.0
			light.rotation_degrees = -20.0
		5:
			light.polygon = PackedVector2Array([Vector2(-120, 60), Vector2(30, -90), Vector2(140, 20), Vector2(40, 90)])
	root.add_child(light)
	light.set("volumetric_intensity", arg["intensity"])


# ---------------------------------------------------------------- emission

# k is 1 in the runs with emission and 0 in the ones without, so both runs draw the same shaders.
const EMISSION_FIXED := "shader_type canvas_item;\nuniform float k = 1.0;\nvoid fragment() { EMISSION = vec3(0.0, 0.6, 0.0) * k; }\n"
const EMISSION_MIX := "shader_type canvas_item;\nuniform float k = 1.0;\nvoid fragment() { EMISSION = EMISSION * 0.5 + vec3(0.0, 0.0, 0.2) * k; }\n"
const EMISSION_TEX := "shader_type canvas_item;\nuniform float k = 1.0;\nvoid fragment() { EMISSION = texture(EMISSION_TEXTURE, UV).rgb * vec3(0.0, 1.0, 1.0) * k; }\n"


func solid_texture(color: Color, half_left_only := false) -> ImageTexture:
	var image := Image.create(32, 32, false, Image.FORMAT_RGBA8)
	image.fill(color)
	if half_left_only:
		image.fill_rect(Rect2i(16, 0, 16, 32), Color(0, 0, 0, 1))
	return ImageTexture.create_from_image(image)


# Eight 64 x 64 swatches at x = 20 + 76 i, y = 100 (nearest filtering, so a swatch is flat). The diffuse is gray 0.4.
#   0 control          1 map (0.6, 0.3, 0.1), the left half only      2 the same map at emission_energy 0.5     3 shader: EMISSION = (0, 0.6, 0)
#   4 map (0.8, 0.4, 0) and a shader EMISSION = EMISSION * 0.5 + (0, 0, 0.2)   5 map (0.6, 0.6, 0.6) under diffuse alpha 0.5
#   6 map (0.5, 0.5, 0.5) and a shader reading EMISSION_TEXTURE (EMISSION = texture * (0, 1, 1))    7 control, drawn after the rest
# "emission": false leaves the maps off and the shaders' k at 0. "dark": no CanvasModulate color and no light.
# The background is 76/255, not the default 0.3 (76.5 of 255, half way between two 8-bit values). Compatibility's 10-bit target
# stores 0.3 as 307/1023, which WebGL reads back as 77 where Forward+ has 76: most of the picture one level off, over the web
# mean bound (check.py --web, task 1020).
func scene_emission(arg: Dictionary) -> void:
	RenderingServer.set_default_clear_color(Color(76.0 / 255.0, 76.0 / 255.0, 76.0 / 255.0))
	var on: bool = arg["emission"]
	if arg["dark"]:
		ambient(Color(0, 0, 0))
	else:
		ambient(Color(0.3, 0.3, 0.3))
		point_light(Vector2(320, 260), Color(1, 1, 1), 0.6, 4.0, 128)
	var maps := [null, [Color(0.6, 0.3, 0.1), true, 1.0], [Color(0.6, 0.3, 0.1), false, 0.5], null, [Color(0.8, 0.4, 0.0), false, 1.0],
			[Color(0.6, 0.6, 0.6), false, 1.0], [Color(0.5, 0.5, 0.5), false, 1.0], null]
	var shaders := [null, null, null, EMISSION_FIXED, EMISSION_MIX, null, EMISSION_TEX, null]
	for i in 8:
		var sprite := Sprite2D.new()
		sprite.centered = false
		sprite.scale = Vector2(2, 2)
		sprite.position = Vector2(20 + 76 * i, 100)
		sprite.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
		var diffuse := solid_texture(Color(0.4, 0.4, 0.4, 0.5 if i == 5 else 1.0))
		if maps[i] != null and on:
			var canvas_texture := CanvasTexture.new()
			canvas_texture.diffuse_texture = diffuse
			canvas_texture.emission_texture = solid_texture(maps[i][0], maps[i][1])
			canvas_texture.emission_energy = maps[i][2]
			sprite.texture = canvas_texture
		else:
			sprite.texture = diffuse
		if shaders[i] != null:
			var shader := Shader.new()
			shader.code = shaders[i]
			var material := ShaderMaterial.new()
			material.shader = shader
			material.set_shader_parameter("k", 1.0 if on else 0.0)
			sprite.material = material
		root.add_child(sprite)


# ---------------------------------------------------------------- contact-hardening shadows

func triangle_occluder(points: PackedVector2Array) -> void:
	var node := LightOccluder2D.new()
	var polygon := OccluderPolygon2D.new()
	polygon.polygon = points
	node.occluder = polygon
	root.add_child(node)


# A flat light texture: the same value everywhere inside, so a lit pixel always has the same color and the shadow's fraction can be
# read from the picture.
func flat_light_texture() -> ImageTexture:
	if light_tex_cache.has("flat"):
		return light_tex_cache["flat"]
	var image := Image.create(16, 16, false, Image.FORMAT_RGBA8)
	image.fill(Color(1, 1, 1, 1))
	var texture := ImageTexture.create_from_image(image)
	light_tex_cache["flat"] = texture
	return texture


func white_floor() -> void:
	var image := Image.create(1, 1, false, Image.FORMAT_RGBA8)
	image.fill(Color(1, 1, 1, 1))
	var sprite := Sprite2D.new()
	sprite.texture = ImageTexture.create_from_image(image)
	sprite.centered = false
	sprite.scale = Vector2(W, H)
	root.add_child(sprite)


func flat_light(pos: Vector2, radius: float, filter: int, source_size: float, softness_max: float) -> PointLight2D:
	var light := PointLight2D.new()
	light.texture = flat_light_texture()
	light.texture_scale = radius * 2.0 / 16.0
	light.position = pos
	light.shadow_enabled = true
	light.shadow_color = Color(0, 0, 0, 1)
	light.shadow_filter = filter
	# The properties of this phase are set by name, so the fixture still loads in an engine that predates them (the references of
	# the older runs were rendered by one).
	if source_size > 0.0:
		light.set("shadow_source_size", source_size)
	light.set("shadow_softness_max", softness_max)
	root.add_child(light)
	return light


# The geometry fixture of the penumbra check: a light at (40, 180) and a wedge whose front face is at x = 100 (axis distance 60) and
# ends at y = 150, its far side slanting away so the tip is the only thing that bounds the shadow: the edge of the shadow is the ray
# through (100, 150) with a slope of -0.5, nowhere near a sector boundary, and the blocker is 60 away all along it.
# [filter, source size, softness max]
func scene_contact(arg) -> void:
	white_floor()
	ambient(Color(0, 0, 0))
	triangle_occluder(PackedVector2Array([Vector2(100, -20), Vector2(100, 150), Vector2(140, -20)]))
	flat_light(Vector2(40, 180), 1000.0, arg[0], arg[1], arg[2])


# A post (16 x 16) in front of a light of radius arg, with a wall of the same thickness touching its far side at x = 300.
func scene_contact_post(arg) -> void:
	white_floor()
	ambient(Color(0, 0, 0))
	occluder(Vector2(200, 180), Vector2(8, 8))
	flat_light(Vector2(60, 180), 1000.0, Light2D.SHADOW_FILTER_CONTACT, arg, 64.0)


# A tall wall (front face at x = 120) right next to a light of size arg at (100, 180): everything behind it is umbra, up to the wall's
# face; a sliver of light there is the leak at contact.
func scene_contact_wall(arg) -> void:
	white_floor()
	ambient(Color(0, 0, 0))
	occluder(Vector2(122, 180), Vector2(2, 140))
	flat_light(Vector2(100, 180), 1000.0, Light2D.SHADOW_FILTER_CONTACT, arg, 64.0)


# A wall whose end lies on the light's 45 degree diagonal (the end at (260, 160), the light at (200, 100)): the edge of its shadow runs
# along the line where one sector of the shadow map hands over to the next, so the penumbra has to cross it without a seam.
func scene_contact_seam(arg) -> void:
	white_floor()
	ambient(Color(0, 0, 0))
	occluder(Vector2(260, 260), Vector2(1, 100))
	flat_light(Vector2(200, 100), 1000.0, Light2D.SHADOW_FILTER_CONTACT, arg, 64.0)


# Looks: a room of walls and posts under two lights, the second one dim and warm. arg: the filter.
func scene_contact_looks(arg) -> void:
	floor_tiles()
	ambient(Color(0.2, 0.2, 0.26))
	occluder(Vector2(150, 90), Vector2(6, 50))
	occluder(Vector2(250, 220), Vector2(40, 6))
	occluder(Vector2(420, 120), Vector2(12, 12))
	occluder(Vector2(520, 250), Vector2(8, 40))
	occluder(Vector2(330, 110), Vector2(5, 5))
	var light := point_light(Vector2(90, 200), Color(1, 0.9, 0.7), 1.5, 7.0, 128)
	light.shadow_enabled = true
	light.shadow_color = Color(0, 0, 0, 0.85)
	light.shadow_filter = arg
	light.set("shadow_source_size", 12.0)
	var light2 := point_light(Vector2(460, 60), Color(0.6, 0.8, 1), 1.2, 6.0, 128)
	light2.shadow_enabled = true
	light2.shadow_color = Color(0, 0, 0, 0.85)
	light2.shadow_filter = arg
	light2.set("shadow_source_size", 6.0)


# A directional light has no distance to its source, so the contact filter is PCF13 there.
func scene_contact_directional(arg) -> void:
	floor_tiles()
	ambient(Color(0.2, 0.2, 0.25))
	occluder(Vector2(200, 150), Vector2(10, 30))
	occluder(Vector2(400, 220), Vector2(30, 10))
	var sun := DirectionalLight2D.new()
	sun.color = Color(1, 0.85, 0.6)
	sun.energy = 1.0
	sun.rotation = 0.6
	sun.shadow_enabled = true
	sun.shadow_filter = arg
	sun.shadow_color = Color(0, 0, 0, 0.8)
	root.add_child(sun)
