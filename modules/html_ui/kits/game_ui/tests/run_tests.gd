extends SceneTree
## Runs the UI kit's tests with no test framework, for a build server:
##
##   godot --headless --path modules/html_ui/kits/game_ui -s res://tests/run_tests.gd [-- --only=remap,navigation]
##   xvfb-run -a godot --path modules/html_ui/kits/game_ui --rendering-driver vulkan -s res://tests/run_tests.gd -- --pictures
##   ... -- --update-goldens     writes tests/golden/<style>/<screen>.png from what the window shows (look at them, then commit)
##
## The tests are the `test_*` functions of tests/test_kit.gd; each may await and gets a fresh kit, a clean user:// and a root window to
## put screens in. A test passes when it records no failure and no engine error or warning was logged while it ran (an engine error is
## what a screen that "loads without warnings" would show). Without --pictures the golden tests are skipped. The exit code is the
## number of failed tests.

const Suite := preload("res://tests/test_kit.gd")


## Collects every error and warning the engine logs.
class ErrorCatcher extends Logger:
	var messages: PackedStringArray = []

	func _log_error(function: String, file: String, line: int, code: String, rationale: String, _editor_notify: bool, error_type: int, _backtraces: Array[ScriptBacktrace]) -> void:
		messages.append("%s %s:%d %s" % ["WARNING" if error_type == ERROR_TYPE_WARNING else "ERROR", file.get_file(), line, rationale if not rationale.is_empty() else code])


var catcher := ErrorCatcher.new()
var host: Control


func _initialize() -> void:
	OS.add_logger(catcher)
	_run.call_deferred()


func _run() -> void:
	var args := OS.get_cmdline_user_args()
	var only := ""
	for a in args:
		if a.begins_with("--only="):
			only = a.get_slice("=", 1)
	var pictures := args.has("--pictures") or args.has("--update-goldens")
	var suite := Suite.new()
	var failed := 0
	var ran := 0
	var skipped := 0
	var names: Array[String] = []
	for m in suite.get_method_list():
		if String(m["name"]).begins_with("test_"):
			names.append(m["name"])
	for name in names:
		if not only.is_empty() and not Array(only.split(",")).any(func(o): return name.contains(o)):
			continue
		if name.begins_with("test_picture") and not pictures:
			print("SKIP  %s (needs a window: --pictures)" % name)
			skipped += 1
			continue
		_reset()
		catcher.messages.clear()
		suite.begin(self, args.has("--update-goldens"))
		await suite.call(name)
		var problems := suite.failures.duplicate()
		for message in catcher.messages:
			if not Array(suite.allowed_messages).any(func(a): return message.contains(a)):
				problems.append("engine said: " + message)
		ran += 1
		if problems.is_empty():
			print("PASS  %s" % name)
		else:
			failed += 1
			print("FAIL  %s" % name)
			for f in problems:
				print("        " + f.replace("\n", "\n        "))
		suite.end()
		_teardown()
		await process_frame
	print("%d run, %d failed, %d skipped" % [ran, failed, skipped])
	_cleanup_files()
	quit(mini(failed, 255))


func _reset() -> void:
	var Kit := load("res://ui_kit/kit.gd")
	Kit.release_instance()
	_cleanup_files()
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	if DisplayServer.get_name() != "headless":
		root.mode = Window.MODE_WINDOWED
	root.size = Vector2i(1280, 720)
	host = Control.new()
	host.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	root.add_child(host)
	TranslationServer.set_locale("en")


func _teardown() -> void:
	if host:
		root.remove_child(host)
		host.queue_free()
		host = null
	load("res://ui_kit/kit.gd").release_instance()


func _cleanup_files() -> void:
	for f in ["user://ui_kit_settings.cfg", "user://ui_kit_input.cfg"]:
		if FileAccess.file_exists(f):
			DirAccess.remove_absolute(ProjectSettings.globalize_path(f))
