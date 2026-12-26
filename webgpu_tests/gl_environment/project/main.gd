## Lights a mirror, a rough metal and a matte sphere in viewports whose environment has a plain background color and no
## sky, or that have no environment at all, and saves a picture of each case to the folder after "--". With a second
## folder (the same pictures drawn by Forward+), it judges the Compatibility renderer against them.
extends Node

const SIZE := Vector2i(384, 128)
const PATCH := 4 # Half size of the sampled square, in pixels.
const TOLERANCE := 6.0 # Allowed difference from Forward+, in 8-bit steps.
const FRAMES := 30 # Enough for a probe to be captured and filtered.
const CLEAR_COLOR := Color(0.6, 0.3, 0.2)
const BG_COLOR := Color(0.2, 0.5, 0.8)

# [metallic, roughness] of the three spheres, left to right.
const SPHERES := {"mirror": [1.0, 0.0], "rough": [1.0, 0.6], "matte": [0.0, 1.0]}

# name -> what the viewport's world has. "background" is Environment.BG_*, or absent for no environment at all.
const CASES := {
	# First: how much of what a mirror reflects the Compatibility renderer's rough metal returns. It has none of Forward+'s
	# multiple scattering compensation, so a rough metal is judged against Forward+'s times this share.
	"sky": {"background": Environment.BG_SKY, "sky": true},
	"color": {"background": Environment.BG_COLOR},
	"color_energy": {"background": Environment.BG_COLOR, "energy": 1.7},
	"clear_color": {"background": Environment.BG_CLEAR_COLOR},
	# A sky resource that the background does not use.
	"color_with_sky": {"background": Environment.BG_COLOR, "sky": true},
	"color_probe": {"background": Environment.BG_COLOR, "probe": true},
	"none": {},
	"none_probe": {"probe": true},
	# A probe all round the spheres whose room is lit, by the clear color alone unless the probe is interior.
	"none_capture": {"probe": true, "lit_room": true},
	"none_capture_interior": {"probe": true, "lit_room": true, "interior": true},
	# Rendered after a viewport that has an environment with a red ambient light, which must not carry over.
	"none_after_another": {"after": true},
}

var out_dir := ""
var reference_dir := ""
var failures := 0
var rough_share := 1.0


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	out_dir = args[0] if args.size() > 0 else "user://shots"
	reference_dir = args[1] if args.size() > 1 else ""
	DirAccess.make_dir_recursive_absolute(out_dir)
	RenderingServer.set_default_clear_color(CLEAR_COLOR)
	_run.call_deferred()


func _run() -> void:
	for case_name in CASES:
		await _case(case_name, CASES[case_name])
	print("FAILED: %d" % failures if failures else "PASSED")
	get_tree().quit(1 if failures else 0)


func _viewport() -> SubViewport:
	var viewport := SubViewport.new()
	viewport.size = SIZE
	viewport.own_world_3d = true
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(viewport)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 1.2
	camera.cull_mask = 1
	camera.position = Vector3(0, 0, 9)
	viewport.add_child(camera)
	return viewport


func _spheres(viewport: SubViewport) -> void:
	var x := -1.2
	for kind in SPHERES:
		var sphere := MeshInstance3D.new()
		var mesh := SphereMesh.new()
		mesh.radius = 0.5
		mesh.height = 1.0
		sphere.mesh = mesh
		var material := StandardMaterial3D.new()
		material.albedo_color = Color.WHITE
		material.metallic = SPHERES[kind][0]
		material.roughness = SPHERES[kind][1]
		sphere.material_override = material
		sphere.position = Vector3(x, 0, 0)
		viewport.add_child(sphere)
		x += 1.2


func _environment(viewport: SubViewport, environment: Environment) -> void:
	var world_environment := WorldEnvironment.new()
	world_environment.environment = environment
	viewport.add_child(world_environment)


## A probe whose blend zone the spheres are in, and the green room only it captures. With "lit_room", the probe is
## all round them and the room is a gray one that is shaded.
func _probe(viewport: SubViewport, case: Dictionary) -> void:
	var box := MeshInstance3D.new()
	var mesh := BoxMesh.new()
	mesh.size = Vector3(60, 60, 60)
	box.mesh = mesh
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.cull_mode = BaseMaterial3D.CULL_FRONT
	material.albedo_color = Color(0.1, 0.9, 0.1)
	if case.get("lit_room", false):
		material.shading_mode = BaseMaterial3D.SHADING_MODE_PER_PIXEL
		material.albedo_color = Color(0.5, 0.5, 0.5)
	box.material_override = material
	box.layers = 2
	viewport.add_child(box)
	var probe := ReflectionProbe.new()
	probe.position = Vector3(0, 0, -2)
	probe.size = Vector3(8, 8, 6)
	probe.blend_distance = 2.0
	probe.max_distance = 100.0
	probe.cull_mask = 2
	probe.reflection_mask = 1
	probe.interior = case.get("interior", false)
	if case.get("lit_room", false):
		probe.position = Vector3.ZERO
		probe.size = Vector3(8, 8, 8)
	viewport.add_child(probe)


func _frames(count: int) -> void:
	for i in count:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw


func _bytes(image: Image, center: Vector2i) -> Vector3i:
	var sum := Color(0, 0, 0)
	for y in range(center.y - PATCH, center.y + PATCH):
		for x in range(center.x - PATCH, center.x + PATCH):
			sum += image.get_pixel(x, y)
	sum /= PATCH * PATCH * 4
	return Vector3i(sum.r8, sum.g8, sum.b8)


func _case(case_name: String, case: Dictionary) -> void:
	var other: SubViewport
	if case.get("after", false):
		other = _viewport()
		var red := Environment.new()
		red.background_mode = Environment.BG_COLOR
		red.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
		red.ambient_light_color = Color.RED
		red.ambient_light_energy = 2.0
		_environment(other, red)
		_spheres(other)
	var viewport := _viewport()
	if case.has("background"):
		var environment := Environment.new()
		environment.background_mode = case.background
		environment.background_color = BG_COLOR
		environment.background_energy_multiplier = case.get("energy", 1.0)
		if case.get("sky", false):
			environment.sky = Sky.new()
			var sky_material := ProceduralSkyMaterial.new()
			for property in ["sky_top_color", "sky_horizon_color", "ground_bottom_color", "ground_horizon_color"]:
				sky_material.set(property, Color(0.5, 0.5, 0.5))
			environment.sky.sky_material = sky_material
		_environment(viewport, environment)
	_spheres(viewport)
	if case.get("probe", false):
		_probe(viewport, case)
	await _frames(FRAMES)
	var image := viewport.get_texture().get_image()
	image.save_png(out_dir.path_join(case_name + ".png"))
	var reference: Image
	if not reference_dir.is_empty():
		reference = Image.load_from_file(reference_dir.path_join(case_name + ".png"))
	if case_name == "sky":
		rough_share = (Color8(0, _bytes(image, Vector2i(SIZE.x / 2, SIZE.y / 2)).y, 0).srgb_to_linear().g
				/ Color8(0, _bytes(image, Vector2i(SIZE.x / 2 - 128, SIZE.y / 2)).y, 0).srgb_to_linear().g)
		print("A rough metal returns %.3f of what a mirror does." % rough_share)
		viewport.queue_free()
		await _frames(2)
		return
	var i := 0
	for kind in SPHERES:
		var center := Vector2i(SIZE.x / 2 + (i - 1) * 128, SIZE.y / 2)
		var color := _bytes(image, center)
		if reference == null:
			print("%s %s: %s" % [case_name, kind, color])
		else:
			var expected := _bytes(reference, center)
			if kind == "rough":
				var linear := Color8(expected.x, expected.y, expected.z).srgb_to_linear() * rough_share
				var scaled := Color(linear.r, linear.g, linear.b).linear_to_srgb()
				expected = Vector3i(scaled.r8, scaled.g8, scaled.b8)
			var difference := (color - expected).abs()
			var passed := maxi(difference.x, maxi(difference.y, difference.z)) <= TOLERANCE
			print("%s %s %s: %s, Forward+ %s" % ["ok  " if passed else "FAIL", case_name, kind, color, expected])
			if not passed:
				failures += 1
		i += 1
	if RenderingServer.get_current_rendering_method() == "gl_compatibility":
		var rid := viewport.get_viewport_rid()
		print("COUNT %s: visible draws %d, objects %d" % [case_name,
				RenderingServer.viewport_get_render_info(rid, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME),
				RenderingServer.viewport_get_render_info(rid, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME)])
	viewport.queue_free()
	if other:
		other.queue_free()
	await _frames(2)
