extends SceneTree
# Depth of field in the Compatibility renderer (board task 914): a scene with things near, in focus and far, drawn with each
# shape and quality, held against the same pictures drawn by Forward+ (Vulkan). Writes one PNG a mode into the first
# argument; with a second argument (the pictures from forward_plus) checks them. Unshaded, so both draw the same scene.

const SIZE := Vector2i(640, 360)

const BOX := RenderingServer.DOF_BOKEH_BOX
const HEXAGON := RenderingServer.DOF_BOKEH_HEXAGON
const CIRCLE := RenderingServer.DOF_BOKEH_CIRCLE

# Mode -> shape, quality, and what differs from the default camera and viewport (near and far blur, 0.2).
const MODES := {
	"off": [HEXAGON, 1, {"near": false, "far": false}],
	"far": [HEXAGON, 1, {"near": false}],
	"near": [HEXAGON, 1, {"far": false}],
	"box_very_low": [BOX, 0, {}],
	"box_low": [BOX, 1, {}],
	"box_medium": [BOX, 2, {}],
	"box_high": [BOX, 3, {}],
	"hexagon_very_low": [HEXAGON, 0, {}],
	"hexagon_low": [HEXAGON, 1, {}],
	"hexagon_medium": [HEXAGON, 2, {}],
	"hexagon_high": [HEXAGON, 3, {}],
	"circle_very_low": [CIRCLE, 0, {}],
	"circle_low": [CIRCLE, 1, {}],
	"circle_medium": [CIRCLE, 2, {}],
	"circle_high": [CIRCLE, 3, {}],
	"msaa": [HEXAGON, 1, {"msaa": true}],
	"scale_50": [HEXAGON, 1, {"scale": 0.5}],
	"orthogonal": [HEXAGON, 1, {"orthogonal": true}],
	"longitudinal": [HEXAGON, 1, {"longitudinal": true}],
	"transparent": [HEXAGON, 1, {"transparent": true}],
	"off_again": [HEXAGON, 1, {"near": false, "far": false}],
	"physical_off": [HEXAGON, 1, {"physical": true, "sharp": true}],
	"physical": [CIRCLE, 2, {"physical": true}],
	"physical_blades": [CIRCLE, 2, {"physical": true, "blades": true}],
	"physical_hexagon": [HEXAGON, 2, {"physical": true}],
}

var viewport: SubViewport
var camera: Camera3D
var out := ""
var reference := ""
var images := {}
var memory := {}
var failed := false

func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	out = args[0]
	reference = args[1] if args.size() > 1 else ""
	_build()
	_run.call_deferred()

func _unshaded(p_color: String) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode unshaded;
vec3 encode(vec3 srgb) {
	return OUTPUT_IS_SRGB ? srgb : mix(pow((srgb + 0.055) / 1.055, vec3(2.4)), srgb / 12.92, lessThan(srgb, vec3(0.04045)));
}
void fragment() {
	ALBEDO = encode(%s);
}
""" % p_color
	var material := ShaderMaterial.new()
	material.shader = shader
	return material

func _add(p_mesh: Mesh, p_material: Material, p_at: Vector3) -> void:
	var instance := MeshInstance3D.new()
	instance.mesh = p_mesh
	instance.material_override = p_material
	instance.position = p_at
	viewport.add_child(instance)

func _build() -> void:
	viewport = SubViewport.new()
	viewport.size = SIZE
	viewport.own_world_3d = true
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.1, 0.11, 0.14)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var world := WorldEnvironment.new()
	world.environment = environment
	viewport.add_child(world)
	camera = Camera3D.new()
	viewport.add_child(camera)

	# Far: a checkered wall with small bright dots in front of it, which show the bokeh's shape.
	var wall := QuadMesh.new()
	wall.size = Vector2(60, 34)
	_add(wall, _unshaded("vec3(0.12 + 0.3 * mod(floor(UV.x * 40.0) + floor(UV.y * 22.0), 2.0))"), Vector3(0, 0, -30))
	var dot := SphereMesh.new()
	dot.radius = 0.09
	dot.height = 0.18
	var bright := _unshaded("vec3(1.0, 0.95, 0.7)")
	for i in 7:
		_add(dot, bright, Vector3(-9.0 + i * 3.0, 4.6, -18.0))
	# In focus, 5 m away: striped posts.
	var post := BoxMesh.new()
	post.size = Vector3(0.5, 1.6, 0.1)
	var striped := _unshaded("vec3(step(0.5, fract(UV.x * 18.0)) * 0.8 + 0.1, 0.5, 0.3)")
	for i in 3:
		_add(post, striped, Vector3(-1.4 + i * 1.4, -0.2, -5.0))
	# Near: a box over the lower left, and a thin bar across the posts.
	var block := BoxMesh.new()
	block.size = Vector3(0.45, 0.45, 0.05)
	_add(block, _unshaded("vec3(0.2, 0.4 + 0.5 * step(0.5, fract(UV.x * 9.0)), 0.9)"), Vector3(-0.75, -0.4, -1.4))
	var bar := BoxMesh.new()
	bar.size = Vector3(2.4, 0.04, 0.04)
	_add(bar, _unshaded("vec3(0.9, 0.2, 0.2)"), Vector3(0.6, -0.3, -1.6))

func _attributes(p_settings: Dictionary) -> CameraAttributes:
	if p_settings.get("physical", false):
		var physical := CameraAttributesPhysical.new()
		# Focused short of the wall by a long way, so its blur is wide enough to judge.
		physical.frustum_focus_distance = 2.5
		physical.frustum_focal_length = 70.0
		physical.exposure_aperture = 1.8
		physical.dof_physical_blur_size = true
		if p_settings.get("blades", false):
			physical.aperture_enabled = true
			physical.aperture_blade_count = 5
			physical.lens_anamorphic_squeeze = 1.5
			physical.cats_eye_enabled = true
		return physical
	var practical := CameraAttributesPractical.new()
	practical.dof_blur_near_enabled = p_settings.get("near", true)
	practical.dof_blur_near_distance = 3.0
	practical.dof_blur_near_transition = 1.5
	practical.dof_blur_far_enabled = p_settings.get("far", true)
	practical.dof_blur_far_distance = 7.0
	practical.dof_blur_far_transition = 5.0
	practical.dof_blur_amount = 0.2
	if p_settings.get("longitudinal", false):
		practical.longitudinal_chromatic_aberration_enabled = true
		practical.longitudinal_chromatic_aberration_strength = 4.0
	return practical

func _run() -> void:
	for i in 4:
		await process_frame
	memory["start"] = RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED)
	for mode in MODES:
		var entry: Array = MODES[mode]
		var settings: Dictionary = entry[2]
		RenderingServer.camera_attributes_set_dof_blur_bokeh_shape(entry[0])
		RenderingServer.camera_attributes_set_dof_blur_quality(entry[1], false)
		camera.projection = Camera3D.PROJECTION_ORTHOGONAL if settings.get("orthogonal", false) else Camera3D.PROJECTION_PERSPECTIVE
		camera.size = 7.0
		# A physical camera sets the lens; put it back for the others.
		camera.fov = 75.0
		camera.near = 0.05
		camera.far = 4000.0
		camera.attributes = _attributes(settings)
		if settings.get("sharp", false):
			RenderingServer.camera_attributes_set_dof_blur(camera.attributes.get_rid(), false, 10.0, 5.0, false, 2.0, 1.0, 0.1)
		viewport.msaa_3d = Viewport.MSAA_4X if settings.get("msaa", false) else Viewport.MSAA_DISABLED
		viewport.scaling_3d_scale = settings.get("scale", 1.0)
		viewport.transparent_bg = settings.get("transparent", false)
		for i in 8:
			await process_frame
		var image := viewport.get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(mode + ".png"))
		images[mode] = image
		memory[mode] = RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED)
	if reference != "":
		_check()
		print("gl_dof: %s" % ("FAILED" if failed else "passed"))
	quit(1 if failed else 0)

func _expect(ok: bool, text: String) -> void:
	print("%s %s" % ["ok  " if ok else "FAIL", text])
	failed = failed or not ok

# Mean difference over every channel, in 8-bit steps.
func _difference(a: Image, b: Image) -> float:
	var x := a.get_data()
	var y := b.get_data()
	var sum := 0
	for i in x.size():
		sum += absi(x[i] - y[i])
	return float(sum) / x.size()

func _ref(mode: String) -> Image:
	var image := Image.load_from_file(reference.path_join(mode + ".png"))
	image.convert(Image.FORMAT_RGB8)
	return image

func _check() -> void:
	var sharp: Image = images["off"]
	_expect(_difference(sharp, _ref("off")) < 1.0, "without depth of field the picture is Forward+'s: %.2f of 255" % _difference(sharp, _ref("off")))
	for mode in images:
		if mode.begins_with("off") or mode == "transparent" or mode == "physical_off":
			continue
		var blurred := _ref(mode)
		# How far the sharp picture is from Forward+'s blurred one, and how far this one is.
		var sharp_distance := _difference(images["physical_off"] if mode.begins_with("physical") else sharp, blurred)
		var distance := _difference(images[mode], blurred)
		if mode == "orthogonal":
			# Another picture: held against Forward+ alone.
			_expect(distance < 2.0, "%s: against Forward+ %.2f of 255" % [mode, distance])
			continue
		# Forward+ draws Medium at full size, this renderer at half (as Low): on hard edges with a physically-sized blur
		# that is Forward+'s own step from Low to Medium, 3 of 255.
		var limit := 4.0 if mode == "physical_hexagon" else 2.5
		_expect(distance < sharp_distance * 0.35 and distance < limit, "%s: against Forward+ %.2f of 255 (a sharp picture: %.2f)" % [mode, distance, sharp_distance])
	_expect(images["transparent"].get_data() != images["far"].get_data() and _difference(images["transparent"], _ref("transparent")) < 1.0, "a transparent viewport draws sharp, as Forward+")
	_expect(images["off_again"].get_data() == images["off"].get_data(), "off again is the first picture")
	# The middle post, in focus, keeps its pixels (to a step of 8 bits: the post pass now does the tone curve).
	var area := Rect2i(SIZE.x / 2 - 12, SIZE.y / 2 - 20, 24, 24)
	_expect(_difference(images["far"].get_region(area), sharp.get_region(area)) < 1.1, "what is in focus stays sharp: %.2f of 255" % _difference(images["far"].get_region(area), sharp.get_region(area)))
	_expect(memory["hexagon_high"] > memory["start"], "depth of field takes buffers")
	_expect(memory["off_again"] <= memory["start"], "off, it holds none: %d bytes, %d before" % [memory["off_again"], memory["start"]])
