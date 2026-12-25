# Draws each case twice: once with every instance sharing one Mesh, which the Compatibility renderer may merge into
# instanced draws, and once with a copy of the Mesh per instance, which it cannot. The pictures must match, and the
# draw calls show whether the merge happened.
extends Node3D

const COLUMNS := 6
const COUNT := COLUMNS * COLUMNS

# merges: whether the shared-mesh scene must use far fewer draws than the copied-mesh one.
const CASES := [
	{ "name": "plain", "merges": true },
	{ "name": "mirrored_and_scaled", "merges": true },
	{ "name": "omni_lights", "merges": true },
	{ "name": "transparent", "merges": true },
	{ "name": "vertex_model_matrix", "merges": true },
	{ "name": "fragment_model_matrix", "merges": false },
	{ "name": "fragment_node_position", "merges": false },
	{ "name": "instance_id", "merges": false },
	{ "name": "instance_uniform", "merges": false },
]

const SHADERS := {
	"vertex_model_matrix": "shader_type spatial;\nvarying vec3 tint;\nvoid vertex() {\n\ttint = fract(NODE_POSITION_WORLD * 0.37 + MODEL_MATRIX[0].xyz);\n\tVERTEX.x += sin(MODEL_MATRIX[3].z) * 0.2;\n}\nvoid fragment() {\n\tALBEDO = tint;\n}\n",
	"fragment_model_matrix": "shader_type spatial;\nvoid fragment() {\n\tALBEDO = fract(MODEL_MATRIX[3].xyz * 0.37);\n}\n",
	"fragment_node_position": "shader_type spatial;\nvec3 tint(vec3 p) {\n\treturn fract(p * 0.37);\n}\nvoid fragment() {\n\tALBEDO = tint(NODE_POSITION_WORLD);\n}\n",
	"instance_id": "shader_type spatial;\nvarying vec3 tint;\nvoid vertex() {\n\ttint = vec3(1.0, float(INSTANCE_ID) / 40.0, 0.2);\n}\nvoid fragment() {\n\tALBEDO = tint;\n}\n",
	"instance_uniform": "shader_type spatial;\ninstance uniform vec3 tint = vec3(1.0);\nvoid fragment() {\n\tALBEDO = tint;\n}\n",
}

var failures := 0
var sun: DirectionalLight3D


func _ready() -> void:
	var camera := Camera3D.new()
	camera.position = Vector3(0, 9, 11)
	add_child(camera)
	camera.look_at(Vector3(0, 0, 0))

	var environment := WorldEnvironment.new()
	environment.environment = Environment.new()
	environment.environment.background_mode = Environment.BG_COLOR
	environment.environment.background_color = Color(0.1, 0.1, 0.12)
	environment.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.environment.ambient_light_color = Color(0.3, 0.3, 0.3)
	add_child(environment)

	sun = DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-55, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)

	var floor_mesh := MeshInstance3D.new()
	floor_mesh.mesh = PlaneMesh.new()
	floor_mesh.mesh.size = Vector2(20, 20)
	floor_mesh.position.y = -0.8
	add_child(floor_mesh)

	var out_dir := OS.get_environment("DRAW_RUNS_OUT")
	for case in CASES:
		var shared := await measure(case.name, false)
		var copied := await measure(case.name, true)
		var differing := 0
		var a: Image = shared.image
		var b: Image = copied.image
		for y in a.get_height():
			for x in a.get_width():
				var d := a.get_pixel(x, y) - b.get_pixel(x, y)
				if maxf(absf(d.r), maxf(absf(d.g), absf(d.b))) > 2.5 / 255.0:
					differing += 1
		if out_dir != "":
			a.save_png(out_dir.path_join(case.name + "_shared.png"))
			b.save_png(out_dir.path_join(case.name + "_copied.png"))

		var problems := PackedStringArray()
		if differing > 0:
			problems.append("%d pixels differ" % differing)
		# Compatibility counts the draws of the shadow, base and additive light passes together, as "visible".
		var merged: int = shared.draws
		var single: int = copied.draws
		# A run of the shared mesh is one draw: what is left is the floor and the runs that state splits (mirroring,
		# stretching, depth layers: the sort does not group by all of them).
		if case.merges and merged > single / 2:
			problems.append("draws not merged")
		if not case.merges and merged != single:
			problems.append("draws merged")
		print("%s %s: %d/%d draws (shared/copied) %s" % ["FAIL" if problems else "PASS", case.name, merged, single, ", ".join(problems)])
		failures += 1 if problems else 0

	print("RESULT: %d of %d cases failed" % [failures, CASES.size()])
	get_tree().quit(1 if failures else 0)


func measure(case_name: String, copy_meshes: bool) -> Dictionary:
	var root := Node3D.new()
	add_child(root)
	# A material that stops the color passes merging may still use the default shadow material, which merges.
	# Transparent surfaces with a shadowing light are drawn pass by pass, one surface at a time.
	sun.shadow_enabled = case_name != "transparent" and CASES.any(func(c): return c.name == case_name and c.merges)

	var material: Material
	if case_name in SHADERS:
		material = ShaderMaterial.new()
		material.shader = Shader.new()
		material.shader.code = SHADERS[case_name]
	else:
		material = StandardMaterial3D.new()
		material.albedo_color = Color(0.8, 0.5, 0.3)
		if case_name == "transparent":
			material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
			material.albedo_color.a = 0.6
	var mesh := BoxMesh.new()
	mesh.size = Vector3(0.8, 0.8, 0.8)
	mesh.material = material

	for i in COUNT:
		var instance := MeshInstance3D.new()
		instance.mesh = mesh.duplicate() if copy_meshes else mesh
		instance.position = Vector3((i % COLUMNS) - COLUMNS / 2.0 + 0.5, 0, floorf(float(i) / COLUMNS) - COLUMNS / 2.0 + 0.5) * 1.4
		instance.rotation.y = i * 0.31
		if case_name == "mirrored_and_scaled":
			# Each splits a run, so they come in blocks: mirrored or not, stretched or not.
			instance.scale = Vector3(-1.0 if i < COUNT / 2 else 1.0, 1.5 if i % COLUMNS < COLUMNS / 2 else 1.0, 1.0)
		root.add_child(instance)
		if case_name == "instance_uniform":
			instance.set_instance_shader_parameter("tint", Color.from_hsv(float(i) / COUNT, 0.8, 0.9))

	if case_name == "omni_lights":
		for side in [-1.0, 1.0]:
			var omni := OmniLight3D.new()
			omni.position = Vector3(3.0 * side, 1.5, side)
			omni.omni_range = 4.0
			omni.light_color = Color(0.3, 0.5, 1.0) if side < 0 else Color(1.0, 0.4, 0.3)
			omni.shadow_enabled = side > 0
			root.add_child(omni)

	for frame in 6:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw

	var viewport := get_viewport().get_viewport_rid()
	var result := {
		"image": get_viewport().get_texture().get_image(),
		"draws": RenderingServer.viewport_get_render_info(viewport, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME),
	}
	root.queue_free()
	await get_tree().process_frame
	return result
