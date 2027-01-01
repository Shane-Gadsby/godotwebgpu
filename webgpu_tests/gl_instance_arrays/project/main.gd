# MultiMeshInstance3D and GPUParticles3D under shadowed lights, so each is drawn in several passes. The page's query picks
# what is drawn (see ../run.mjs):
#   mode=count&kind=multimesh&n=200&still=1   n systems; still=0 changes them every frame.
#   mode=shot&case=colors                     a picture; with churn=1 the same final scene, reached by reallocating buffers,
#                                             meshes and particle systems that had already been drawn.
extends Node

const PER_SYSTEM := 4

var query := {}
var mode := "count"
var kind := "multimesh"
var case_name := "colors"
var still := true
var churn := false
var n := 50
var frame := 0
var holder: Node3D
var multimeshes: Array[MultiMesh] = []
var box: Mesh


func _ready() -> void:
	var search := str(JavaScriptBridge.eval("location.search")) if OS.has_feature("web") else ""
	for part in search.trim_prefix("?").split("&", false):
		query[part.get_slice("=", 0)] = part.get_slice("=", 1)
	if not OS.has_feature("web"):
		for part in OS.get_environment("Q").split("&", false):
			query[part.get_slice("=", 0)] = part.get_slice("=", 1)
	mode = query.get("mode", mode)
	kind = query.get("kind", kind)
	case_name = query.get("case", case_name)
	still = query.get("still", "1") == "1"
	churn = query.get("churn", "0") == "1"
	n = int(query.get("n", str(n)))
	_build_world()
	box = _box(Color(0.8, 0.8, 0.8))
	if mode == "count":
		_fill(kind, n)
	else:
		_build_case(churn)


func _build_world() -> void:
	var camera := Camera3D.new()
	camera.position = Vector3(0, 14, 16)
	add_child(camera)
	camera.look_at(Vector3.ZERO)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-55, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(0, 4, 0)
	lamp.omni_range = 14.0
	lamp.light_color = Color(1.0, 0.6, 0.3)
	lamp.shadow_enabled = true
	add_child(lamp)
	var floor_mesh := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(30, 30)
	floor_mesh.mesh = plane
	floor_mesh.position.y = -1.0
	add_child(floor_mesh)
	holder = Node3D.new()
	add_child(holder)


func _box(color: Color) -> BoxMesh:
	var mesh := BoxMesh.new()
	mesh.size = Vector3(0.35, 0.35, 0.35)
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.vertex_color_use_as_albedo = true
	mesh.material = material
	return mesh


func _spot(i: int, total: int) -> Vector3:
	var side := ceili(sqrt(float(total)))
	var step := 18.0 / side
	return Vector3((i % side) - (side - 1) * 0.5, 0.0, (i / side) - (side - 1) * 0.5) * step


func _multimesh(colors: bool, custom: bool, instances: int, two_d: bool = false) -> MultiMesh:
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_2D if two_d else MultiMesh.TRANSFORM_3D
	mm.use_colors = colors
	mm.use_custom_data = custom
	mm.mesh = box
	mm.instance_count = instances
	_place(mm, 0.0)
	return mm


func _place(mm: MultiMesh, phase: float) -> void:
	for j in mm.instance_count:
		var angle := j * TAU / mm.instance_count + phase
		var offset := Vector2(cos(angle), sin(angle)) * 0.45
		if mm.transform_format == MultiMesh.TRANSFORM_2D:
			mm.set_instance_transform_2d(j, Transform2D(angle, offset))
		else:
			mm.set_instance_transform(j, Transform3D(Basis(Vector3.UP, angle), Vector3(offset.x, 0.1 * j, offset.y)))
		if mm.use_colors:
			mm.set_instance_color(j, Color.from_hsv(fmod(j * 0.27, 1.0), 0.8, 1.0))


func _add_multimesh(mm: MultiMesh, at: Vector3) -> MultiMeshInstance3D:
	var node := MultiMeshInstance3D.new()
	node.multimesh = mm
	node.position = at
	holder.add_child(node)
	multimeshes.push_back(mm)
	return node


# Particles that are all born at once and never move, at places the seed fixes, so any two runs draw the same picture.
func _particles(at: Vector3, amount: int, order: int = GPUParticles3D.DRAW_ORDER_INDEX) -> GPUParticles3D:
	var node := GPUParticles3D.new()
	var process := ParticleProcessMaterial.new()
	process.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
	process.emission_box_extents = Vector3(0.6, 0.3, 0.6)
	process.gravity = Vector3.ZERO
	process.initial_velocity_min = 0.0
	process.initial_velocity_max = 0.0
	process.hue_variation_min = -1.0
	process.hue_variation_max = 1.0
	process.color = Color(1.0, 0.4, 0.4)
	node.process_material = process
	node.draw_pass_1 = box
	node.amount = amount
	node.lifetime = 1000.0
	node.explosiveness = 1.0
	node.use_fixed_seed = true
	node.seed = 7
	node.draw_order = order
	node.position = at
	holder.add_child(node)
	return node


func _fill(what: String, total: int) -> void:
	for i in total:
		if what == "particles":
			_particles(_spot(i, total), PER_SYSTEM)
		else:
			_add_multimesh(_multimesh(true, false, PER_SYSTEM), _spot(i, total))


func _build_case(changed: bool) -> void:
	match case_name:
		"colors", "plain", "custom", "flat":
			# Built as another layout first when churning, then reallocated to the final one.
			for i in 9:
				var mm: MultiMesh
				if changed:
					mm = _multimesh(case_name == "plain", false, 7, case_name != "flat")
				else:
					mm = _final_multimesh()
				_add_multimesh(mm, _spot(i, 9))
		"mesh":
			for i in 9:
				_add_multimesh(_multimesh(true, false, 5), _spot(i, 9))
			if not changed:
				box = _box(Color(0.3, 0.6, 1.0))
				for mm in multimeshes:
					mm.mesh = box
		"runs":
			# MeshInstance3D (a draw run) and MultiMesh of one mesh, so both use its vertex arrays.
			for i in 16:
				if i % 2 == 0:
					_add_multimesh(_multimesh(true, false, 3), _spot(i, 16))
				else:
					var node := MeshInstance3D.new()
					node.mesh = box
					node.position = _spot(i, 16)
					holder.add_child(node)
		"particles", "lifetime", "reverse", "depth":
			var order: int = {"particles": GPUParticles3D.DRAW_ORDER_INDEX, "lifetime": GPUParticles3D.DRAW_ORDER_LIFETIME,
					"reverse": GPUParticles3D.DRAW_ORDER_REVERSE_LIFETIME, "depth": GPUParticles3D.DRAW_ORDER_VIEW_DEPTH}[case_name]
			for i in 9:
				_particles(_spot(i, 9), 6 if changed else 12, order)


func _final_multimesh() -> MultiMesh:
	return _multimesh(case_name == "colors", case_name == "custom", 5, case_name == "flat")


# Run after the first scene has been drawn for a while: every buffer and vertex array it used is freed and replaced.
func _change() -> void:
	match case_name:
		"colors", "plain", "custom", "flat":
			for mm in multimeshes:
				mm.instance_count = 0
				mm.transform_format = MultiMesh.TRANSFORM_2D if case_name == "flat" else MultiMesh.TRANSFORM_3D
				mm.use_colors = case_name == "colors"
				mm.use_custom_data = case_name == "custom"
				mm.instance_count = 5
				_place(mm, 0.0)
		"mesh":
			box = _box(Color(0.3, 0.6, 1.0))
			for mm in multimeshes:
				mm.mesh = box
		"particles", "lifetime", "reverse", "depth":
			for node in holder.get_children():
				(node as GPUParticles3D).amount = 12
				(node as GPUParticles3D).restart()


func _process(_delta: float) -> void:
	frame += 1
	if churn and mode == "shot" and frame == 15:
		_change()
	if mode == "count" and not still:
		for mm in multimeshes:
			_place(mm, frame * 0.05)
	if mode == "count" and still and kind == "particles" and frame == 10:
		for node in holder.get_children():
			(node as GPUParticles3D).speed_scale = 0.0
	if frame == 40:
		if OS.has_feature("web"):
			JavaScriptBridge.eval("window.__ready = true")
		elif mode == "shot":
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(OS.get_environment("SHOT"))
			get_tree().quit()
