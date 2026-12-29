extends SceneTree

# Saves a scene of COUNT meshes, each in a file of its own with its own shader, for main.gd to load.

const COUNT := 100


func _initialize() -> void:
	var root_node := Node3D.new()
	root_node.name = "Level"
	for i in COUNT:
		var shader := Shader.new()
		shader.code = "shader_type spatial;\nvoid fragment() { ALBEDO = vec3(%f, 0.4, 0.5); }\n" % (i / float(COUNT))
		var material := ShaderMaterial.new()
		material.shader = shader
		var box := BoxMesh.new()
		var mesh := ArrayMesh.new()
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, box.get_mesh_arrays())
		mesh.surface_set_material(0, material)
		ResourceSaver.save(mesh, "res://mesh_%d.res" % i)
		var instance := MeshInstance3D.new()
		instance.name = "Box%d" % i
		instance.mesh = load("res://mesh_%d.res" % i)
		instance.position = Vector3((i % 10) - 4.5, (i / 10) - 4.5, -12.0)
		root_node.add_child(instance)
		instance.owner = root_node
	var scene := PackedScene.new()
	scene.pack(root_node)
	ResourceSaver.save(scene, "res://level.scn")
	root_node.free()
	quit()
