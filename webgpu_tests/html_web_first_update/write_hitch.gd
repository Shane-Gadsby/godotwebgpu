extends Node
## Task 806: the frame the HTML UI glyph cache write lands in (html_ui/text/glyph_cache_folder, user://html_ui_glyphs).
## An autoload of a scratch copy of a project. Web: write_hitch.mjs times the frames and this only marks start and write.
## Native: times the frames itself, prints one "HITCH {json}" line and quits.

const DIR := "user://html_ui_glyphs"

var _web := OS.has_feature("web")
var _end_us: int = int(float(ProjectSettings.get_setting("write_hitch/seconds", 4.0)) * 1000000.0) # native
var _times_us := PackedInt32Array() # the interval that ends at each _process call
var _written := -1 # index in _times_us of the interval the write ran in (the timer runs after _process)
var _start := 0
var _last := 0


func _ready() -> void:
	_start = Time.get_ticks_usec()
	_last = _start
	if _web:
		JavaScriptBridge.eval("window.__boot&&__boot()")
	else:
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
		Engine.max_fps = 0


func _process(_delta: float) -> void:
	var now := Time.get_ticks_usec()
	if not _web:
		_times_us.push_back(now - _last)
		_last = now
	if _written < 0:
		var dir := DirAccess.open(DIR)
		# (the file has its name only when it is whole; while it is written it has another, and the part files of the web's split
		# layout have two extensions)
		if dir and Array(dir.get_files()).any(func(f: String) -> bool: return f.ends_with(".msdfcache") and f.get_basename().get_extension().is_empty()):
			_written = maxi(_times_us.size() - 1, 0)
			if _web:
				JavaScriptBridge.eval("window.__written&&__written()")
	if not _web and now - _start > _end_us:
		var at := PackedInt32Array()
		var t := 0
		for d in _times_us:
			t += d
			at.push_back(t)
		print("HITCH ", JSON.stringify({"us": _times_us, "at_us": at, "written": _written}))
		get_tree().quit()
