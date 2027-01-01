extends Node3D

# Loads res://level.scn on threads while the window draws. With sub-threads every mesh is loaded by a pool thread of its
# own, which used to deadlock the pool: each waited for a shader group that no thread was left to run (board task 1192).

const PATH := "res://level.scn"

var _began := 0
var _done := 0


func _ready() -> void:
	var camera := Camera3D.new()
	add_child(camera)
	_began = Time.get_ticks_msec()
	ResourceLoader.load_threaded_request(PATH, "", not OS.get_cmdline_user_args().has("--no-sub-threads"))


func _process(_delta: float) -> void:
	if _done > 0:
		_done += 1
		if _done > 10:
			get_tree().quit()
		return
	if ResourceLoader.load_threaded_get_status(PATH) == ResourceLoader.THREAD_LOAD_LOADED:
		print("SUBTHREADS loaded_ms=%d" % (Time.get_ticks_msec() - _began))
		add_child((ResourceLoader.load_threaded_get(PATH) as PackedScene).instantiate())
		_done = 1
