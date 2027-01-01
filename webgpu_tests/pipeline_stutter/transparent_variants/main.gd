extends Node3D

# A transparent material gets no pipeline that the transparent pass cannot draw: that pass takes the motion vector and
# separate specular flags off (board task 1206). TAA and a subsurface scattering material turn both on for the rest of
# the scene. Run with ../transparent_variants.sh.


func _ready() -> void:
	var camera := Camera3D.new()
	camera.position = Vector3(0, 0, 6)
	add_child(camera)
	var sun := DirectionalLight3D.new()
	sun.rotation = Vector3(-0.8, 0.4, 0.0)
	add_child(sun)
	_add("ALBEDO = vec3(0.8, 0.5, 0.4); SSS_STRENGTH = 0.5;", Vector3(-2, 0, 0))
	await _settle()

	var before := _prefetched()
	_add("ALBEDO = vec3(0.2, 0.6, 0.3);", Vector3(0, 0, 0))
	await _settle()
	print("VARIANTS opaque=%d" % (_prefetched() - before))

	before = _prefetched()
	var draws := _draws()
	_add("ALBEDO = vec3(0.3, 0.4, 0.9); ALPHA = 0.5;", Vector3(2, 0, 0))
	await _settle()
	print("VARIANTS transparent=%d" % (_prefetched() - before))
	print("VARIANTS transparent_draw_compiles=%d" % (_draws() - draws))
	print("VARIANTS transparent_drawn=%d" % int(RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_OBJECTS_IN_FRAME)))
	get_tree().quit()


func _add(code: String, at: Vector3) -> void:
	var shader := Shader.new()
	shader.code = "shader_type spatial;\nvoid fragment() { %s }\n" % code
	var material := ShaderMaterial.new()
	material.shader = shader
	var mesh := SphereMesh.new()
	mesh.material = material
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.position = at
	add_child(instance)


# Pipelines asked for ahead of a draw: by a mesh as it loads and by a surface as it enters the scene.
func _prefetched() -> int:
	return (RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_MESH)
			+ RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_SURFACE))


func _draws() -> int:
	return RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW)


func _settle() -> void:
	var quiet := 0
	var frames := 0
	while quiet < 10 or frames < 30:
		await get_tree().process_frame
		frames += 1
		quiet = quiet + 1 if RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_PENDING) == 0 else 0
