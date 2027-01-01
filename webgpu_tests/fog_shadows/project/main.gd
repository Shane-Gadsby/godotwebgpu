## Draws volumetric fog lit by one shadowed light at a time, and checks that fog behind an occluder goes dark and fog
## with nothing in the way keeps its light (board task 1022). The first variants draw no shadow, so the shadow atlases
## only appear after the fog has been drawing, which is where the fog used to lose its shadows for good. Run with the
## folder to save the pictures in after "--".
extends Node3D

const PATCH := 8 # Half size of a sampled square, in pixels.
const FRAMES := 40 # For temporal reprojection to settle, and for shaders to compile.

# name -> [light, shadows, occluder, unshaded surfaces]
const VARIANTS := {
	"dark": ["none", false, false, false],
	"omni_open": ["omni", false, false, false],
	"omni_box": ["omni", false, true, false],
	"omni_open_sh": ["omni", true, false, false],
	"omni_box_sh": ["omni", true, true, false],
	"spot_open": ["spot", false, false, false],
	"spot": ["spot", false, true, false],
	"spot_open_sh": ["spot", true, false, false],
	"spot_sh": ["spot", true, true, false],
	"sun_open": ["sun", false, false, false],
	"sun": ["sun", false, true, false],
	"sun_open_sh": ["sun", true, false, false],
	"sun_sh": ["sun", true, true, false],
	"sun_unshaded": ["sun", false, true, true],
	"sun_unshaded_sh": ["sun", true, true, true],
}

# [shadowed variant, unshadowed variant, screen point, lowest part of the light left, highest].
const CHECKS := [
	["omni_box_sh", "omni_box", Vector2i(300, 270), 0.0, 0.15],
	["omni_box_sh", "omni_box", Vector2i(660, 270), 0.0, 0.15],
	["spot_sh", "spot", Vector2i(480, 350), 0.0, 0.35],
	["sun_sh", "sun", Vector2i(480, 350), 0.0, 0.35],
	["sun_unshaded_sh", "sun_unshaded", Vector2i(480, 350), 0.0, 0.35],
	["omni_open_sh", "omni_open", Vector2i(300, 270), 0.85, 1.1],
	["spot_open_sh", "spot_open", Vector2i(480, 350), 0.85, 1.1],
	["sun_open_sh", "sun_open", Vector2i(480, 350), 0.85, 1.1],
]

var _lights := {}
var _occluders := {}
var _materials: Array[StandardMaterial3D] = []


func _mesh(parent: Node3D, size: Vector3, at: Vector3) -> void:
	var instance := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = size
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.05, 0.05, 0.05)
	_materials.append(material)
	box.material = material
	instance.mesh = box
	instance.position = at
	instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_DOUBLE_SIDED
	parent.add_child(instance)


func _occluder(light: String) -> Node3D:
	var group := Node3D.new()
	add_child(group)
	_occluders[light] = group
	return group


func _build() -> void:
	var camera := Camera3D.new()
	add_child(camera)
	camera.position = Vector3(0, 4, 9)
	camera.look_at(Vector3(0, 1.5, 0))
	_mesh(self, Vector3(30, 0.2, 30), Vector3(0, -0.1, 0))

	# A closed box around the omni light, a plate under the spot and a roof over the whole view under the sun.
	var box := _occluder("omni")
	for axis in 3:
		for side in [-1.0, 1.0]:
			var size := Vector3(2.2, 2.2, 2.2)
			size[axis] = 0.2
			var at := Vector3(0, 1.5, 0)
			at[axis] += side
			_mesh(box, size, at)
	_mesh(_occluder("spot"), Vector3(4, 0.2, 4), Vector3(0, 3.0, 0))
	_mesh(_occluder("sun"), Vector3(60, 0.2, 60), Vector3(0, 6, 0))

	var omni := OmniLight3D.new()
	omni.position = Vector3(0, 1.5, 0)
	omni.omni_range = 8
	omni.light_energy = 3
	var spot := SpotLight3D.new()
	spot.position = Vector3(0, 5, 0)
	spot.rotation_degrees.x = -90
	spot.spot_range = 8
	spot.spot_angle = 40
	spot.light_energy = 6
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees.x = -90
	_lights = {"omni": omni, "spot": spot, "sun": sun}
	for light in _lights.values():
		add_child(light)
		light.light_volumetric_fog_energy = 4.0

	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color.BLACK
	environment.volumetric_fog_enabled = true
	environment.volumetric_fog_density = 0.05
	environment.volumetric_fog_length = 24
	var world := WorldEnvironment.new()
	world.environment = environment
	add_child(world)


func _value(image: Image, at: Vector2i) -> float:
	var sum := 0.0
	for y in range(at.y - PATCH, at.y + PATCH):
		for x in range(at.x - PATCH, at.x + PATCH):
			sum += image.get_pixel(x, y).r
	return sum * 255.0 / (4 * PATCH * PATCH)


func _ready() -> void:
	_build()
	var args := OS.get_cmdline_user_args()
	var out: String = args[0] if not args.is_empty() else "user://"
	var images := {}
	for variant in VARIANTS:
		var settings: Array = VARIANTS[variant]
		for name in _lights:
			_lights[name].visible = name == settings[0]
			_lights[name].shadow_enabled = settings[1]
		for name in _occluders:
			_occluders[name].visible = settings[2] and name == settings[0]
		for material in _materials:
			material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED if settings[3] else BaseMaterial3D.SHADING_MODE_PER_PIXEL
		for i in FRAMES:
			await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(variant + ".png"))
		images[variant] = image

	var failures := 0
	for check in CHECKS:
		var at: Vector2i = check[2]
		var dark := _value(images["dark"], at)
		var lit := _value(images[check[1]], at) - dark
		var left := _value(images[check[0]], at) - dark
		var part := left / maxf(lit, 0.001)
		# A point the light barely reaches would pass or fail on noise.
		var ok: bool = lit > 8.0 and part >= check[3] and part <= check[4]
		print("%s %s at %s: %.2f of %.1f levels left (want %.2f to %.2f)" % ["ok  " if ok else "FAIL", check[0], at, part, lit, check[3], check[4]])
		failures += 0 if ok else 1
	print("fog_shadows: %d of %d checks failed" % [failures, CHECKS.size()])
	get_tree().quit(1 if failures > 0 else 0)
