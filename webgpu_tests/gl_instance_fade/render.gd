extends SceneTree

# Draws the cases of board task 850 with the running renderer: <dir>/fade.png with <dir>/fade.json (where to look), and
# <dir>/shadow.png with its points. See run.sh.

const SIZE := Vector2i(960, 540)

var out_dir: String
var camera: Camera3D
var cells := 0
var probes := {}
var quads := {}


func _initialize() -> void:
	out_dir = OS.get_cmdline_user_args()[0]
	_run.call_deferred()


func _material(alpha_mode := BaseMaterial3D.TRANSPARENCY_DISABLED, alpha := 1.0) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.transparency = alpha_mode
	material.albedo_color = Color(1, 1, 1, alpha)
	return material


func _quad(distance: float, material: Material) -> QuadMesh:
	# One mesh per distance and material, so instances that share them may be drawn as one run.
	var key := [distance, material]
	if not quads.has(key):
		var mesh := QuadMesh.new()
		mesh.size = Vector2.ONE * distance * 0.085
		mesh.material = material
		quads[key] = mesh
	return quads[key]


# The next free place on the screen, at `distance` from the camera.
func _place(distance: float) -> Vector3:
	var pixel := Vector2(60 + (cells % 9) * 105, 70 + (cells / 9) * 100)
	cells += 1
	return camera.project_ray_normal(pixel) * distance


func _add(name: String, node: GeometryInstance3D, at: Vector3) -> GeometryInstance3D:
	node.position = at
	root.add_child(node)
	var point := camera.unproject_position(at)
	probes[name] = [roundi(point.x), roundi(point.y)]
	return node


func _instance(name: String, distance: float, material: Material, transparency := 0.0) -> MeshInstance3D:
	var node := MeshInstance3D.new()
	node.mesh = _quad(distance, material)
	node.transparency = transparency
	return _add(name, node, _place(distance))


func _environment() -> void:
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	var world := WorldEnvironment.new()
	world.environment = environment
	root.add_child(world)


func _run() -> void:
	root.size = SIZE
	_environment()
	camera = Camera3D.new()
	root.add_child(camera)
	camera.make_current()
	await process_frame

	var plain := _material()
	for t in [0.0, 0.25, 0.5, 0.75, 1.0]:
		_instance("transparency_%d" % int(t * 100), 5.0, plain, t)

	# Two that share a mesh and a value, and one that shares only the mesh.
	_instance("run_a", 6.0, plain, 0.5)
	_instance("run_b", 6.0, plain, 0.5)
	_instance("run_c", 6.0, plain, 0.25)

	# Range end 10 and range begin 10, both with a margin of 2: the fade runs from 8 to 12.
	for d: float in [8.5, 9.5, 10.5, 11.5]:
		var far := _instance("fade_end_%d" % int(d * 10), d, plain)
		far.visibility_range_end = 10.0
		far.visibility_range_end_margin = 2.0
		far.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF
		var near := _instance("fade_begin_%d" % int(d * 10), d, plain)
		near.visibility_range_begin = 10.0
		near.visibility_range_begin_margin = 2.0
		near.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF

	# A parent that takes over from 10 on: its child fades as the parent comes into range.
	for d: float in [9.0, 10.0, 11.0]:
		var parent := _instance("parent_%d" % int(d), d, plain)
		parent.visibility_range_begin = 10.0
		parent.visibility_range_begin_margin = 2.0
		parent.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_DEPENDENCIES
		var child := _instance("child_%d" % int(d), d, plain)
		child.visibility_parent = child.get_path_to(parent)

	_instance("both", 10.0, plain, 0.5)
	var both := root.get_child(root.get_child_count() - 1) as MeshInstance3D
	both.visibility_range_end = 10.0
	both.visibility_range_end_margin = 2.0
	both.visibility_range_fade_mode = GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF

	_instance("alpha_material", 5.0, _material(BaseMaterial3D.TRANSPARENCY_ALPHA, 0.5), 0.5)
	_instance("scissor_kept", 5.0, _material(BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR), 0.3)
	_instance("scissor_cut", 5.0, _material(BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR), 0.7)
	_instance("prepass", 5.0, _material(BaseMaterial3D.TRANSPARENCY_ALPHA_DEPTH_PRE_PASS, 1.0), 0.5)

	var multi := MultiMesh.new()
	multi.transform_format = MultiMesh.TRANSFORM_3D
	multi.mesh = _quad(5.0, plain)
	multi.instance_count = 1
	multi.set_instance_transform(0, Transform3D())
	var multi_node := MultiMeshInstance3D.new()
	multi_node.multimesh = multi
	multi_node.transparency = 0.5
	_add("multimesh", multi_node, _place(5.0))

	# The next pass of a faded surface fades with it.
	var first := _material()
	first.albedo_color = Color.BLACK
	first.next_pass = _material()
	first.next_pass.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	_instance("next_pass", 5.0, first, 0.5)

	# Two sheets of one mesh, the nearer one first: a faded surface hides itself no more than in Forward+.
	var sheets := SurfaceTool.new()
	sheets.begin(Mesh.PRIMITIVE_TRIANGLES)
	for z: float in [0.0, -0.2]:
		sheets.append_from(_quad(5.0, plain), 0, Transform3D(Basis(), Vector3(0, 0, z)))
	var overlap := MeshInstance3D.new()
	overlap.mesh = sheets.commit()
	overlap.mesh.surface_set_material(0, plain)
	overlap.transparency = 0.5
	_add("self_overlap", overlap, _place(5.0))

	await _save("fade")

	# The value changes and goes back: nothing may stick to the program or the instance.
	var changed := root.find_children("*", "MeshInstance3D", false, false)
	for node: MeshInstance3D in changed:
		if node.transparency > 0.0 and node.visibility_range_fade_mode == GeometryInstance3D.VISIBILITY_RANGE_FADE_DISABLED:
			node.set_meta("was", node.transparency)
			node.transparency = 0.0
	for i in 3:
		await process_frame
	for node: MeshInstance3D in changed:
		if node.has_meta("was"):
			node.transparency = node.get_meta("was")
	await _save("fade_again")

	for child in root.get_children():
		if child is GeometryInstance3D:
			root.remove_child(child)
			child.free()
	await _shadows()
	print("done %s" % RenderingServer.get_current_rendering_method())
	quit()


func _shadows() -> void:
	probes = {}
	camera.position = Vector3(0, 12, 0)
	camera.rotation = Vector3(-PI / 2, 0, 0)
	var floor := MeshInstance3D.new()
	floor.mesh = PlaneMesh.new()
	floor.mesh.size = Vector2(40, 40)
	root.add_child(floor)
	var sun := DirectionalLight3D.new()
	sun.rotation = Vector3(-PI / 4, 0, 0)
	sun.shadow_enabled = true
	root.add_child(sun)
	await process_frame
	# An opaque material casts its whole shadow however faded; a scissored one is cut by the fade, as in Forward+.
	var materials := [StandardMaterial3D.new(), StandardMaterial3D.new()]
	materials[1].transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	for i in 2:
		var caster := MeshInstance3D.new()
		caster.mesh = BoxMesh.new()
		caster.mesh.material = materials[i]
		caster.transparency = 0.7
		caster.position = Vector3(-4 + i * 8, 4, 0)
		root.add_child(caster)
		var shadow := camera.unproject_position(Vector3(-4 + i * 8, 0, -4))
		probes[["shadow_opaque", "shadow_scissor"][i]] = [roundi(shadow.x), roundi(shadow.y)]
	var lit := camera.unproject_position(Vector3(0, 0, -4))
	probes["lit"] = [roundi(lit.x), roundi(lit.y)]
	await _save("shadow")


func _save(name: String) -> void:
	for i in 6:
		await process_frame
	await RenderingServer.frame_post_draw
	root.get_texture().get_image().save_png(out_dir.path_join(name + ".png"))
	var file := FileAccess.open(out_dir.path_join(name + ".json"), FileAccess.WRITE)
	file.store_string(JSON.stringify(probes))
	print("draws %s %d" % [name, RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME)])
