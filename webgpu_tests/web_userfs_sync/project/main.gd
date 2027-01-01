extends Node
## Writes and reads user:// files when the page asks (see ../run.mjs). Every file is filled with one byte value, so a
## stored file that mixes two saves shows.

var _callback: JavaScriptObject
var _window: JavaScriptObject
var _churn_name := ""
var _churn_size := 0
var _churn_left := 0


func _ready() -> void:
	_window = JavaScriptBridge.get_interface("window")
	_callback = JavaScriptBridge.create_callback(_command)
	_window.godotCommand = _callback


func _write(path: String, size: int, value: int) -> void:
	var data := PackedByteArray()
	data.resize(size)
	data.fill(value)
	var file := FileAccess.open("user://" + path, FileAccess.WRITE)
	file.store_buffer(data)
	file.close()


## [op, name, size, value]
func _command(args: Array) -> void:
	var op: String = args[0]
	var path: String = args[1]
	match op:
		"save":
			_write(path, int(args[2]), int(args[3]))
		"save_pair":
			_write(path, int(args[2]), int(args[3]))
			_write(path + "2", int(args[2]), int(args[3]))
		"remove":
			DirAccess.remove_absolute("user://" + path)
		"churn": # Rewrite the file every frame for args[3] frames, the value counting down to 1.
			_churn_name = path
			_churn_size = int(args[2])
			_churn_left = int(args[3])
		"read":
			var data := FileAccess.get_file_as_bytes("user://" + path)
			var uniform := data.is_empty() or data.count(data[0]) == data.size()
			_window.godotRead = "%d %d %s" % [data.size(), data[0] if not data.is_empty() else -1, uniform]
	_window.godotDone = performance_now()


func performance_now() -> float:
	return JavaScriptBridge.eval("performance.now()")


func _process(_delta: float) -> void:
	if _churn_left > 0:
		_write(_churn_name, _churn_size, _churn_left)
		_churn_left -= 1
