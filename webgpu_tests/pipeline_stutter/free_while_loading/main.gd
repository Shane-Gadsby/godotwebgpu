extends SceneTree

# A thread makes a mesh and waits for its pipelines while the main thread frees one of its materials and that material's
# shader, as a load does when a BaseMaterial3D swaps its shader. The waiting thread used to go on to the pipelines of the
# freed shader (std::system_error), and a shader freed with a compile in flight crashed the driver (board task 1200).

const ROUNDS := 24

var _round := 0
var _thread: Thread
var _made: Array[RID] = []
var _materials: Array[RID] = []
var _shaders: Array[RID] = []
var _wait := 0


func _initialize() -> void:
	root.add_child(Camera3D.new())


# Slow enough to compile that the thread is still waiting when the shader goes, and new in every round.
func _code(p_seed: float) -> String:
	var body := ""
	for i in 200:
		body += "\tc = fract(sin(c * %f + vec3(%d.1, 1.7, 2.3)) * 437.5) + c.yzx * 0.3;\n" % [p_seed + i, i]
	return "shader_type spatial;\nvoid fragment() {\n\tvec3 c = vec3(UV, TIME);\n%s\tALBEDO = c;\n\tROUGHNESS = c.x;\n}\n" % body


func _surfaces() -> Array:
	var box := BoxMesh.new()
	var mesh := ArrayMesh.new()
	for i in 3:
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, box.get_mesh_arrays())
	var surfaces := []
	for i in 3:
		var surface := RenderingServer.mesh_get_surface(mesh.get_rid(), i)
		var shader := RenderingServer.shader_create()
		RenderingServer.shader_set_code(shader, _code(randf() * 100.0))
		var material := RenderingServer.material_create()
		RenderingServer.material_set_shader(material, shader)
		surface["material"] = material
		surfaces.append(surface)
		_shaders.append(shader)
		_materials.append(material)
	return surfaces


func _make(p_surfaces: Array) -> void:
	_made.append(RenderingServer.mesh_create_from_surfaces(p_surfaces))


# Until the thread has asked for its last pipeline and is waiting. Freeing a shader it is still asking pipelines of is a
# narrower race of its own, which this does not cover.
func _wait_until_requested() -> void:
	var most := 0
	var since := Time.get_ticks_msec()
	while _thread.is_alive():
		var pending := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_PENDING)
		if pending > most:
			most = pending
			since = Time.get_ticks_msec()
		elif most > 0 and Time.get_ticks_msec() - since > 20:
			return
		OS.delay_msec(1)


func _process(_delta: float) -> bool:
	if _thread == null:
		if _round == ROUNDS:
			print("FREEWHILELOADING done rounds=%d" % _round)
			return true
		var surfaces := _surfaces()
		_thread = Thread.new()
		_thread.start(_make.bind(surfaces))
		# By turns the shader waited for now (the first) and one waited for later (the last).
		_wait_until_requested()
		var which := 0 if _round % 2 == 0 else 2
		RenderingServer.free_rid(_materials[which])
		RenderingServer.free_rid(_shaders[which])
		_materials.remove_at(which)
		_shaders.remove_at(which)
	elif not _thread.is_alive():
		_thread.wait_to_finish()
		_thread = null
		_round += 1
		for rid in _made + _materials + _shaders:
			RenderingServer.free_rid(rid)
		_made.clear()
		_materials.clear()
		_shaders.clear()
	return false
