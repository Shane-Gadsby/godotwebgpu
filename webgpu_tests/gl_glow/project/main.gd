## Draws one scene with glow under each setting in VARIANTS into a 960x540 viewport and saves the pictures to the folder
## after "--". In the Compatibility renderer it then checks that each setting changes the picture as it should. A second
## scene, one glowing ball, is drawn under HALOS; given a second folder with the Forward+ pictures, the Compatibility
## renderer also checks that the halo around the ball is the same as there.
extends Node

const SIZE := Vector2i(960, 540)

# Name -> Environment properties on top of the defaults (glow on, additive levels as Environment ships them).
const VARIANTS := {
	# Glow off, with the adjustments on so the frame still goes through the post pass.
	"off": {"glow_enabled": false, "adjustment_enabled": true},
	# Glow on but adding nothing: the same buffers and encoding as the others, to compare "no glow here" against.
	"none": {"glow_intensity": 0.0},
	"default": {},
	"no_levels": {"levels": []},
	"level1": {"levels": [1]},
	"level7": {"levels": [7]},
	"levels135": {"levels": [1, 3, 5]},
	"strength": {"glow_strength": 1.5},
	"add": {"glow_blend_mode": Environment.GLOW_BLEND_MODE_ADDITIVE},
	"softlight": {"glow_blend_mode": Environment.GLOW_BLEND_MODE_SOFTLIGHT},
	"replace": {"glow_blend_mode": Environment.GLOW_BLEND_MODE_REPLACE},
	"mix": {"glow_blend_mode": Environment.GLOW_BLEND_MODE_MIX, "glow_mix": 0.5},
	"map": {"map": true, "glow_map_strength": 1.0},
}

# Settings of the halo scene, on top of the defaults, and the emission energies each is drawn at.
const HALOS := {
	"default": {},
	"add": {"glow_blend_mode": Environment.GLOW_BLEND_MODE_ADDITIVE},
	"softlight": {"glow_blend_mode": Environment.GLOW_BLEND_MODE_SOFTLIGHT},
	"replace": {"glow_blend_mode": Environment.GLOW_BLEND_MODE_REPLACE},
	"mix": {"glow_blend_mode": Environment.GLOW_BLEND_MODE_MIX, "glow_mix": 0.5},
	"threshold05": {"glow_hdr_threshold": 0.5},
	"level2": {"levels": [2]},
	"level4": {"levels": [4]},
	# Levels 6 and 7 are a few texels across here, where Forward+ treats the edges differently (within 12 steps).
	"levels_1_to_5": {"levels": [1, 2, 3, 4, 5]},
}
const ENERGIES: Array[int] = [1, 4, 16]
# Distances from the ball's centre along the four axes, in pixels, all outside the ball (radius about 33).
const DISTANCES: Array[int] = [40, 44, 50, 58, 70, 85, 105, 135, 180, 250]
# In 8-bit steps.
const HALO_TOLERANCE := 8

var _viewport: SubViewport
var _scene: Node3D
var _world_environment: WorldEnvironment
var _images := {}
var _failures := 0


func _ready() -> void:
	_build()
	var args := OS.get_cmdline_user_args()
	var out := args[0] if not args.is_empty() else "user://"
	for variant in VARIANTS:
		_images[variant] = await _draw(_environment(VARIANTS[variant]), out.path_join(variant + ".png"))
	if RenderingServer.get_current_rendering_method() == "gl_compatibility":
		_check()
	await _halos(out, args[1] if args.size() > 1 else "")
	print("gl_glow: %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	get_tree().quit(1 if _failures > 0 else 0)


func _draw(p_environment: Environment, p_path: String) -> Image:
	_world_environment.environment = p_environment
	for i in 4:
		await RenderingServer.frame_post_draw
	var image := _viewport.get_texture().get_image()
	image.convert(Image.FORMAT_RGB8)
	image.save_png(p_path)
	return image


func _halos(p_out: String, p_reference: String) -> void:
	_scene.hide()
	var mesh := SphereMesh.new()
	mesh.radius = 0.5
	mesh.height = 1.0
	var material := StandardMaterial3D.new()
	material.albedo_color = Color.BLACK
	material.metallic_specular = 0.0
	material.emission_enabled = true
	material.emission = Color(1.0, 0.6, 0.3)
	mesh.material = material
	var ball := MeshInstance3D.new()
	ball.mesh = mesh
	_viewport.add_child(ball)
	var centre := SIZE / 2
	for halo in HALOS:
		for energy in ENERGIES:
			material.emission_energy_multiplier = energy
			var environment := _environment(HALOS[halo])
			environment.background_color = Color(0.1, 0.1, 0.12)
			environment.glow_intensity = 0.3
			var name := "halo_%s_%d.png" % [halo, energy]
			var image := await _draw(environment, p_out.path_join(name))
			if p_reference.is_empty():
				continue
			var reference := Image.load_from_file(p_reference.path_join(name))
			reference.convert(Image.FORMAT_RGB8)
			var worst := 0
			for distance in DISTANCES:
				for direction: Vector2i in [Vector2i.LEFT, Vector2i.RIGHT, Vector2i.UP, Vector2i.DOWN]:
					var point := centre + direction * distance
					if point.x < 0 or point.y < 0 or point.x >= SIZE.x or point.y >= SIZE.y:
						continue
					var a := image.get_pixelv(point)
					var b := reference.get_pixelv(point)
					worst = maxi(worst, roundi(maxf(maxf(absf(a.r - b.r), absf(a.g - b.g)), absf(a.b - b.b)) * 255.0))
			_expect(worst <= HALO_TOLERANCE, "halo %s at energy %d as Forward+" % [halo, energy], worst)


func _environment(p_settings: Dictionary) -> Environment:
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.02, 0.02, 0.03)
	environment.glow_enabled = true
	environment.glow_intensity = 0.8
	for property in p_settings:
		if property == "levels":
			for i in 7:
				environment.set_glow_level(i, 1.0 if (i + 1) in p_settings[property] else 0.0)
		elif property == "map":
			var map := Image.create_empty(64, 32, false, Image.FORMAT_RGB8)
			map.fill_rect(Rect2i(32, 0, 32, 32), Color.WHITE)
			environment.glow_map = ImageTexture.create_from_image(map)
		else:
			environment.set(property, p_settings[property])
	return environment


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)
	_world_environment = WorldEnvironment.new()
	_viewport.add_child(_world_environment)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 0, 10)
	camera.fov = 45
	_viewport.add_child(camera)
	_scene = Node3D.new()
	_viewport.add_child(_scene)

	# A grey wall for the blend modes to act on, and small lamps of a few colours and brightnesses in front of it.
	var wall := _box(Vector3(5, 6, 0.1), Color(0.35, 0.3, 0.25), 0.0)
	wall.position = Vector3(3.5, 0, -0.5)
	var lamps := [
		[Vector3(-5, 2, 0), Color(1, 1, 1), 6.0],
		[Vector3(-2, -1.5, 0), Color(1, 0.4, 0.1), 5.0],
		[Vector3(1.5, 1.2, 0), Color(0.2, 0.5, 1), 5.0],
		[Vector3(4, -1.5, 0), Color(0.3, 1, 0.3), 3.0],
	]
	for lamp in lamps:
		_box(Vector3(0.5, 0.5, 0.1), lamp[1], lamp[2]).position = lamp[0]


func _box(p_size: Vector3, p_color: Color, p_energy: float) -> MeshInstance3D:
	var mesh := BoxMesh.new()
	mesh.size = p_size
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.albedo_color = p_color if p_energy == 0.0 else Color(p_color.r * p_energy, p_color.g * p_energy, p_color.b * p_energy)
	mesh.material = material
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	_scene.add_child(instance)
	return instance


# Mean absolute difference per channel, in 8-bit steps, over a region.
func _difference(p_a: String, p_b: String, p_region := Rect2i(Vector2i.ZERO, SIZE)) -> float:
	var a: PackedByteArray = _images[p_a].get_region(p_region).get_data()
	var b: PackedByteArray = _images[p_b].get_region(p_region).get_data()
	var sum := 0
	for i in a.size():
		sum += absi(a[i] - b[i])
	return float(sum) / a.size()


func _expect(p_ok: bool, p_what: String, p_value: float) -> void:
	print("%s %s (%.3f)" % ["ok  " if p_ok else "FAIL", p_what, p_value])
	if not p_ok:
		_failures += 1


func _differs(p_a: String, p_b: String) -> void:
	var value := _difference(p_a, p_b)
	_expect(value > 0.1, "%s differs from %s" % [p_a, p_b], value)


func _same(p_a: String, p_b: String, p_region := Rect2i(Vector2i.ZERO, SIZE)) -> void:
	var value := _difference(p_a, p_b, p_region)
	_expect(value < 0.05, "%s matches %s" % [p_a, p_b], value)


func _check() -> void:
	_differs("default", "off")
	_same("no_levels", "none")
	_differs("level1", "default")
	_differs("level7", "level1")
	_differs("levels135", "default")
	_differs("strength", "default")
	_differs("add", "default")
	_differs("softlight", "default")
	_differs("replace", "default")
	_differs("mix", "default")
	# The map is black on its left half: no glow there, the glow as before on the right.
	_differs("map", "default")
	_same("map", "none", Rect2i(0, 0, SIZE.x / 2 - 16, SIZE.y))
	_same("map", "default", Rect2i(SIZE.x / 2 + 16, 0, SIZE.x / 2 - 16, SIZE.y))
	# A coarser level spreads further: around the white lamp, far from it, only level 7 still lights the sky.
	var far := Rect2i(100, 240, 100, 60)
	var spread_fine := _difference("level1", "no_levels", far)
	var spread_coarse := _difference("level7", "no_levels", far)
	_expect(spread_coarse > spread_fine + 0.5, "level 7 reaches further than level 1", spread_coarse - spread_fine)
