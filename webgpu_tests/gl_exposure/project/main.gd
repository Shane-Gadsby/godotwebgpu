## Draws emissive, lit, mirroring and matte objects under a sky into a 960x540 viewport at several camera exposures and
## saves the pictures to the folder after "--". With a second folder (the same pictures drawn by Forward+), it checks
## that the Compatibility renderer's exposure normalization of emission, sky reflections and sky ambient comes out
## alike. With use_physical_light_units on (run.sh writes override.cfg), the physical units variants are drawn.
extends Node

const SIZE := Vector2i(960, 540)
const PATCH := 5 # Half size of a sampled square, in pixels.
const TOLERANCE := 4.0 # Allowed difference from Forward+, in 8-bit steps.

const SKY_CODE := """shader_type sky;
uniform float level = 0.04;
void sky() {
	COLOR = vec3(level);
}"""

# name -> the camera attributes: [kind, exposure multiplier]. "changed" keeps the previous sky and changes the
# exposure under it, so that its radiance is not drawn again.
const VARIANTS := {
	"none": [""],
	"x1": ["practical", 1.0],
	"x05": ["practical", 0.5],
	"x2": ["practical", 2.0],
	"x4": ["practical", 4.0],
	"changed": ["practical", 1.5, true],
}
const PHYSICAL_VARIANTS := {
	"none": [""],
	"practical": ["practical", 1.0],
	"practical_x2": ["practical", 2.0],
	"practical_changed": ["practical", 1.0, true],
	"physical": ["physical", 1.0],
}
const OBJECTS := ["emissive", "lit", "mirror", "matte"]

var _viewport: SubViewport
var _world_environment: WorldEnvironment
var _camera: Camera3D
var _physical := false
var _images := {}
var _failures := 0


func _ready() -> void:
	_physical = ProjectSettings.get_setting("rendering/lights_and_shadows/use_physical_light_units")
	_build()
	var args := OS.get_cmdline_user_args()
	var out: String = args[0] if not args.is_empty() else "user://"
	var variants: Dictionary = PHYSICAL_VARIANTS if _physical else VARIANTS
	for variant: String in variants:
		var settings: Array = variants[variant]
		if settings.size() < 3:
			_world_environment.environment = _environment()
		_world_environment.camera_attributes = _attributes(settings)
		for i in 30:
			await RenderingServer.frame_post_draw
		var image := _viewport.get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(variant + ".png"))
		_images[variant] = image
	if args.size() > 1:
		_check(args[1], variants)
		print("gl_exposure%s: %s" % [" (physical units)" if _physical else "", "PASS" if _failures == 0 else "FAIL (%d)" % _failures])
	get_tree().quit(1 if _failures > 0 else 0)


func _environment() -> Environment:
	var sky_shader := Shader.new()
	sky_shader.code = SKY_CODE
	var sky_material := ShaderMaterial.new()
	sky_material.shader = sky_shader
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.sky = Sky.new()
	environment.sky.sky_material = sky_material
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	return environment


func _attributes(p_settings: Array) -> CameraAttributes:
	if p_settings[0] == "":
		return null
	var attributes: CameraAttributes
	if p_settings[0] == "physical":
		# About the exposure of the practical attributes at ISO 100, so that nothing clips.
		attributes = CameraAttributesPhysical.new()
	else:
		attributes = CameraAttributesPractical.new()
	attributes.exposure_multiplier = p_settings[1]
	return attributes


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)
	_world_environment = WorldEnvironment.new()
	_viewport.add_child(_world_environment)
	_camera = Camera3D.new()
	_camera.position = Vector3(0, 0, 10)
	_camera.fov = 50
	_viewport.add_child(_camera)
	_camera.make_current()

	var light := DirectionalLight3D.new()
	light.sky_mode = DirectionalLight3D.SKY_MODE_LIGHT_ONLY
	light.rotation = Vector3(-0.6, 0.4, 0)
	if _physical:
		light.light_intensity_lux = 6000.0
	else:
		light.light_energy = 0.15
	_viewport.add_child(light)

	for i in OBJECTS.size():
		var object := MeshInstance3D.new()
		object.position = Vector3((i - 1.5) * 2.0, 0, 0)
		var material := StandardMaterial3D.new()
		material.metallic_specular = 0.0
		material.roughness = 1.0
		match OBJECTS[i]:
			"emissive":
				material.albedo_color = Color.BLACK
				material.emission_enabled = true
				if _physical:
					material.emission = Color.WHITE
					material.emission_intensity = 4600.0
				else:
					material.emission = Color(0.15, 0.15, 0.15).linear_to_srgb()
			"lit":
				material.albedo_color = Color(0.5, 0.5, 0.5).linear_to_srgb()
			"mirror":
				material.metallic = 1.0
				material.roughness = 0.2
			"matte":
				material.albedo_color = Color(0.9, 0.9, 0.9).linear_to_srgb()
				object.layers = 2
		if OBJECTS[i] == "emissive" or OBJECTS[i] == "lit":
			object.mesh = BoxMesh.new()
			object.mesh.size = Vector3(1.4, 1.4, 1.4)
		else:
			object.mesh = SphereMesh.new()
			object.mesh.radius = 0.75
			object.mesh.height = 1.5
		object.material_override = material
		_viewport.add_child(object)
	light.light_cull_mask = 1


func _patches() -> Dictionary:
	var patches := {"sky": Vector2i(40, 40)}
	for i in OBJECTS.size():
		patches[OBJECTS[i]] = Vector2i(_camera.unproject_position(Vector3((i - 1.5) * 2.0, 0, 0.75)))
	return patches


func _mean(p_image: Image, p_at: Vector2i) -> Vector3:
	var sum := Vector3.ZERO
	for y in range(-PATCH, PATCH):
		for x in range(-PATCH, PATCH):
			var color := p_image.get_pixelv(p_at + Vector2i(x, y))
			sum += Vector3(color.r, color.g, color.b)
	return sum * (255.0 / (4 * PATCH * PATCH))


func _check(p_reference: String, p_variants: Dictionary) -> void:
	var patches := _patches()
	for variant: String in p_variants:
		var reference := Image.load_from_file(p_reference.path_join(variant + ".png"))
		for patch: String in patches:
			var got := _mean(_images[variant], patches[patch])
			var want := _mean(reference, patches[patch])
			var difference := maxf(absf(got.x - want.x), maxf(absf(got.y - want.y), absf(got.z - want.z)))
			var ok := difference <= TOLERANCE
			print("%s %s %s: %d, Forward+ %d" % ["ok  " if ok else "FAIL", variant, patch, roundi(got.x), roundi(want.x)])
			if not ok:
				_failures += 1
