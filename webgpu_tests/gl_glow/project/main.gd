## Draws one scene with glow under each setting in VARIANTS into a 960x540 viewport and saves the pictures to the folder
## after "--". In the Compatibility renderer it then checks that each setting changes the picture as it should.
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

var _viewport: SubViewport
var _world_environment: WorldEnvironment
var _images := {}
var _failures := 0


func _ready() -> void:
	_build()
	var out := OS.get_cmdline_user_args()[0] if not OS.get_cmdline_user_args().is_empty() else "user://"
	for variant in VARIANTS:
		_world_environment.environment = _environment(VARIANTS[variant])
		for i in 4:
			await RenderingServer.frame_post_draw
		var image := _viewport.get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(variant + ".png"))
		_images[variant] = image
	if RenderingServer.get_current_rendering_method() == "gl_compatibility":
		_check()
	print("gl_glow: %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	get_tree().quit(1 if _failures > 0 else 0)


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
	_viewport.add_child(instance)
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
