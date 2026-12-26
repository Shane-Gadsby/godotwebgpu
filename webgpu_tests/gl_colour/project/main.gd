## Draws plain color backgrounds, sky shaders, the built-in sky materials, dark gradients and emissive materials into a 960x540 viewport and
## saves the pictures to the folder after "--". With a second folder (the same pictures drawn by Forward+), it checks that
## the Compatibility renderer gives the same colors.
extends Node

const SIZE := Vector2i(960, 540)
const PATCH := 4 # Half size of a sampled square, in pixels.
const COLUMNS := 12
const ROWS := 5

# name -> [allowed difference from Forward+ in 8-bit steps, background, Environment properties].
# Forward+ dithers nothing here; 3 steps covers the two renderers' rounding and the Compatibility renderer's
# sRGB approximation. Textures are filtered before they are decoded, so their columns are sampled away from the edges.
var _variants := {
	"bg_e05": [2.0, "color", {"tonemap_exposure": 0.5}],
	"bg_e1": [2.0, "color", {}],
	"bg_e2": [2.0, "color", {"tonemap_exposure": 2.0}],
	"bg_energy": [2.0, "color", {"background_energy_multiplier": 2.0}],
	"bg_aces_e2": [3.0, "color", {"tonemap_mode": Environment.TONE_MAPPER_ACES, "tonemap_exposure": 2.0}],
	# A glow too weak to see moves the exposure to the post pass.
	"bg_post_e2": [2.0, "color", {"tonemap_exposure": 2.0, "background_energy_multiplier": 0.75, "glow_enabled": true,
			"glow_intensity": 0.0, "glow_strength": 0.0, "glow_bloom": 0.0}],
	"bg_dark": [2.0, "dark_color", {}],
	# White balance has no CPU path: a pass draws it.
	"bg_white_balance": [3.0, "color", {"camera_white_balance": 4000.0}],
	"bg_fog_e2": [2.0, "color", {"tonemap_exposure": 2.0, "fog_enabled": true, "fog_sky_affect": 0.5, "fog_light_color": Color(0.4, 0.5, 0.6)}],
	"sky_literal": [3.0, "literal", {}],
	"sky_literal_e2": [3.0, "literal", {"tonemap_exposure": 2.0, "background_energy_multiplier": 0.5}],
	"sky_uniform": [3.0, "uniform", {}],
	"sky_texture": [3.0, "texture", {}],
	"sky_texture_hdr": [3.0, "texture_hdr", {}],
	"sky_dark": [3.0, "dark_sky", {}],
	"procedural": [3.0, "procedural", {}],
	"procedural_e05": [3.0, "procedural", {"tonemap_exposure": 0.5}],
	# Energies above 1, which an sRGB-encoded sum would overshoot.
	"procedural_bright": [3.0, "procedural_bright", {"tonemap_exposure": 0.5}],
	"panorama": [3.0, "panorama", {}],
	"panorama_hdr": [3.0, "panorama_hdr", {}],
	"physical": [3.0, "physical", {}],
	"fog_sun": [3.0, "literal", {"fog_enabled": true, "fog_sky_affect": 0.5, "fog_sun_scatter": 1.0, "fog_light_color": Color(0.4, 0.5, 0.6)}],
	"gradient_dark": [2.0, "gradient", {}],
	# Emission (task 969). The low exposure shows the values above 1 that the others clip.
	"emission": [3.0, "emission", {}],
	"emission_low_exposure": [3.0, "emission", {"tonemap_exposure": 0.125}],
	"emission_aces": [3.0, "emission", {"tonemap_mode": Environment.TONE_MAPPER_ACES, "tonemap_exposure": 0.5}],
	"emission_refraction": [3.0, "emission_refraction", {}],
}

var _viewport: SubViewport
var _world_environment: WorldEnvironment
var _quad: MeshInstance3D
var _sun: DirectionalLight3D
var _emitters: Node3D
var _refractors: Node3D
var _images := {}
var _failures := 0


func _ready() -> void:
	_build()
	var args := OS.get_cmdline_user_args()
	var out: String = args[0] if not args.is_empty() else "user://"
	for variant in _variants:
		var settings: Array = _variants[variant]
		_quad.visible = settings[1] == "gradient"
		_emitters.visible = settings[1] == "emission"
		_refractors.visible = settings[1] == "emission_refraction"
		_world_environment.environment = _environment(settings[1], settings[2])
		for i in 8:
			await RenderingServer.frame_post_draw
		var image := _viewport.get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(variant + ".png"))
		_images[variant] = image
	if args.size() > 1:
		_check(args[1])
		print("gl_colour: %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	get_tree().quit(1 if _failures > 0 else 0)


# Four flat bands, so that a patch in the middle of one is not filtered across an edge.
func _bands(p_format: Image.Format, p_colors: Array) -> ImageTexture:
	var image := Image.create_empty(64, 4, false, p_format)
	for x in 64:
		for y in 4:
			image.set_pixel(x, y, p_colors[x * p_colors.size() / 64])
	return ImageTexture.create_from_image(image)


func _shader(p_code: String) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = "shader_type sky;\n" + p_code
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


func _environment(p_background: String, p_settings: Dictionary) -> Environment:
	var environment := Environment.new()
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	environment.background_mode = Environment.BG_SKY
	environment.sky = Sky.new()
	_sun.light_energy = 1.0
	var ldr := [Color(0.08, 0.04, 0.02), Color(0.25, 0.3, 0.5), Color(0.5, 0.5, 0.5), Color(0.9, 0.7, 0.3)]
	var hdr := [Color(0.01, 0.005, 0.02), Color(0.2, 0.1, 0.05), Color(0.6, 0.5, 0.4), Color(1.6, 1.0, 0.7)]
	match p_background:
		"emission":
			environment.background_mode = Environment.BG_COLOR
			environment.background_color = Color(0, 0, 0)
		"color", "dark_color", "gradient", "emission_refraction":
			environment.background_mode = Environment.BG_COLOR
			environment.background_color = Color(0.5, 0.35, 0.15) if p_background != "dark_color" and p_background != "gradient" else Color(0.06, 0.035, 0.02)
		"literal":
			environment.sky.sky_material = _shader("void sky() { COLOR = floor(SCREEN_UV.x * 12.0) / 12.0 * vec3(1.0, 0.7, 0.4) + vec3(0.02); }")
		"dark_sky":
			environment.sky.sky_material = _shader("void sky() { COLOR = floor(SCREEN_UV.x * 12.0) * vec3(0.001, 0.0008, 0.0012); }")
		"uniform":
			var material := _shader("""uniform vec3 near_color : source_color;
uniform vec4 far_color : source_color = vec4(0.9, 0.3, 0.1, 1.0);
uniform vec3 list[2] : source_color;
void sky() { COLOR = SCREEN_UV.y < 0.5 ? mix(near_color, far_color.rgb, floor(SCREEN_UV.x * 12.0) / 11.0) : list[SCREEN_UV.x < 0.5 ? 0 : 1]; }""")
			material.set_shader_parameter("near_color", Color(0.1, 0.4, 0.8))
			material.set_shader_parameter("list", PackedColorArray([Color(0.3, 0.6, 0.2), Color(0.7, 0.2, 0.5)]))
			environment.sky.sky_material = material
		"texture", "texture_hdr":
			var material := _shader("""uniform sampler2D bands : source_color, filter_nearest, repeat_disable;
uniform sampler2D data : filter_nearest, repeat_disable;
vec3 fetch(sampler2D s, vec2 uv) { return texture(s, uv).rgb; }
void sky() {
	vec2 uv = vec2(SCREEN_UV.x, 0.5);
	if (SCREEN_UV.y < 0.25) {
		COLOR = texture(bands, uv).rgb;
	} else if (SCREEN_UV.y < 0.5) {
		COLOR = textureLod(bands, uv, 0.0).rgb * 0.5;
	} else if (SCREEN_UV.y < 0.625) {
		COLOR = texelFetch(bands, ivec2(int(uv.x * 64.0), 1), 0).rgb;
	} else if (SCREEN_UV.y < 0.75) {
		// A function takes a source_color sampler and another one.
		COLOR = SCREEN_UV.x < 0.5 ? fetch(bands, uv) : fetch(data, uv);
	} else {
		COLOR = texture(data, uv).rgb;
	}
}""")
			var bands := _bands(Image.FORMAT_RGB8, ldr) if p_background == "texture" else _bands(Image.FORMAT_RGBH, hdr)
			material.set_shader_parameter("bands", bands)
			material.set_shader_parameter("data", _bands(Image.FORMAT_RGB8, ldr))
			environment.sky.sky_material = material
		"procedural", "procedural_bright":
			var material := ProceduralSkyMaterial.new()
			material.use_debanding = false
			if p_background == "procedural_bright":
				material.sky_energy_multiplier = 2.0
				_sun.light_energy = 3.0
			environment.sky.sky_material = material
		"panorama", "panorama_hdr":
			var material := PanoramaSkyMaterial.new()
			material.filter = false
			material.panorama = _bands(Image.FORMAT_RGB8, ldr + ldr + ldr + ldr) if p_background == "panorama" else _bands(Image.FORMAT_RGBH, hdr + hdr + hdr + hdr)
			environment.sky.sky_material = material
		"physical":
			var material := PhysicalSkyMaterial.new()
			material.use_debanding = false
			environment.sky.sky_material = material
	var attributes: CameraAttributesPractical = null
	for property in p_settings:
		if property == "camera_white_balance":
			attributes = CameraAttributesPractical.new()
			attributes.white_balance_temperature = p_settings[property]
		else:
			environment.set(property, p_settings[property])
	_world_environment.camera_attributes = attributes
	return environment


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)
	_world_environment = WorldEnvironment.new()
	_viewport.add_child(_world_environment)
	var camera := Camera3D.new()
	camera.fov = 70
	camera.rotation_degrees = Vector3(8, 0, 0)
	_viewport.add_child(camera)
	camera.make_current()

	_sun = DirectionalLight3D.new()
	_sun.rotation_degrees = Vector3(-25, 160, 0)
	_sun.light_color = Color(1.0, 0.8, 0.6)
	_viewport.add_child(_sun)

	# A dark gradient across the view, 0 to 0.12 sRGB, through the scene shader.
	var gradient := Gradient.new()
	gradient.set_color(0, Color(0, 0, 0))
	gradient.set_color(1, Color(0.12, 0.1, 0.14))
	var texture := GradientTexture2D.new()
	texture.gradient = gradient
	texture.width = 960
	texture.height = 4
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.albedo_texture = texture
	material.texture_repeat = false
	_quad = MeshInstance3D.new()
	_quad.mesh = QuadMesh.new()
	var height := 2.0 * 4.0 * tan(deg_to_rad(35.0))
	_quad.mesh.size = Vector2(height * SIZE.x / SIZE.y, height)
	_quad.material_override = material
	camera.add_child(_quad)
	_quad.position = Vector3(0, 0, -4)

	_emitters = _cells(camera, _emitter)
	_refractors = _cells(camera, _refractor)


# One quad over each of the patches _check() samples.
func _cells(p_camera: Camera3D, p_material: Callable) -> Node3D:
	var cells := Node3D.new()
	p_camera.add_child(cells)
	var height := 2.0 * 4.0 * tan(deg_to_rad(35.0))
	var cell := Vector2(height * SIZE.x / SIZE.y / COLUMNS, height / ROWS)
	var mesh := QuadMesh.new()
	mesh.size = cell * 0.8
	for row in ROWS:
		for column in COLUMNS:
			var quad := MeshInstance3D.new()
			quad.mesh = mesh
			quad.material_override = p_material.call(row, column)
			cells.add_child(quad)
			quad.position = Vector3((column + 0.5 - COLUMNS * 0.5) * cell.x, (ROWS * 0.5 - row - 0.5) * cell.y, -4)
	return cells


func _solid(p_color: Color) -> ImageTexture:
	var image := Image.create_empty(4, 4, false, Image.FORMAT_RGB8)
	image.fill(p_color)
	return ImageTexture.create_from_image(image)


# A material with no light response, so that the pixel is its emission alone.
func _emissive(p_material: BaseMaterial3D, p_color: Color, p_energy: float) -> BaseMaterial3D:
	p_material.albedo_color = Color(0, 0, 0)
	p_material.metallic_specular = 0.0
	p_material.specular_mode = BaseMaterial3D.SPECULAR_DISABLED
	p_material.emission_enabled = true
	p_material.emission = p_color
	p_material.emission_energy_multiplier = p_energy
	return p_material


# Rows: a color; a color added to a texture; a color times a texture; a dim color in an ORMMaterial3D; a spatial shader
# that says its EMISSION is linear. Columns: the energy.
func _emitter(p_row: int, p_column: int) -> Material:
	var energy: float = [0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 8.0, 12.0, 16.0][p_column]
	match p_row:
		0:
			return _emissive(StandardMaterial3D.new(), Color(0.8, 0.5, 0.25), energy)
		1:
			var material := _emissive(StandardMaterial3D.new(), Color(0.3, 0.2, 0.1), energy)
			material.emission_texture = _solid(Color(0.1, 0.3, 0.5))
			return material
		2:
			var material := _emissive(StandardMaterial3D.new(), Color(0.9, 0.7, 0.5), energy)
			material.emission_operator = BaseMaterial3D.EMISSION_OP_MULTIPLY
			material.emission_texture = _solid(Color(0.5, 0.6, 0.7))
			return material
		3:
			return _emissive(ORMMaterial3D.new(), Color(0.2, 0.12, 0.06), energy * 2.0)
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode emission_linear, specular_disabled;
uniform float energy;
void fragment() {
	ALBEDO = vec3(0.0);
	SPECULAR = 0.0;
	EMISSION = vec3(0.2, 0.1, 0.05) * energy;
}
"""
	var material := ShaderMaterial.new()
	material.shader = shader
	material.set_shader_parameter("energy", energy)
	return material


# Emission added to what refraction reads from the screen.
func _refractor(p_row: int, p_column: int) -> Material:
	var material := _emissive(StandardMaterial3D.new(), Color(0.1 * p_row, 0.3, 0.6), 0.25 * (p_column + 1))
	material.albedo_color = Color(0, 0, 0, 0.5)
	# The sharp screen: a rough refractor reads a blurred level of it, which the two renderers filter differently.
	material.roughness = 0.0
	material.refraction_enabled = true
	material.refraction_scale = 0.0
	# The last row refracts with no emission of its own.
	material.emission_enabled = p_row < ROWS - 1
	return material


func _mean(p_image: Image, p_at: Vector2i) -> Vector3:
	var sum := Vector3.ZERO
	for y in range(-PATCH, PATCH):
		for x in range(-PATCH, PATCH):
			var color := p_image.get_pixelv(p_at + Vector2i(x, y))
			sum += Vector3(color.r, color.g, color.b)
	return sum * (255.0 / (4 * PATCH * PATCH))


func _check(p_reference: String) -> void:
	for variant in _variants:
		var reference := Image.load_from_file(p_reference.path_join(variant + ".png"))
		var worst := 0.0
		var at := ""
		for row in ROWS:
			for column in COLUMNS:
				var point := Vector2i((column * 2 + 1) * SIZE.x / (COLUMNS * 2), (row * 2 + 1) * SIZE.y / (ROWS * 2))
				var ours := _mean(_images[variant], point)
				var theirs := _mean(reference, point)
				var difference := (ours - theirs).abs()
				var largest := maxf(difference.x, maxf(difference.y, difference.z))
				if largest > worst:
					worst = largest
					at = "%d,%d: %d,%d,%d, Forward+ %d,%d,%d" % [point.x, point.y, roundi(ours.x), roundi(ours.y), roundi(ours.z),
							roundi(theirs.x), roundi(theirs.y), roundi(theirs.z)]
		var ok: bool = worst <= _variants[variant][0]
		print("%s %s as in Forward+ (%.1f%s)" % ["ok  " if ok else "FAIL", variant, worst, "" if at.is_empty() else " at " + at])
		if not ok:
			_failures += 1
