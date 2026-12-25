## Draws matte spheres lit by the sky's ambient light alone into a 960x540 viewport and saves the pictures to the folder
## after "--". With a second folder (the same pictures drawn by Forward+), it checks that the Compatibility renderer's
## sky ambient comes out alike, on surfaces that face several ways, under strongly coloured and evenly lit skies.
extends Node

const SIZE := Vector2i(960, 540)
const PATCH := 5 # Half size of a sampled square, in pixels.
# Allowed difference from Forward+, in 8-bit steps. Forward+ reads the roughest mipmap of its radiance map, the
# Compatibility renderer evaluates spherical harmonics, so they are not equal. A sun in the sky is the harder case.
const TOLERANCE := 14.0
const SUN_TOLERANCE := 30.0

# Each direction takes one of the colors as it is: the renderers only mean the same by a source_color uniform that
# the sky does no arithmetic with (the Compatibility sky shader works in sRGB).
const SKY_CODE := """shader_type sky;
uniform vec3 up : source_color;
uniform vec3 down : source_color;
uniform vec3 right : source_color;
uniform vec3 left : source_color;
uniform vec3 back : source_color;
uniform vec3 front : source_color;
uniform vec3 sun_color : source_color;
uniform bool sun = false;
void sky() {
	vec3 a = abs(EYEDIR);
	if (a.x > a.y && a.x > a.z) {
		COLOR = EYEDIR.x > 0.0 ? right : left;
	} else if (a.y > a.z) {
		COLOR = EYEDIR.y > 0.0 ? up : down;
	} else {
		COLOR = EYEDIR.z > 0.0 ? back : front;
	}
	if (sun && dot(EYEDIR, normalize(vec3(0.7, 0.6, 0.4))) > 0.94) {
		COLOR = sun_color;
	}
}"""

const COLOURED := {"up": Color(0.1, 0.2, 1.0), "down": Color(0.5, 0.35, 0.05), "right": Color(1.0, 0.05, 0.05),
		"left": Color(0.05, 0.9, 0.1), "back": Color(0.9, 0.1, 0.9), "front": Color(0.05, 0.6, 0.7)}
const EVEN := {"up": Color(0.75, 0.77, 0.8), "down": Color(0.55, 0.53, 0.5), "right": Color(0.65, 0.65, 0.65),
		"left": Color(0.65, 0.65, 0.65), "back": Color(0.65, 0.65, 0.65), "front": Color(0.65, 0.65, 0.65)}
const DIM := {"up": Color(0.05, 0.05, 0.1), "down": Color(0.02, 0.02, 0.02), "right": Color(0.1, 0.05, 0.05),
		"left": Color(0.05, 0.1, 0.05), "back": Color(0.05, 0.05, 0.05), "front": Color(0.05, 0.05, 0.05)}

# name -> the sky's colors, then Environment properties on top of the base; "size" is the radiance size, "sun" adds a sun.
const VARIANTS := {
	"coloured": [COLOURED, {}],
	"even": [EVEN, {}],
	"sun": [DIM, {"sun": true}],
	# Above 1: nothing on the way may clip or encode it.
	"bright": [COLOURED, {"background_energy_multiplier": 0.15, "gain": 4.0}],
	"rotated": [COLOURED, {"sky_rotation": Vector3(0.6, 1.9, 0.3)}],
	"mixed": [COLOURED, {"ambient_light_sky_contribution": 0.5, "ambient_light_color": Color(0.8, 0.8, 0.2)}],
	"size32": [COLOURED, {"size": Sky.RADIANCE_SIZE_32}],
	"size1024": [COLOURED, {"size": Sky.RADIANCE_SIZE_1024}],
	# The sky of "coloured" with its colors changed: the ambient light follows.
	"changed": [EVEN, {"reuse": true}],
}

var _viewport: SubViewport
var _world_environment: WorldEnvironment
var _camera: Camera3D
var _images := {}
var _failures := 0


func _ready() -> void:
	_build()
	var args := OS.get_cmdline_user_args()
	var out: String = args[0] if not args.is_empty() else "user://"
	var environments := {}
	for variant in VARIANTS:
		var settings: Dictionary = VARIANTS[variant][1]
		var environment: Environment = environments["coloured"] if settings.has("reuse") else _environment(settings)
		environments[variant] = environment
		var gain: float = settings.get("gain", 1.0)
		var material: ShaderMaterial = environment.sky.sky_material
		for side in VARIANTS[variant][0]:
			var color: Color = VARIANTS[variant][0][side]
			material.set_shader_parameter(side, Color(color.r * gain, color.g * gain, color.b * gain))
		_world_environment.environment = environment
		# The radiance cubemaps may take a frame for each mipmap.
		for i in 30:
			await RenderingServer.frame_post_draw
		var image := _viewport.get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(variant + ".png"))
		_images[variant] = image
	if args.size() > 1:
		_check(args[1])
		print("gl_sky_ambient: %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	get_tree().quit(1 if _failures > 0 else 0)


func _environment(p_settings: Dictionary) -> Environment:
	var sky_shader := Shader.new()
	sky_shader.code = SKY_CODE
	var sky_material := ShaderMaterial.new()
	sky_material.shader = sky_shader
	sky_material.set_shader_parameter("sun", p_settings.get("sun", false))
	sky_material.set_shader_parameter("sun_color", Color(4.0, 3.6, 3.0))
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.sky = Sky.new()
	environment.sky.sky_material = sky_material
	environment.sky.radiance_size = p_settings.get("size", Sky.RADIANCE_SIZE_256)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	# The ambient light alone.
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	for property in p_settings:
		if property not in ["size", "sun", "gain", "reuse"]:
			environment.set(property, p_settings[property])
	return environment


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)
	_world_environment = WorldEnvironment.new()
	_viewport.add_child(_world_environment)
	_camera = Camera3D.new()
	_camera.position = Vector3(0, 0, 7)
	_camera.fov = 50
	_viewport.add_child(_camera)
	_camera.make_current()

	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.5, 0.5, 0.5).linear_to_srgb()
	material.metallic_specular = 0.0
	material.roughness = 1.0
	# Three spheres, so that the outer ones show normals turned further to each side.
	for x in [-3.2, 0.0, 3.2]:
		var sphere := MeshInstance3D.new()
		sphere.mesh = SphereMesh.new()
		sphere.mesh.radius = 1.4
		sphere.mesh.height = 2.8
		sphere.material_override = material
		sphere.position = Vector3(x, 0, 0)
		_viewport.add_child(sphere)


func _patches() -> Dictionary:
	var patches := {}
	for x in [-3.2, 0.0, 3.2]:
		var at := {"centre": Vector3(0, 0, 1.4), "top": Vector3(0, 1.15, 0.8), "bottom": Vector3(0, -1.15, 0.8),
				"left": Vector3(-1.15, 0, 0.8), "right": Vector3(1.15, 0, 0.8)}
		for name in at:
			patches["%s%d" % [name, int(signf(x)) + 1]] = Vector2i(_camera.unproject_position(Vector3(x, 0, 0) + at[name]))
	return patches


func _mean(p_image: Image, p_at: Vector2i) -> Vector3:
	var sum := Vector3.ZERO
	for y in range(-PATCH, PATCH):
		for x in range(-PATCH, PATCH):
			var color := p_image.get_pixelv(p_at + Vector2i(x, y))
			sum += Vector3(color.r, color.g, color.b)
	return sum * (255.0 / (4 * PATCH * PATCH))


func _largest(p_vector: Vector3) -> float:
	return maxf(absf(p_vector.x), maxf(absf(p_vector.y), absf(p_vector.z)))


func _expect(p_ok: bool, p_what: String, p_value: float) -> void:
	print("%s %s (%.1f)" % ["ok  " if p_ok else "FAIL", p_what, p_value])
	if not p_ok:
		_failures += 1


func _check(p_reference: String) -> void:
	var patches := _patches()
	for variant in VARIANTS:
		var reference := Image.load_from_file(p_reference.path_join(variant + ".png"))
		var worst := 0.0
		var total := 0.0
		var worst_patch := ""
		for patch in patches:
			var difference := _largest(_mean(_images[variant], patches[patch]) - _mean(reference, patches[patch]))
			total += difference
			if difference > worst:
				worst = difference
				worst_patch = patch
		print("%s: mean difference %.1f" % [variant, total / patches.size()])
		_expect(worst <= (SUN_TOLERANCE if variant == "sun" else TOLERANCE), "%s as in Forward+, worst at %s" % [variant, worst_patch], worst)
	var changed := _largest(_mean(_images["changed"], patches["right1"]) - _mean(_images["coloured"], patches["right1"]))
	_expect(changed > 30.0, "the ambient light follows the sky", changed)
