# Input prompt pictures: renders every res://fixtures/*.html in an HtmlView in a real window (Vulkan, Forward+, under Xvfb) and saves the
# window's picture, after registering the actions the fixtures show (a key, a mouse button and gamepad buttons for each).
#
#   xvfb-run -a godot --path modules/html_ui/tests/input_prompts -s res://shot.gd -- [fixture ...] [--out <dir>]
extends SceneTree

const SIZE := Vector2i(720, 560)

func _key(code: Key, ctrl := false) -> InputEventKey:
	var k := InputEventKey.new()
	k.keycode = code
	k.physical_keycode = code
	k.ctrl_pressed = ctrl
	return k

func _button(b: JoyButton) -> InputEventJoypadButton:
	var e := InputEventJoypadButton.new()
	e.button_index = b
	return e

func _axis(a: JoyAxis, v: float) -> InputEventJoypadMotion:
	var e := InputEventJoypadMotion.new()
	e.axis = a
	e.axis_value = v
	return e

func _mouse(b: MouseButton) -> InputEventMouseButton:
	var e := InputEventMouseButton.new()
	e.button_index = b
	return e

func _add(action: String, events: Array) -> void:
	if not InputMap.has_action(action):
		InputMap.add_action(action)
	for e in events:
		InputMap.action_add_event(action, e)

func _initialize() -> void:
	HtmlView.ensure_input_actions()
	_add("jump", [_key(KEY_SPACE), _button(JOY_BUTTON_A)])
	_add("sprint", [_key(KEY_SHIFT), _button(JOY_BUTTON_LEFT_STICK)])
	_add("fire", [_mouse(MOUSE_BUTTON_LEFT), _axis(JOY_AXIS_TRIGGER_RIGHT, 1.0)])
	_add("aim", [_mouse(MOUSE_BUTTON_RIGHT), _axis(JOY_AXIS_TRIGGER_LEFT, 1.0)])
	_add("reload", [_key(KEY_R), _button(JOY_BUTTON_X)])
	_add("interact", [_key(KEY_E), _key(KEY_ENTER), _button(JOY_BUTTON_Y), _button(JOY_BUTTON_A)])
	_add("pause", [_key(KEY_ESCAPE), _button(JOY_BUTTON_START)])
	_add("map", [_key(KEY_TAB), _button(JOY_BUTTON_BACK)])
	_add("save", [_key(KEY_S, true), _button(JOY_BUTTON_GUIDE)])
	_add("move_up", [_key(KEY_W), _key(KEY_UP), _button(JOY_BUTTON_DPAD_UP), _axis(JOY_AXIS_LEFT_Y, -1.0)])
	_add("move_down", [_key(KEY_S), _key(KEY_DOWN), _button(JOY_BUTTON_DPAD_DOWN), _axis(JOY_AXIS_LEFT_Y, 1.0)])
	_add("move_left", [_key(KEY_A), _key(KEY_LEFT), _button(JOY_BUTTON_DPAD_LEFT), _axis(JOY_AXIS_LEFT_X, -1.0)])
	_add("move_right", [_key(KEY_D), _key(KEY_RIGHT), _button(JOY_BUTTON_DPAD_RIGHT), _axis(JOY_AXIS_LEFT_X, 1.0)])
	_add("next", [_key(KEY_E), _button(JOY_BUTTON_RIGHT_SHOULDER)])
	_add("previous", [_key(KEY_Q), _button(JOY_BUTTON_LEFT_SHOULDER)])
	if OS.get_environment("INPUT_PROMPTS_MUTATE") == "1":
		# The self test: the harness is only worth anything if a wrong glyph fails it. Jump on a pad becomes B instead of A.
		InputMap.action_erase_events("jump")
		_add("jump", [_key(KEY_SPACE), _button(JOY_BUTTON_B)])
	_run.call_deferred()

func _run() -> void:
	var names: PackedStringArray = []
	var out_dir := ProjectSettings.globalize_path("res://results")
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		if args[i] == "--out" and i + 1 < args.size():
			i += 1
			out_dir = args[i]
		else:
			names.append(args[i].trim_suffix(".html"))
		i += 1
	if names.is_empty():
		for f in DirAccess.get_files_at("res://fixtures"):
			if f.ends_with(".html"):
				names.append(f.get_basename())
		names.sort()
	DirAccess.make_dir_recursive_absolute(out_dir)
	root.size = SIZE
	for k in 12:
		await process_frame
	var failed := 0
	for n in names:
		var path := "res://fixtures/%s.html" % n
		var source := FileAccess.get_file_as_string(path)
		# <meta name="godot-setting" content="project/setting=value"> sets an integer project setting for this fixture.
		var setting := RegEx.create_from_string("name=\"godot-setting\" content=\"([^=\"]*)=([^\"]*)\"").search(source)
		var old_value: Variant = null
		if setting != null:
			old_value = ProjectSettings.get_setting(setting.get_string(1))
			ProjectSettings.set_setting(setting.get_string(1), int(setting.get_string(2)))
		var view: Control = ClassDB.instantiate("HtmlView")
		view.set("content_minimum_size", false)
		root.add_child(view)
		view.position = Vector2.ZERO
		view.size = Vector2(SIZE)
		view.call("load_html_string", source, path)
		view.call("update_now")
		for k in 6:
			await process_frame
		await RenderingServer.frame_post_draw
		var img := root.get_texture().get_image()
		if img == null or img.is_empty():
			printerr("shot: %s: no picture" % n)
			failed += 1
		else:
			img.convert(Image.FORMAT_RGBA8)
			img.save_png("%s/%s.png" % [out_dir, n])
			print("  %s: %dx%d" % [n, img.get_width(), img.get_height()])
		root.remove_child(view)
		view.free()
		if setting != null:
			ProjectSettings.set_setting(setting.get_string(1), old_value)
	print("shot: %d fixtures, %d failed -> %s" % [names.size(), failed, out_dir])
	quit(1 if failed else 0)
