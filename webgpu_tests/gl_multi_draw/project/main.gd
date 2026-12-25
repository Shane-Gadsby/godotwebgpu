# Many different static meshes under one material, casting onto a floor from a sun, an omni and a spot light. On the web
# the Compatibility renderer draws their shadows with WEBGL_multi_draw from copies in shared buffers, so the scene also
# holds what that could get wrong: compressed and float positions, LODs, mirrored and double sided casters, two instances
# of one mesh, and, once the copies exist, a mesh updated in place, one replaced and large ones that grow the buffers.
extends Node3D

const COLUMNS := 7
const CHANGE_FRAME := 30
const DONE_FRAME := 60

var frame := 0
var instances: Array[MeshInstance3D] = []
var lights: Array[Light3D] = []
var material := StandardMaterial3D.new()


func _array_mesh(arrays: Array, flags: int, lods := {}) -> ArrayMesh:
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, [], lods, flags)
	mesh.surface_set_material(0, material)
	return mesh


func _mesh(i: int) -> Mesh:
	var size := 0.5 + 0.07 * (i % 6)
	var primitive: PrimitiveMesh
	match i % 4:
		0:
			primitive = BoxMesh.new()
			primitive.size = Vector3(size, size * 1.6, size * 0.6)
		1:
			primitive = CylinderMesh.new()
			primitive.radial_segments = 5 + i % 7
			primitive.rings = 1
			primitive.top_radius = 0.05 * (i % 5)
			primitive.bottom_radius = size * 0.6
			primitive.height = size * 1.5
		2:
			primitive = SphereMesh.new()
			primitive.radial_segments = 6 + i % 5
			primitive.rings = 4
			primitive.radius = size * 0.6
			primitive.height = size * 1.2
		3:
			primitive = PrismMesh.new()
			primitive.size = Vector3(size, size * 1.4, size)
	var arrays := primitive.get_mesh_arrays()
	if i % 3 == 0:
		return _array_mesh(arrays, Mesh.ARRAY_FLAG_COMPRESS_ATTRIBUTES)
	if i % 7 == 1:
		# A LOD that is always chosen and drops every third triangle.
		var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
		var lod := PackedInt32Array()
		for t in indices.size() / 3:
			if t % 3 != 0:
				lod.append_array(indices.slice(t * 3, t * 3 + 3))
		return _array_mesh(arrays, 0, { 0.00001: lod })
	return _array_mesh(arrays, 0)


func _add(mesh: Mesh, at: Vector3) -> MeshInstance3D:
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.position = at
	add_child(instance)
	instances.append(instance)
	return instance


func _ready() -> void:
	var shadows := true
	if OS.has_feature("web"):
		shadows = not String(JavaScriptBridge.eval("location.search")).contains("noshadow")

	var camera := Camera3D.new()
	camera.position = Vector3(0, 9, 9)
	add_child(camera)
	camera.look_at(Vector3(0, 0, 0))

	var environment := WorldEnvironment.new()
	environment.environment = Environment.new()
	environment.environment.background_mode = Environment.BG_COLOR
	environment.environment.background_color = Color(0.1, 0.1, 0.12)
	environment.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.environment.ambient_light_color = Color(0.25, 0.25, 0.25)
	add_child(environment)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 35, 0)
	sun.light_energy = 0.6
	var omni := OmniLight3D.new()
	omni.position = Vector3(-2.5, 2.5, 1.0)
	omni.omni_range = 9.0
	omni.omni_shadow_mode = OmniLight3D.SHADOW_CUBE
	var spot := SpotLight3D.new()
	spot.position = Vector3(3.0, 4.0, 2.0)
	spot.rotation_degrees = Vector3(-60, 45, 0)
	spot.spot_range = 10.0
	spot.spot_angle = 45.0
	for light: Light3D in [sun, omni, spot]:
		light.shadow_enabled = shadows
		add_child(light)
		lights.append(light)

	var floor_instance := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(16, 14)
	floor_instance.mesh = plane
	floor_instance.position.y = -1.0
	add_child(floor_instance)

	material.albedo_color = Color(0.85, 0.7, 0.5)
	for i in COLUMNS * COLUMNS:
		var at := Vector3(i % COLUMNS - (COLUMNS - 1) / 2.0, 0, i / COLUMNS - (COLUMNS - 1) / 2.0) * 1.2
		var instance := _add(_mesh(i), at)
		instance.rotation = Vector3(0.0, i * 0.41, 0.2 * (i % 3))
		if i % 5 == 2:
			instance.scale = Vector3(-1, 1, 1)
		if i % 11 == 4:
			instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_DOUBLE_SIDED
	# A run of one mesh, which stays an instanced draw.
	var shared := _mesh(2)
	for i in 3:
		_add(shared, Vector3(4.8, 0, i - 1.0))


func _change() -> void:
	# Index 5 is a float ArrayMesh: stretch it in place, which its shared copy must not survive.
	var target := instances[5].mesh as ArrayMesh
	var vertices: PackedVector3Array = target.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
	for v in vertices.size():
		vertices[v] *= Vector3(1.0, 2.5, 1.0)
	target.surface_update_vertex_region(0, 0, vertices.to_byte_array())
	target.custom_aabb = AABB(Vector3(-2, -3, -2), Vector3(4, 6, 4))
	# Free some meshes and take their room with others.
	for i in [8, 9, 10]:
		instances[i].mesh = _mesh(i + 1)
	# Enough vertices and indices that the shared buffers have to grow.
	for i in 4:
		var sphere := SphereMesh.new()
		sphere.radial_segments = 200 + i
		sphere.rings = 190
		sphere.radius = 0.35
		sphere.height = 0.7
		_add(_array_mesh(sphere.get_mesh_arrays(), 0), Vector3(-4.8, 0, i * 1.1 - 1.6))
	# The omni and spot shadows are only drawn again when something says they changed.
	for light in lights:
		light.position += Vector3(0.001, 0, 0)


func _process(_delta: float) -> void:
	frame += 1
	if frame == CHANGE_FRAME:
		_change()
	elif frame == DONE_FRAME and OS.has_feature("web"):
		JavaScriptBridge.eval("window.GL_MULTI_DRAW_DONE = true;")
