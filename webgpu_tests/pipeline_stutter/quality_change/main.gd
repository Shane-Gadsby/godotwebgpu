extends Node3D

# A quality setting changed at run time must neither wait for the pipelines compiling in the background nor make the
# renderer build its ubershaders again (board task 1192). Also a small case of a cold first start: many materials,
# some skinned, with shadows. Run with ../quality_change.sh.

const BATCH := 100


func _ready() -> void:
	var camera := Camera3D.new()
	camera.position = Vector3(0, 8, 14)
	camera.rotation.x = -0.5
	add_child(camera)
	var sun := DirectionalLight3D.new()
	sun.rotation = Vector3(-1.0, 0.4, 0.0)
	sun.shadow_enabled = true
	add_child(sun)
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(0, 3, 0)
	lamp.omni_range = 12.0
	lamp.shadow_enabled = true
	add_child(lamp)

	var began := Time.get_ticks_msec()
	_add_batch(0)
	await get_tree().process_frame
	await get_tree().process_frame
	print("QUALITY first_frames_ms=%d" % (Time.get_ticks_msec() - began))
	await _settle()

	# Nothing is compiling: the change must not cost the frames after it any compilation.
	var draws := _draws()
	_set_quality(RenderingServer.SHADOW_QUALITY_SOFT_HIGH)
	for i in 3:
		await get_tree().process_frame
	print("QUALITY idle_draw_compiles=%d" % (_draws() - draws))
	await _settle()

	# Pipelines are compiling: the change must return at once and leave them running. A mesh with its material starts
	# its surfaces' compiles as it is made; nothing draws them here, so nothing waits for them.
	var meshes: Array[ArrayMesh] = []
	for i in BATCH:
		var box := BoxMesh.new()
		var mesh := ArrayMesh.new()
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, box.get_mesh_arrays())
		mesh.surface_set_material(0, _material(1, i))
		# The copy is made with its material already set, as a loaded mesh is, which is what starts the compiles.
		meshes.append(mesh.duplicate())
	var before := _pending()
	began = Time.get_ticks_usec()
	_set_quality(RenderingServer.SHADOW_QUALITY_SOFT_ULTRA)
	print("QUALITY busy_pending_before=%d busy_pending_after=%d busy_call_ms=%.1f" % [before, _pending(), (Time.get_ticks_usec() - began) / 1000.0])
	await _settle()
	get_tree().quit()


func _set_quality(quality: RenderingServer.ShadowQuality) -> void:
	RenderingServer.directional_soft_shadow_filter_set_quality(quality)


func _pending() -> int:
	return RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_PENDING)


func _draws() -> int:
	return RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW)


func _settle() -> void:
	var quiet := 0
	while quiet < 10:
		await get_tree().process_frame
		quiet = quiet + 1 if _pending() == 0 else 0


func _add_batch(batch: int) -> void:
	var box := BoxMesh.new()
	box.size = Vector3.ONE * 0.6
	for i in BATCH:
		var material := _material(batch, i)
		var position_in_grid := Vector3((i % 10) - 4.5, batch * 1.2, (i / 10) - 4.5)
		if i % 10 == 0:
			_add_skinned(box, material, position_in_grid)
		else:
			var instance := MeshInstance3D.new()
			instance.mesh = box
			instance.material_override = material
			instance.position = position_in_grid
			add_child(instance)


# A shader of its own for every material, so that each has its own pipelines.
func _material(batch: int, i: int) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = "shader_type spatial;\nvoid fragment() { ALBEDO = vec3(%f, %f, 0.5); ROUGHNESS = %f; }\n" % [i / float(BATCH), batch * 0.3, 0.2 + i * 0.001]
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


func _add_skinned(source: BoxMesh, material: Material, at: Vector3) -> void:
	var arrays := source.get_mesh_arrays()
	var vertex_count: int = (arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array).size()
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	for v in vertex_count:
		bones.append_array([0, 0, 0, 0])
		weights.append_array([1.0, 0.0, 0.0, 0.0])
	arrays[Mesh.ARRAY_BONES] = bones
	arrays[Mesh.ARRAY_WEIGHTS] = weights
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	var skeleton := Skeleton3D.new()
	skeleton.add_bone("root")
	skeleton.position = at
	add_child(skeleton)
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.material_override = material
	skeleton.add_child(instance)
	instance.skeleton = NodePath("..")
