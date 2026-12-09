extends SceneTree
# Requests every scene at once with ResourceLoader.load_threaded_request() (sub-threads per sub=1|0), then prints
# "SAME n/m": how many of the textures in the loaded scenes are the instances the resource cache holds. A texture
# loaded twice can leave a scene with a copy the cache does not know.
var sub := true
var paths: Array[String] = []
var held: Array[PackedScene] = []

func _init() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("sub="):
			sub = a.substr(4) == "1"
	for i in 8:
		paths.append("res://res/scene_%d.scn" % i)
	for p in paths:
		ResourceLoader.load_threaded_request(p, "", sub)

func _process(_d: float) -> bool:
	for p in paths.duplicate():
		var st := ResourceLoader.load_threaded_get_status(p)
		if st == ResourceLoader.THREAD_LOAD_LOADED:
			held.append(ResourceLoader.load_threaded_get(p))
			paths.erase(p)
		elif st != ResourceLoader.THREAD_LOAD_IN_PROGRESS:
			print("RESULT failed ", p)
			paths.erase(p)
	if not paths.is_empty():
		return false
	var same := 0
	var total := 0
	for ps in held:
		var root := ps.instantiate()
		for mi in root.get_children():
			var mat: StandardMaterial3D = mi.material_override
			for tex in [mat.albedo_texture, mat.normal_texture]:
				total += 1
				if tex == ResourceLoader.load(tex.resource_path):
					same += 1
		root.free()
	print("RESULT SAME %d/%d" % [same, total])
	return true
