extends SceneTree
# Loads every scene with ResourceLoader.load_threaded_request() (sub-threads per sub=1|0), takes it with
# load_threaded_get(), drops it, and does that ROUNDS times, then prints "RESULT GROWTH n": how many objects more exist
# than after the first round. Before upstream #121025, LoadTokens whose last reference went in _run_load_task() were
# never freed (with their tasks), dozens a round.
const ROUNDS := 40
var sub := true
var paths: Array[String] = []
var round_i := 0
var baseline := -1

func _init() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("sub="):
			sub = a.substr(4) == "1"
	_request()

func _request() -> void:
	paths.clear()
	for i in 8:
		paths.append("res://res/scene_%d.scn" % i)
	for p in paths:
		ResourceLoader.load_threaded_request(p, "", sub)

func _process(_d: float) -> bool:
	for p in paths.duplicate():
		var st := ResourceLoader.load_threaded_get_status(p)
		if st == ResourceLoader.THREAD_LOAD_LOADED:
			var ps: PackedScene = ResourceLoader.load_threaded_get(p)
			if ps == null:
				print("RESULT failed ", p)
			paths.erase(p)
		elif st != ResourceLoader.THREAD_LOAD_IN_PROGRESS:
			print("RESULT failed ", p)
			paths.erase(p)
	if not paths.is_empty():
		return false
	round_i += 1
	var objects := int(Performance.get_monitor(Performance.OBJECT_COUNT))
	if round_i == 1:
		baseline = objects
	if round_i >= ROUNDS:
		print("RESULT GROWTH %d (objects %d after round 1, %d after round %d)" % [objects - baseline, baseline, objects, round_i])
		return true
	_request()
	return false
