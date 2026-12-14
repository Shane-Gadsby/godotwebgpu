extends SceneTree

# DirAccess.change_dir() must not move the process's working directory for other threads (upstream godotengine/godot#117872,
# issue #115321). Two threads open directories and change into them; two others look at relative paths and at the
# directory a fresh DirAccess starts in, which must stay the project's. Prints RESULT <relative misses> <wrong start dirs>.
const ITERATIONS := 3000

var _stop := false
var _misses := 0
var _wrong_start := 0
var _mutex := Mutex.new()
var _cwd := ""


func _initialize() -> void:
	_cwd = ProjectSettings.globalize_path("res://").trim_suffix("/")
	DirAccess.make_dir_recursive_absolute("user://a/b")
	var changers: Array[Thread] = []
	var readers: Array[Thread] = []
	for i in 2:
		var t := Thread.new()
		t.start(_change)
		changers.append(t)
	for i in 2:
		var t := Thread.new()
		t.start(_read)
		readers.append(t)
	for t in changers:
		t.wait_to_finish()
	_stop = true
	for t in readers:
		t.wait_to_finish()
	print("RESULT ", _misses, " ", _wrong_start)
	quit(0 if _misses == 0 and _wrong_start == 0 else 1)


func _change() -> void:
	for i in ITERATIONS:
		var d := DirAccess.open("user://")
		if d:
			d.change_dir("a")
			d.change_dir("b")
			d.change_dir("../..")


func _read() -> void:
	while not _stop:
		if not FileAccess.file_exists("project.godot"):
			_mutex.lock()
			_misses += 1
			_mutex.unlock()
		var d := DirAccess.open(".")
		if d == null or d.get_current_dir().trim_suffix("/") != _cwd:
			_mutex.lock()
			_wrong_start += 1
			_mutex.unlock()
