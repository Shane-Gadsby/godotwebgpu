extends RefCounted
## The UI kit's tests. See run_tests.gd for how they are run.
##
## What they show of the API: a screen is built with `Screen.new()` and put in the tree; HtmlUITester drives it like a player (click,
## press_action, type_text) on a clock the test owns; the kit's services (settings, input) are checked against what they change in the
## engine (AudioServer, InputMap, TranslationServer, ProjectSettings) and against the files they save.

const UiKit := preload("res://ui_kit/kit.gd")
const SCREENS := ["main_menu", "pause_menu", "settings", "hud", "inventory", "dialogue", "shop"]
const STYLES := ["clean", "scifi", "fantasy"]

var failures: PackedStringArray = []
## Engine messages a test expects (a string in the message is enough).
var allowed_messages: PackedStringArray = []
var update_goldens := false
var _runner: SceneTree
var _ui: HtmlUITester
var _kit: RefCounted
var _inputs_added: Array[String] = []


func begin(runner: SceneTree, p_update_goldens: bool) -> void:
	_runner = runner
	update_goldens = p_update_goldens
	failures = []
	allowed_messages = []
	_kit = UiKit.get_instance()
	_define_actions()


func end() -> void:
	for a in _inputs_added:
		if InputMap.has_action(a):
			InputMap.erase_action(a)
	_inputs_added.clear()
	_ui = null
	_kit = null


# ---------------------------------------------------------------------------------------------------------------------
# Helpers


func _fail(message: String) -> void:
	failures.append(message)


func _check(condition: bool, message: String) -> bool:
	if not condition:
		failures.append(message)
	return condition


func _eq(actual: Variant, expected: Variant, what: String) -> bool:
	if typeof(actual) == TYPE_FLOAT or typeof(expected) == TYPE_FLOAT:
		if absf(float(actual) - float(expected)) < 0.001:
			return true
	elif actual == expected:
		return true
	failures.append("%s: expected %s, got %s" % [what, str(expected), str(actual)])
	return false


## Collects the tester's failures into this test's.
func _drain(ui: HtmlUITester = null) -> bool:
	var t := ui if ui else _ui
	if t == null or t.get_failure_count() == 0:
		return true
	failures.append_array(t.get_failures())
	t.clear_failures()
	return false


func _define_actions() -> void:
	var defaults := {
		"move_forward": KEY_W, "move_back": KEY_S, "jump": KEY_SPACE, "interact": KEY_E, "attack": KEY_F, "sprint": KEY_SHIFT,
	}
	for action in defaults:
		if not InputMap.has_action(action):
			InputMap.add_action(action)
			_inputs_added.append(action)
			var key := InputEventKey.new()
			key.keycode = defaults[action]
			InputMap.action_add_event(action, key)
			var pad := InputEventJoypadButton.new()
			pad.button_index = JOY_BUTTON_A if action == "jump" else JOY_BUTTON_X
			if action == "move_forward":
				pad = null
			if pad:
				InputMap.action_add_event(action, pad)
	_kit.input.configure([
		{"action": "move_forward", "label": "Move forward", "group": "Movement"},
		{"action": "move_back", "label": "Move back", "group": "Movement"},
		{"action": "jump", "label": "Jump", "group": "Movement"},
		{"action": "sprint", "label": "Sprint", "group": "Movement"},
		{"action": "interact", "label": "Interact", "group": "Actions"},
		{"action": "attack", "label": "Attack", "group": "Actions"},
	])


func _open(screen: String, size: Vector2i = Vector2i(1280, 720)) -> HtmlView:
	_runner.root.size = size
	var view: HtmlView = load("res://ui_kit/screens/%s.gd" % screen).new()
	view.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_runner.host.add_child(view)
	await _runner.process_frame
	await _runner.process_frame
	return view


func _tester(view: HtmlView) -> HtmlUITester:
	_ui = HtmlUITester.create(view)
	_ui.set_print_failures(false)
	_ui.settle()
	return _ui


## The ids or data attributes of what can take focus and is drawn on the page.
func _focusables(view: HtmlView) -> Array[HtmlElement]:
	var out: Array[HtmlElement] = []
	for e in view.query_selector_all("button, input, select, a[href], [tabindex]"):
		if e.has_attribute("disabled") or e.get_attribute("tabindex") == "-1":
			continue
		var r := e.get_bounding_rect()
		if r.size.x <= 0.0 or r.size.y <= 0.0:
			continue
		out.append(e)
	return out


func _key(element: HtmlElement) -> String:
	var owner := element.closest("[action]")
	return "%s#%s[%s%s%s%s%s]" % [element.get_tag_name(), element.get_id(), element.get_attribute("data-setting"),
			element.get_attribute("data-slot"), element.get_attribute("data-choice"), element.get_attribute("data-id"), owner.get_attribute("action") if owner else ""]


## Which controls the arrow actions reach from the first one: from each control reached, focus it and press each direction.
## (`focus()` stands in for the player having got there; what is tested is that every control has a way in.)
func _reach(ui: HtmlUITester, view: HtmlView, reset: Callable = Callable()) -> Dictionary:
	var by_key := {}
	for e in _focusables(view):
		by_key[_key(e)] = e
	var seen := {}
	var queue: Array[String] = []
	var first := ui.get_focused()
	var start: String = _key(first) if first != null else (by_key.keys()[0] if not by_key.is_empty() else "")
	if start.is_empty():
		return seen
	seen[start] = true
	queue.append(start)
	var i := 0
	while i < queue.size():
		var element: HtmlElement = by_key.get(queue[i])
		i += 1
		if element == null:
			continue
		for action in ["ui_down", "ui_up", "ui_right", "ui_left"]:
			if reset.is_valid():
				reset.call()
			element.focus()
			ui.press_action(action)
			var f := ui.get_focused()
			if f != null:
				var k := _key(f)
				if not seen.has(k):
					seen[k] = true
					queue.append(k)
	return seen


func _key_event(code: Key, pressed: bool = true) -> InputEventKey:
	var e := InputEventKey.new()
	e.keycode = code
	e.physical_keycode = code
	e.pressed = pressed
	return e


func _push(event: InputEvent) -> void:
	_runner.root.push_input(event)


# ---------------------------------------------------------------------------------------------------------------------
# Screens load


func test_every_screen_loads_with_no_warnings_in_every_style() -> void:
	var expect := {
		"main_menu": "#continue", "pause_menu": "#resume", "settings": "#panel-video", "hud": "#health",
		"inventory": "#slots", "dialogue": "#text", "shop": "#stock",
	}
	for style in STYLES:
		_kit.set_style(style)
		for screen in SCREENS:
			var view := await _open(screen)
			var ui := _tester(view)
			_check(view.get_css_warnings().is_empty(), "%s/%s: css warnings %s" % [style, screen, str(view.get_css_warnings())])
			_check(ui.exists(expect[screen]), "%s/%s: %s is missing" % [style, screen, expect[screen]])
			_drain(ui)
			_runner.host.remove_child(view)
			view.queue_free()
	_kit.set_style("")


# ---------------------------------------------------------------------------------------------------------------------
# Settings


func test_settings_screen_has_a_row_for_every_setting() -> void:
	var view := await _open("settings")
	var rows := {}
	for e in view.query_selector_all("[data-setting]"):
		rows[e.get_attribute("data-setting")] = true
	for key in _kit.settings.get_keys():
		_check(rows.has(key), "no row for the setting %s" % key)
	for key in rows:
		_check(_kit.settings.get_keys().has(key), "the row for %s names no setting" % key)


## Drives one control the way a player does and returns the settings value afterwards.
func _drive(ui: HtmlUITester, view: HtmlView, key: String) -> void:
	var element := view.query_selector("[data-setting=\"%s\"]" % key)
	var tag := element.get_tag_name()
	var kind := element.get_attribute("type")
	# Show the panel the row is in (a hidden panel has no size, so nothing can be clicked).
	var panel := element.closest("[role=tabpanel]")
	view.show_tab(panel.get_id().trim_prefix("panel-"))
	ui.settle()
	if element.get_attribute("role") == "switch":
		_check(ui.click(element), "click on %s" % key)
	elif kind == "range":
		ui.focus(element)
		ui.press_key(KEY_LEFT)
		ui.press_key(KEY_LEFT)
	else:
		ui.focus(element)
		ui.press_key(KEY_DOWN)
	_drain(ui)


func test_every_setting_changes_through_its_control_and_is_saved() -> void:
	var view := await _open("settings")
	var ui := _tester(view)
	var before := {}
	for key in _kit.settings.get_keys():
		before[key] = _kit.settings.get_value(key)
	var changed := 0
	for key in _kit.settings.get_keys():
		_drive(ui, view, key)
		if _kit.settings.get_value(key) != before[key]:
			changed += 1
		else:
			_fail("driving the control of %s did not change it (still %s)" % [key, str(before[key])])
	_check(changed == _kit.settings.get_keys().size(), "only %d of %d settings changed" % [changed, _kit.settings.get_keys().size()])
	# What the screen saved is what a new run reads.
	var file := ConfigFile.new()
	_check(file.load("user://ui_kit_settings.cfg") == OK, "no settings file was written")
	var fresh := UiKit.Settings.new()
	fresh.load_file()
	for key in _kit.settings.get_keys():
		_eq(fresh.get_value(key), _kit.settings.get_value(key), "%s after a reload" % key)


func test_settings_are_applied_to_the_engine() -> void:
	var s: RefCounted = _kit.settings
	s.set_value("audio/master", 0.5)
	_eq(AudioServer.get_bus_volume_db(AudioServer.get_bus_index("Master")), linear_to_db(0.5), "Master bus volume")
	s.set_value("audio/music", 0.25)
	var music := AudioServer.get_bus_index("Music")
	_check(music >= 0, "the Music bus was not created")
	_eq(AudioServer.get_bus_volume_db(music), linear_to_db(0.25), "Music bus volume")
	s.set_value("audio/music", 0.0)
	_check(AudioServer.is_bus_mute(music), "Music at zero is not muted")
	s.set_value("audio/mute", true)
	_check(AudioServer.is_bus_mute(AudioServer.get_bus_index("Master")), "Mute all did not mute Master")
	s.set_value("audio/mute", false)
	s.set_value("video/ui_scale", 1.25)
	_eq(_runner.root.content_scale_factor, 1.25, "content scale factor")
	s.set_value("video/ui_scale", 1.0)
	s.set_value("video/render_scale", 0.75)
	_eq(_runner.root.scaling_3d_scale, 0.75, "3D render scale")
	s.set_value("video/render_scale", 1.0)
	s.set_value("video/antialiasing", 3)
	_eq(_runner.root.msaa_3d, Viewport.MSAA_4X, "MSAA")
	s.set_value("video/antialiasing", 1)
	_eq(_runner.root.screen_space_aa, Viewport.SCREEN_SPACE_AA_FXAA, "FXAA")
	s.set_value("video/antialiasing", 5)
	_check(_runner.root.use_taa, "TAA")
	s.set_value("video/antialiasing", 0)
	_eq(_runner.root.msaa_3d, Viewport.MSAA_DISABLED, "AA off")
	s.set_value("video/max_fps", 2)
	_eq(Engine.max_fps, 60, "frame limit")
	s.set_value("video/max_fps", 0)
	s.set_value("access/text_scale", 1.5)
	_eq(ProjectSettings.get_setting("html_ui/accessibility/text_scale"), 1.5, "html_ui text scale")
	s.set_value("access/reduced_motion", 2)
	_eq(ProjectSettings.get_setting("html_ui/accessibility/reduced_motion"), 2, "html_ui reduced motion")
	s.set_value("access/contrast", 2)
	_eq(ProjectSettings.get_setting("html_ui/accessibility/contrast"), 2, "html_ui contrast")
	s.set_value("access/color_vision", 3)
	_eq(ProjectSettings.get_setting("html_ui/accessibility/color_vision"), 3, "html_ui colour vision")
	s.set_value("access/reduced_sound", 2)
	_eq(ProjectSettings.get_setting("html_ui/accessibility/reduced_sound"), 2, "html_ui reduced sound")
	s.set_value("language/locale", "fr")
	_eq(TranslationServer.get_locale(), "fr", "locale")
	# Put the project back as the next test expects it.
	s.reset()
	_eq(ProjectSettings.get_setting("html_ui/accessibility/text_scale"), 1.0, "text scale after a reset")


## Window mode, vsync and resolution need a window: a headless run only announces them.
func test_picture_video_settings_reach_the_window() -> void:
	var s: RefCounted = _kit.settings
	s.set_value("video/vsync", 3)
	_eq(DisplayServer.window_get_vsync_mode(), DisplayServer.VSYNC_MAILBOX, "vsync")
	s.set_value("video/vsync", 0)
	_eq(DisplayServer.window_get_vsync_mode(), DisplayServer.VSYNC_DISABLED, "vsync off")
	s.set_value("video/resolution", "1280x720")
	s.set_value("video/mode", 0)
	_eq(_runner.root.size, Vector2i(1280, 720), "window size")
	s.set_value("video/resolution", "1600x900")
	_eq(_runner.root.size, Vector2i(1600, 900), "window size after a change")


func test_settings_load_apply_and_save_across_runs() -> void:
	var s: RefCounted = _kit.settings
	s.set_value("audio/sfx", 0.4)
	s.set_value("gameplay/invert_y", true)
	s.set_value("language/locale", "de")
	s.save()
	# A new run: new objects, the file, applied.
	UiKit.release_instance()
	AudioServer.set_bus_volume_db(AudioServer.get_bus_index("SFX"), 0.0)
	TranslationServer.set_locale("en")
	_kit = UiKit.get_instance()
	_eq(_kit.settings.get_value("audio/sfx"), 0.4, "saved volume")
	_eq(_kit.settings.get_value("gameplay/invert_y"), true, "saved toggle")
	_eq(AudioServer.get_bus_volume_db(AudioServer.get_bus_index("SFX")), linear_to_db(0.4), "volume applied at start")
	_eq(TranslationServer.get_locale(), "de", "locale applied at start")
	_check(_kit.settings.is_default("audio/master"), "an untouched setting is the default")
	_check(not _kit.settings.is_default("audio/sfx"), "a changed setting is not")
	# Only what differs from the defaults is written.
	var file := ConfigFile.new()
	file.load("user://ui_kit_settings.cfg")
	_check(not file.has_section_key("audio", "master"), "a default was written to the file")
	# A bad value in the file is coerced, an unknown key is dropped.
	file.set_value("audio", "music", "not a number")
	file.set_value("audio", "nonsense", 3)
	file.save("user://ui_kit_settings.cfg")
	var fresh := UiKit.Settings.new()
	fresh.load_file()
	_check(is_equal_approx(fresh.get_value("audio/music"), 0.0), "a bad number is read as 0")
	_check(not fresh.get_keys().has("audio/nonsense"), "an unknown key was kept")


# ---------------------------------------------------------------------------------------------------------------------
# Remapping


func _controls() -> HtmlUITester:
	var view := await _open("settings")
	view.show_tab("controls")
	return _tester(view)


func _bind_button(ui: HtmlUITester, action: String, slot: String) -> String:
	return "ui-rebind[action=%s] button[data-slot=%s]" % [action, slot]


func _binding_text(ui: HtmlUITester, action: String, slot: String) -> String:
	return ui.query(_bind_button(ui, action, slot)).text_content


func test_remap_keyboard_through_the_screen() -> void:
	var ui := await _controls()
	_eq(_binding_text(ui, "jump", "keyboard"), "Space", "the default label")
	_check(ui.click(_bind_button(ui, "jump", "keyboard")), "click the binding")
	_check(_kit.input.is_capturing(), "the click did not start a capture")
	_check(ui.assert_visible("#capture"), "the capture dialog is not showing")
	_drain(ui)
	_eq(_binding_text(ui, "jump", "keyboard"), "Press a key...", "the button while listening")
	_push(_key_event(KEY_V))
	_check(not _kit.input.is_capturing(), "the key did not end the capture")
	_check(ui.assert_visible("#capture", false), "the dialog is still showing")
	_drain(ui)
	var e: InputEvent = _kit.input.get_event("jump", "keyboard")
	_check(e != null and e.physical_keycode == KEY_V, "jump is not on V in the InputMap")
	_eq(_binding_text(ui, "jump", "keyboard"), "V", "the new label")
	# The gamepad binding is a different slot and stays.
	_check(_kit.input.get_event("jump", "gamepad") != null, "the gamepad binding was lost")
	# The new key really triggers the action.
	Input.parse_input_event(_key_event(KEY_V))
	Input.flush_buffered_events()
	_check(Input.is_action_pressed("jump"), "pressing V does not press jump")
	Input.parse_input_event(_key_event(KEY_V, false))
	Input.flush_buffered_events()
	# It is saved, and Reset brings the default back.
	var file := ConfigFile.new()
	_check(file.load("user://ui_kit_input.cfg") == OK, "the layout was not saved")
	_check(ui.click("ui-rebind[action=jump] button.reset"), "click reset")
	_eq(_binding_text(ui, "jump", "keyboard"), "Space", "the label after Reset")
	_check(_kit.input.is_default("jump"), "jump is not default after Reset")
	_drain(ui)


func test_remap_escape_cancels_and_mouse_grace_ignores_the_opening_click() -> void:
	var ui := await _controls()
	ui.click(_bind_button(ui, "attack", "keyboard"))
	_push(_key_event(KEY_ESCAPE))
	_check(not _kit.input.is_capturing(), "Escape did not end the capture")
	var e: InputEvent = _kit.input.get_event("attack", "keyboard")
	_check(e != null and e.keycode == KEY_F, "Escape changed the binding")
	_check(ui.assert_visible("#capture", false), "the dialog stayed open")
	# A mouse button counts, but not in the first moments (the click that opened the dialog is still being released).
	ui.click(_bind_button(ui, "attack", "keyboard"))
	var down := InputEventMouseButton.new()
	down.button_index = MOUSE_BUTTON_RIGHT
	down.pressed = true
	_push(down)
	_check(_kit.input.is_capturing(), "a mouse press at once ended the capture")
	OS.delay_msec(350)
	_push(down)
	_check(not _kit.input.is_capturing(), "a later mouse press did not end the capture")
	var m: InputEvent = _kit.input.get_event("attack", "keyboard")
	_check(m is InputEventMouseButton and m.button_index == MOUSE_BUTTON_RIGHT, "attack is not on the right mouse button")
	_eq(_binding_text(ui, "attack", "keyboard"), "Mouse right", "the mouse binding's label")
	_drain(ui)


func test_remap_modifiers_are_part_of_the_binding_and_alone_do_nothing() -> void:
	var ui := await _controls()
	ui.click(_bind_button(ui, "sprint", "keyboard"))
	_push(_key_event(KEY_CTRL))
	_check(_kit.input.is_capturing(), "a modifier alone ended the capture")
	var combo := _key_event(KEY_G)
	combo.ctrl_pressed = true
	_push(combo)
	var e: InputEventKey = _kit.input.get_event("sprint", "keyboard")
	_check(e != null and e.ctrl_pressed and e.physical_keycode == KEY_G, "Ctrl+G was not bound")
	_eq(_binding_text(ui, "sprint", "keyboard"), "Ctrl+G", "the label of a chord")
	_drain(ui)


func test_remap_conflict_swap_replace_and_cancel() -> void:
	var ui := await _controls()
	# Interact is on E. Put Jump on E: a conflict.
	ui.click(_bind_button(ui, "jump", "keyboard"))
	_push(_key_event(KEY_E))
	_check(ui.assert_visible("#conflict"), "no conflict dialog")
	_check(ui.assert_text("#conflict-text", "E is already used by Interact."), "the conflict text")
	_drain(ui)
	var jump_before: InputEvent = _kit.input.get_event("jump", "keyboard")
	_check(jump_before.physical_keycode != KEY_E or jump_before.keycode == KEY_SPACE, "the conflicting binding was applied before the choice")
	# Cancel changes nothing.
	ui.click("#conflict-cancel")
	_check(ui.assert_visible("#conflict", false), "the dialog stayed")
	_eq(_binding_text(ui, "jump", "keyboard"), "Space", "Jump after Cancel")
	_eq(_binding_text(ui, "interact", "keyboard"), "E", "Interact after Cancel")
	# Swap: Jump takes E and Interact takes Space.
	ui.click(_bind_button(ui, "jump", "keyboard"))
	_push(_key_event(KEY_E))
	ui.click("#conflict-swap")
	_eq(_binding_text(ui, "jump", "keyboard"), "E", "Jump after Swap")
	_eq(_binding_text(ui, "interact", "keyboard"), "Space", "Interact after Swap")
	# Replace: Interact takes E back and Jump, which wanted it, is left with nothing.
	ui.click(_bind_button(ui, "interact", "keyboard"))
	_push(_key_event(KEY_E))
	ui.click("#conflict-replace")
	_eq(_binding_text(ui, "interact", "keyboard"), "E", "Interact after Replace")
	_eq(_binding_text(ui, "jump", "keyboard"), "Unbound", "Jump after Replace")
	_check(ui.query("ui-rebind[action=jump] button[data-slot=keyboard]").has_class("-unbound"), "the unbound button has no class")
	_drain(ui)
	# Actions of another context do not clash: a menu action may share a key with a game one.
	_kit.input.configure([{"action": "jump", "label": "Jump"}, {"action": "interact", "label": "Interact", "context": "menu"}])
	_eq(_kit.input.find_conflict("jump", _key_event(KEY_E)), "", "a conflict across contexts")


func test_remap_gamepad_button_and_stick() -> void:
	var ui := await _controls()
	ui.click(_bind_button(ui, "interact", "gamepad"))
	_check(_kit.input.is_capturing() and _kit.input.get_capture_slot() == "gamepad", "a gamepad capture did not start")
	# A key does nothing in a gamepad capture.
	_push(_key_event(KEY_Z))
	_check(_kit.input.is_capturing(), "a key ended a gamepad capture")
	var b := InputEventJoypadButton.new()
	b.button_index = JOY_BUTTON_Y
	b.pressed = true
	_push(b)
	var e: InputEvent = _kit.input.get_event("interact", "gamepad")
	_check(e is InputEventJoypadButton and e.button_index == JOY_BUTTON_Y, "interact is not on Y")
	_eq(_binding_text(ui, "interact", "gamepad"), "North (Y)", "the button's label")
	# A stick binds only when pushed far enough, and as a direction.
	ui.click(_bind_button(ui, "move_forward", "gamepad"))
	var small := InputEventJoypadMotion.new()
	small.axis = JOY_AXIS_LEFT_Y
	small.axis_value = -0.2
	_push(small)
	_check(_kit.input.is_capturing(), "a small stick movement ended the capture")
	var full := InputEventJoypadMotion.new()
	full.axis = JOY_AXIS_LEFT_Y
	full.axis_value = -0.9
	_push(full)
	var m: InputEvent = _kit.input.get_event("move_forward", "gamepad")
	_check(m is InputEventJoypadMotion and m.axis == JOY_AXIS_LEFT_Y and m.axis_value < 0.0, "move_forward is not on stick up")
	_eq(_binding_text(ui, "move_forward", "gamepad"), "Left stick up", "the stick's label")
	# Back cancels a gamepad capture.
	ui.click(_bind_button(ui, "attack", "gamepad"))
	var back := InputEventJoypadButton.new()
	back.button_index = JOY_BUTTON_BACK
	back.pressed = true
	_push(back)
	_check(not _kit.input.is_capturing(), "Back did not cancel")
	_check(_kit.input.get_event("attack", "gamepad") == null or _kit.input.get_event("attack", "gamepad").button_index != JOY_BUTTON_BACK, "Back was bound")
	_drain(ui)


func test_remap_is_saved_and_comes_back_in_a_new_run() -> void:
	var input: RefCounted = _kit.input
	var key := InputEventKey.new()
	key.physical_keycode = KEY_B
	key.shift_pressed = true
	input.bind("jump", "keyboard", key)
	var pad := InputEventJoypadMotion.new()
	pad.axis = JOY_AXIS_TRIGGER_RIGHT
	pad.axis_value = 1.0
	input.bind("jump", "gamepad", pad)
	input.unbind("attack", "keyboard")
	_check(input.save() == OK, "save failed")
	# The file holds plain data, never objects.
	var text := FileAccess.get_file_as_string("user://ui_kit_input.cfg")
	_check(not text.contains("Object("), "the file holds objects: " + text)
	# A new run: the InputMap starts from its defaults, the kit loads the file.
	InputMap.load_from_project_settings()
	UiKit.release_instance()
	_kit = UiKit.get_instance()
	_define_actions()
	_kit.input.load_file()
	var j: InputEventKey = _kit.input.get_event("jump", "keyboard")
	_check(j != null and j.physical_keycode == KEY_B and j.shift_pressed, "Shift+B did not come back")
	var t: InputEvent = _kit.input.get_event("jump", "gamepad")
	_check(t is InputEventJoypadMotion and t.axis == JOY_AXIS_TRIGGER_RIGHT, "the trigger did not come back")
	_check(_kit.input.get_event("attack", "keyboard") == null, "an unbound action came back bound")
	_check(not _kit.input.is_default("jump"), "jump counts as default")
	_kit.input.reset_all()
	_check(_kit.input.is_default("jump") and _kit.input.is_default("attack"), "Reset all did not restore the defaults")
	# A hostile or damaged file does no harm.
	var f := FileAccess.open("user://ui_kit_input.cfg", FileAccess.WRITE)
	f.store_string("[bindings]\njump=\"not a list\"\nattack=[{\"t\": \"nonsense\"}, 5, {\"t\": \"key\", \"p\": 70}]\n")
	f.close()
	_kit.input.load_file()
	var a: InputEventKey = _kit.input.get_event("attack", "keyboard")
	_check(a != null and a.physical_keycode == KEY_F + 0, "a damaged file: attack should keep only its valid event (F)")


# ---------------------------------------------------------------------------------------------------------------------
# Navigation and prompts


## Every control a screen draws can be reached with the arrow actions alone (what a gamepad's D-pad and a keyboard's arrows send).
## `reset` puts a screen whose state depends on the focus (an inventory's selection) back before every step.
func _assert_reaches_all(screen: String, prepare: Callable = Callable(), reset: Callable = Callable()) -> void:
	var view := await _open(screen)
	if prepare.is_valid():
		await prepare.call(view)
	var ui := _tester(view)
	var wanted := {}
	for e in _focusables(view):
		wanted[_key(e)] = e
	var seen := _reach(ui, view, reset.bind(view) if reset.is_valid() else reset)
	for k in wanted:
		_check(seen.has(k), "%s: the arrow actions never reach %s" % [screen, k])
	_check(wanted.size() >= 2, "%s: found %d focusable controls, expected more" % [screen, wanted.size()])
	_drain(ui)


func test_navigation_reaches_every_control_main_menu() -> void:
	await _assert_reaches_all("main_menu")


func test_navigation_reaches_every_control_pause_menu() -> void:
	await _assert_reaches_all("pause_menu")


func test_navigation_reaches_every_control_inventory() -> void:
	await _assert_reaches_all("inventory", func(v: HtmlView): v.set_items([
		{"id": "a", "name": "A", "category": "weapon", "count": 1, "equippable": true},
		{"id": "b", "name": "B", "category": "consumable", "count": 2, "usable": true},
		{"id": "c", "name": "C", "category": "material", "count": 1}]),
		func(v: HtmlView): v.select("a"))


func test_navigation_reaches_every_control_shop() -> void:
	await _assert_reaches_all("shop", func(v: HtmlView): v.open({"stock": [{"id": "p", "name": "P", "price": 5, "stock": 2}, {"id": "q", "name": "Q", "price": 7}], "inventory": [{"id": "r", "name": "R", "price": 1, "count": 1}], "gold": 50}))


func test_navigation_reaches_every_control_on_every_settings_tab() -> void:
	for tab in ["video", "audio", "gameplay", "controls", "access", "language"]:
		await _assert_reaches_all("settings", func(v: HtmlView): v.show_tab(tab))
		_runner.host.get_child(_runner.host.get_child_count() - 1).queue_free()
		await _runner.process_frame


func test_navigation_reaches_every_reply_in_a_dialogue() -> void:
	await _assert_reaches_all("dialogue", func(v: HtmlView):
		_kit.settings.set_value("gameplay/text_speed", 3)
		v.start([{"speaker": "A", "text": "Choose.", "choices": [{"id": "1", "text": "One"}, {"id": "2", "text": "Two"}, {"id": "3", "text": "Three"}]}]))


func test_a_gamepad_dpad_navigates_and_the_prompts_follow_the_device() -> void:
	var view := await _open("main_menu")
	view.grab_focus()
	var ui := _tester(view)
	_check(ui.assert_focused("#continue"), "the first button has no focus at start")
	_drain(ui)
	var down := InputEventJoypadButton.new()
	down.button_index = JOY_BUTTON_DPAD_DOWN
	down.pressed = true
	_push(down)
	ui.settle()
	_check(ui.assert_focused("#new-game"), "D-pad down did not move to the next button")
	var up := InputEventJoypadButton.new()
	up.button_index = JOY_BUTTON_DPAD_UP
	up.pressed = true
	_push(up)
	ui.settle()
	_check(ui.assert_focused("#continue"), "D-pad up did not move back")
	# The prompts show a gamepad glyph now and a key after a key press.
	var prompt := view.query_selector(".ui-actionbar godot-input")
	var gamepad_html := prompt.outer_html
	_check(gamepad_html.contains("svg") or gamepad_html.contains("data-glyph-family"), "the prompt has no glyph: " + gamepad_html)
	_check(not gamepad_html.contains("Arrow"), "a gamepad prompt still says a key name: " + gamepad_html)
	_push(_key_event(KEY_DOWN))
	ui.settle()
	_check(ui.assert_focused("#new-game"), "the arrow key did not move the focus")
	var key_html := view.query_selector(".ui-actionbar godot-input").outer_html
	_check(key_html != gamepad_html, "the prompt did not change when the player went back to the keyboard")
	_drain(ui)


func test_accept_activates_and_cancel_goes_back_on_a_screen_in_a_stack() -> void:
	var stack := HtmlScreenStack.new()
	stack.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	stack.allow_pop_root = false
	_runner.host.add_child(stack)
	var menu: HtmlView = load("res://ui_kit/screens/main_menu.gd").new()
	var opened := [false]
	menu.settings_requested.connect(func(): opened[0] = true)
	stack.push(menu)
	await _runner.process_frame
	var ui := _tester(menu)
	ui.focus("#settings")
	ui.press_action("ui_accept")
	_check(opened[0], "accept on Settings did not emit settings_requested")
	var settings: HtmlView = load("res://ui_kit/screens/settings.gd").new()
	stack.push(settings)
	for i in 30:
		await _runner.process_frame
	_eq(stack.get_depth(), 2, "stack depth with settings open")
	stack.back()
	for i in 60:
		await _runner.process_frame
	_eq(stack.get_depth(), 1, "stack depth after back")
	_drain(ui)


# ---------------------------------------------------------------------------------------------------------------------
# Language and accessibility


func test_changing_the_language_in_the_settings_translates_the_open_screens() -> void:
	var view := await _open("settings")
	var ui := _tester(view)
	view.show_tab("language")
	ui.settle()
	_check(ui.assert_text("h1", "Settings"), "the English heading")
	var select := view.query_selector("#locale")
	_check(select.query_selector_all("option").size() >= 4, "the language list has too few languages")
	ui.focus(select)
	# The list is System language, English, Français ...: two steps down.
	ui.press_key(KEY_DOWN)
	ui.press_key(KEY_DOWN)
	_drain(ui)
	_eq(_kit.settings.get_value("language/locale"), "fr", "the stored locale")
	_eq(TranslationServer.get_locale(), "fr", "the engine's locale")
	ui.settle()
	_check(ui.assert_shown_text("h1", "Paramètres"), "the French heading")
	_check(ui.assert_shown_text("#tab-audio", "Audio"), "a word that is the same")
	_check(ui.assert_shown_text("#tab-gameplay", "Jeu"), "the French tab")
	_check(ui.assert_shown_text("#reset", "Réinitialiser la section"), "the French reset button")
	_drain(ui)


## The messages of the kit: every text in the screens' markup and every tr("...") in its scripts. (Texts a game supplies, such as an
## action's label, are the game's to translate.)
func _kit_messages() -> Dictionary:
	var found := {}
	var tags := RegEx.create_from_string("<[^>]*>")
	var comments := RegEx.create_from_string("(?s)<!--.*?-->")
	var attrs := RegEx.create_from_string("(?:aria-label|title|alt|placeholder|label)=\"([^\"]+)\"")
	var calls := RegEx.create_from_string("\\btr\\(\"((?:[^\"\\\\]|\\\\.)*)\"\\)")
	for dir in ["screens", "components"]:
		for file in DirAccess.get_files_at("res://ui_kit/" + dir):
			var path := "res://ui_kit/%s/%s" % [dir, file]
			var text := FileAccess.get_file_as_string(path)
			if file.ends_with(".html"):
				text = comments.sub(text, "", true)
				for m in attrs.search_all(text):
					found[m.get_string(1)] = path
				text = RegEx.create_from_string("(?s)<title>.*?</title>").sub(text, "", true)
				text = text.replace("<dialog", "\n<dialog")
				var plain := tags.sub(text, "\n", true)
				for line in plain.split("\n"):
					var t := line.strip_edges().xml_unescape()
					if not t.is_empty() and not t.begins_with("&") and not _is_language_neutral(t):
						found[t] = path
			elif file.ends_with(".gd"):
				for m in calls.search_all(text):
					found[m.get_string(1)] = path
	return found


func test_every_text_of_the_kit_has_a_translation_in_every_shipped_language() -> void:
	var messages := _kit_messages()
	_check(messages.size() > 100, "found only %d messages: the scan is broken" % messages.size())
	for locale in ["fr", "de", "es"]:
		var table: Dictionary = UiKit.Strings.TABLE[locale]
		for message: String in messages:
			if not table.has(message):
				_fail("%s has no translation for \"%s\" (%s)" % [locale, message, String(messages[message]).get_file()])
		for message: String in table:
			if not messages.has(message):
				_fail("%s translates \"%s\", which no screen uses" % [locale, message])


## What a translated screen shows is the table's text, for every element of the static markup.
func test_screens_show_the_translations() -> void:
	for locale in ["fr", "de", "es"]:
		TranslationServer.set_locale(locale)
		var table: Dictionary = UiKit.Strings.TABLE[locale]
		for screen in SCREENS:
			var view := await _open(screen)
			var ui := _tester(view)
			var checked := 0
			for tab in (["video", "audio", "gameplay", "controls", "access", "language"] if screen == "settings" else [""]):
				if screen == "settings":
					view.show_tab(tab)
					ui.settle()
				for e in view.query_selector_all("*"):
					if e.get_children().size() > 0 or e.closest("[translate=no]") != null:
						continue
					var source := e.text_content.strip_edges()
					if not table.has(source):
						continue
					var shown := ui.get_shown_text(e)
					if shown.is_empty():
						continue  # not drawn: a closed dialog, another tab
					checked += 1
					if shown.to_lower() != table[source].to_lower():  # some rules write capitals (text-transform)
						_fail("%s/%s: \"%s\" shows \"%s\", expected \"%s\"" % [locale, screen, source, shown, table[source]])
			_check(checked > 0, "%s/%s: no translated text was checked" % [locale, screen])
			_runner.host.remove_child(view)
			view.queue_free()


## Words that are the same in every language the kit ships (names, numbers, symbols).
func _is_language_neutral(text: String) -> bool:
	var plain := RegEx.create_from_string("^[\\d\\s/%.:x\u00d7+\u2212\u21ba\\-]*$")
	return text in ["A", "M", "S", "FXAA", "TAA", "MSAA 2x", "MSAA 4x", "MSAA 8x", "1920 x 1080", "Orrin's Goods", "Marra"] or plain.search(text) != null


func test_the_pseudo_locale_shows_text_that_does_not_fit() -> void:
	UiKit.Strings.install_pseudo()
	TranslationServer.set_locale("en_XA")
	var view := await _open("settings")
	var ui := _tester(view)
	_check(ui.get_shown_text("h1").begins_with("[!!"), "the pseudo-locale did not apply: " + ui.get_shown_text("h1"))
	# Longer text must still sit inside the screen: nothing sticks out past the right edge on any tab.
	for tab in ["video", "audio", "gameplay", "controls", "access", "language"]:
		view.show_tab(tab)
		ui.settle()
		for e in _focusables(view):
			var r := e.get_bounding_rect()
			_check(r.end.x <= 1280.5 and r.position.x >= -0.5, "pseudo-locale %s: %s sticks out of the screen (%s)" % [tab, _key(e), str(r)])
	_drain(ui)


func test_accessibility_settings_change_what_the_screens_draw() -> void:
	var view := await _open("main_menu")
	var ui := _tester(view)
	var title := view.query_selector("#game-title")
	var size_before := float(view.get_computed_style(title, "font-size").trim_suffix("px"))
	var height_before := ui.get_rect("#continue").size.y
	_kit.settings.set_value("access/text_scale", 1.5)
	ui.settle()
	var size_after := float(view.get_computed_style(title, "font-size").trim_suffix("px"))
	_check(absf(size_after / size_before - 1.5) < 0.02, "the title grew %.2f times for a text scale of 1.5 (%f -> %f)" % [size_after / size_before, size_before, size_after])
	_check(ui.get_rect("#continue").size.y > height_before, "the buttons did not grow with the text")
	# Reduced motion turns the screen transitions off.
	_kit.settings.set_value("access/text_scale", 1.0)
	_kit.settings.set_value("access/reduced_motion", 2)
	ui.settle()
	_check(view.get_computed_style(view.get_document_element(), "transition-duration").begins_with("0"), "reduced motion left the page's transition on: " + view.get_computed_style(view.get_document_element(), "transition-duration"))
	_kit.settings.set_value("access/reduced_motion", 1)
	ui.settle()
	_check(not view.get_computed_style(view.get_document_element(), "transition-duration").begins_with("0s"), "motion did not come back")
	_drain(ui)


## The kit's pages have an accessible name and role for what a screen reader needs.
func test_screens_are_labelled_for_a_screen_reader() -> void:
	for screen in ["main_menu", "pause_menu", "settings", "inventory", "shop"]:
		var view := await _open(screen)
		_tester(view)
		var audit: Variant = view.get("accessibility_audit") if false else null
		var main := view.query_selector("main")
		_check(main != null and main.has_attribute("aria-labelledby"), "%s: <main> has no label" % screen)
		for b in view.query_selector_all("button"):
			var name := b.text_content.strip_edges() + b.get_attribute("aria-label") + b.get_attribute("title")
			_check(not name.is_empty(), "%s: a button with no name: %s" % [screen, b.outer_html.left(80)])
		_runner.host.remove_child(view)
		view.queue_free()
	# The Controls tab's buttons carry the action in their name.
	var settings := await _open("settings")
	_tester(settings)
	settings.show_tab("controls")
	var b := settings.query_selector("ui-rebind[action=jump] button[data-slot=keyboard]")
	_check(b.get_attribute("aria-label").begins_with("Jump"), "a binding button's name does not say its action: " + b.get_attribute("aria-label"))
