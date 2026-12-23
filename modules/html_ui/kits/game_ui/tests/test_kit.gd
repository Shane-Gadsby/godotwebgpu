extends RefCounted
## The UI kit's tests. See run_tests.gd for how they are run.
##
## What they show of the API: a screen is built with `Screen.new()` and put in the tree; HtmlUITester drives it like a player (click,
## press_action, type_text) on a clock the test owns; the kit's services (settings, input) are checked against what they change in the
## engine (AudioServer, InputMap, TranslationServer, ProjectSettings) and against the files they save.

const UiKit := preload("res://ui_kit/kit.gd")
const SCREENS := ["main_menu", "pause_menu", "settings", "hud", "inventory", "dialogue", "shop"]
const STYLES := ["clean", "scifi", "fantasy", "neutral"]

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
		if not by_key.has(queue[i]): # a control that only the state turned on (the Equip of a selected item)
			if reset.is_valid():
				reset.call()
			for e in _focusables(view):
				by_key[_key(e)] = e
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
		ui.press_key(KEY_RIGHT)
	# On a window a changed display mode or size asks "Keep these display settings?": keep them.
	if view.get_element_by_id("keep").has_attribute("open"):
		ui.click("#keep-yes")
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
	# Starting the kit with nothing chosen leaves the window as the project made it.
	var before := _runner.root.size
	var mode_before := _runner.root.mode
	UiKit.release_instance()
	_kit = UiKit.get_instance()
	_eq(_runner.root.size, before, "window size after starting the kit")
	_eq(_runner.root.mode, mode_before, "window mode after starting the kit")
	var s: RefCounted = _kit.settings
	s.set_value("video/vsync", 3)
	_eq(DisplayServer.window_get_vsync_mode(), DisplayServer.VSYNC_MAILBOX, "vsync")
	s.set_value("video/vsync", 0)
	_eq(DisplayServer.window_get_vsync_mode(), DisplayServer.VSYNC_DISABLED, "vsync off")
	s.set_value("video/resolution", "1280x720")
	s.set_value("video/mode", 0)
	_eq(_runner.root.size, Vector2i(1280, 720), "window size")
	s.set_value("video/resolution", "1600x900")
	await _frames(4)  # a window manager answers a resize on a later frame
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
		{"id": "c", "name": "C", "category": "material", "count": 1},
		{"id": "b", "name": "B", "category": "consumable", "count": 2, "usable": true},
		{"id": "a", "name": "A", "category": "weapon", "count": 1, "equippable": true}]),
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
	# The list is System language, English, Français ...: two steps right (Down would move to the next row).
	ui.press_key(KEY_RIGHT)
	ui.press_key(KEY_RIGHT)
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
	UiKit.Strings.remove_pseudo()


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
	var moving := view.query_selector(".ui-screen > *")
	_check(not view.get_computed_style(moving, "transition-duration").begins_with("0s"), "the screen's content has no transition to turn off: " + view.get_computed_style(moving, "transition-duration"))
	_kit.settings.set_value("access/text_scale", 1.0)
	_kit.settings.set_value("access/reduced_motion", 2)
	ui.settle()
	_check(view.get_computed_style(moving, "transition-duration").begins_with("0"), "reduced motion left the content's transition on: " + view.get_computed_style(moving, "transition-duration"))
	_kit.settings.set_value("access/reduced_motion", 1)
	ui.settle()
	_check(not view.get_computed_style(moving, "transition-duration").begins_with("0s"), "motion did not come back")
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


# ---------------------------------------------------------------------------------------------------------------------
# Screens: what each one does


func test_hud_shows_what_the_game_tells_it_and_never_takes_input() -> void:
	var view := await _open("hud")
	var ui := _tester(view)
	_check(view.mouse_filter == Control.MOUSE_FILTER_IGNORE, "the HUD takes the mouse")
	view.set_meter("health", 20, 100)
	ui.settle()
	_eq(ui.query("#health .ui-meter-numbers").text_content, "20 / 100", "the meter's numbers")
	_check(ui.query("#health").has_class("-low"), "a meter under a quarter is not marked low")
	var fill := ui.get_rect("#health .ui-meter-fill").size.x
	var track := ui.get_rect("#health .ui-meter-track").size.x
	_check(absf(fill / (track - 2.0) - 0.2) < 0.05, "the fill is %f of the track, expected 0.2" % (fill / track))
	view.set_meter("health", 100, 100)
	ui.settle()
	_check(not ui.query("#health").has_class("-low"), "a full meter is marked low")
	view.set_objective("Reach the lighthouse")
	_check(ui.assert_shown_text("#objective", "Reach the lighthouse"), "objective")
	view.set_ammo(7, 42)
	_check(ui.assert_text("#ammo", "7") and ui.assert_text("#reserve", "/ 42"), "ammo")
	view.show_interact("interact", "Open the door")
	_check(ui.assert_visible("#interact"), "the interact prompt is not showing")
	view.hide_interact()
	_check(ui.assert_visible("#interact", false), "the interact prompt did not hide")
	view.set_hotbar([{"icon": "S", "name": "Sword"}, {"icon": "P", "count": 3}], 1)
	_eq(ui.query_all("#hotbar li").size(), 2, "hotbar slots")
	_check(ui.query("#hotbar li:nth-child(2)").has_class("-selected"), "the selected slot")
	# An icon that is a path is an image (and its name is only what the game gives), a letter stays text.
	view.set_hotbar([{"icon": "res://tests/art/icon.svg", "name": "Axe"}, {"icon": "S"}, {"icon": "res://tests/art/icon.svg"}], 0)
	_eq(ui.query_all("#hotbar li img").size(), 2, "hotbar images")
	_eq(ui.query("#hotbar li:nth-child(1)").get_attribute("aria-label"), "Axe", "the image slot's name")
	_eq(ui.query("#hotbar li:nth-child(2)").get_attribute("aria-label"), "S", "a text icon names itself")
	_eq(ui.query("#hotbar li:nth-child(3)").get_attribute("aria-label"), "", "an image with no name has none")
	ui.settle()
	_check(ui.query("#hotbar li:nth-child(1) img").get_bounding_rect().size.x > 10.0, "the hotbar image has no size: it did not load")
	# Notifications expire and the oldest goes when there are too many.
	for i in 6:
		view.notify("Line %d" % i)
	_eq(view.get_notification_count(), view.MAX_NOTIFICATIONS, "notifications kept")
	view._process(view.NOTIFICATION_SECONDS + 1.0)
	_eq(view.get_notification_count(), 0, "notifications after they expire")
	_eq(ui.query_all("#feed li").size(), 0, "feed items after they expire")
	_drain(ui)


func test_inventory_selects_by_focus_and_acts_on_the_selection() -> void:
	var view := await _open("inventory")
	var ui := _tester(view)
	var used: Array = []
	var equipped: Array = []
	var dropped: Array = []
	view.item_used.connect(func(id): used.append(id))
	view.item_equipped.connect(func(id): equipped.append(id))
	view.item_dropped.connect(func(id): dropped.append(id))
	view.set_gold(250)
	view.set_items([
		{"id": "sword", "name": "Iron sword", "category": "weapon", "rarity": "rare", "count": 1, "equippable": true, "stats": {"Damage": 12}, "description": "Sharp."},
		{"id": "potion", "name": "Potion", "category": "consumable", "count": 3, "usable": true},
		{"id": "pelt", "name": "Wolf pelt", "category": "material", "count": 2, "droppable": false, "icon": "res://tests/art/icon.svg"},
	])
	ui.settle()
	_eq(ui.query_all(".ui-slot .icon img").size(), 1, "an item whose icon is a path shows an image")
	_check(ui.assert_text("#gold", "250"), "gold")
	_eq(ui.query_all(".ui-slot[data-id]").size(), 3, "item slots")
	_check(ui.query_all(".ui-slot.-empty").size() >= 20, "empty slots fill the grid")
	_check(ui.assert_shown_text("#item-name", "Iron sword"), "the first item is selected")
	_check(ui.assert_shown_text("#item-stats li", "Damage12"), "stats")
	_check(not ui.query("#equip").has_attribute("disabled"), "Equip is disabled for a weapon")
	_check(ui.query("#use").has_attribute("disabled"), "Use is enabled for a sword")
	# Moving the focus to a slot selects it, so a gamepad browses the details.
	ui.focus(".ui-slot[data-id=potion]")
	_check(ui.assert_shown_text("#item-name", "Potion"), "focus did not select the potion")
	_check(not ui.query("#use").has_attribute("disabled") and ui.query("#equip").has_attribute("disabled"), "buttons for a consumable")
	_check(ui.click("#use"), "click Use")
	_eq(used, ["potion"], "item_used")
	ui.focus(".ui-slot[data-id=pelt]")
	_check(ui.query("#drop").has_attribute("disabled"), "a quest item can be dropped")
	ui.focus(".ui-slot[data-id=sword]")
	ui.click("#equip")
	ui.click("#drop")
	_eq(equipped, ["sword"], "item_equipped")
	_eq(dropped, ["sword"], "item_dropped")
	# Categories filter the grid, and the shoulder buttons step through them.
	_check(ui.click("[data-category=consumable]"), "click a category")
	_eq(ui.query_all(".ui-slot[data-id]").size(), 1, "slots in a category")
	_check(ui.query("[data-category=consumable]").get_attribute("aria-selected") == "true", "the tab is not marked selected")
	_push(InputEventAction.new())
	var next := InputEventJoypadButton.new()
	next.button_index = JOY_BUTTON_RIGHT_SHOULDER
	next.pressed = true
	_push(next)
	_eq(view._category, "material", "the right bumper did not go to the next category")
	# Taking an item away while it is selected leaves the grid consistent.
	view.set_items([])
	ui.settle()
	_check(ui.assert_visible("#empty"), "an empty category shows no message")
	_check(ui.query("#use").has_attribute("disabled") and ui.query("#drop").has_attribute("disabled"), "buttons with nothing selected")
	_drain(ui)


func test_dialogue_types_out_asks_and_finishes() -> void:
	_kit.settings.set_value("gameplay/text_speed", 1)
	var view := await _open("dialogue")
	var ui := _tester(view)
	var chosen: Array = []
	var finished := [false]
	view.choice_made.connect(func(id, line): chosen.append([id, line]))
	view.finished.connect(func(): finished[0] = true)
	view.start([
		{"speaker": "Marra", "text": "The lantern is failing."},
		{"speaker": "Marra", "text": "Will you carry it?", "choices": [{"id": "yes", "text": "I will."}, {"id": "no", "text": "No.", "goto": 3}]},
		{"speaker": "Marra", "text": "Go now."},
		{"speaker": "Marra", "text": "Then stay."},
	])
	ui.settle()
	_check(view.is_typing(), "the line did not start typing")
	_check(ui.get_shown_text("#text").length() < "The lantern is failing.".length(), "the whole line showed at once")
	_check(ui.assert_shown_text("#speaker", "Marra"), "speaker")
	# Accept finishes the line, accept again moves on.
	view.advance()
	_check(not view.is_typing(), "accept did not finish the line")
	_check(ui.assert_shown_text("#text", "The lantern is failing."), "the finished line")
	_check(ui.assert_visible("#advance"), "no continue prompt")
	view.advance()
	view.advance()
	_check(ui.assert_shown_text("#text", "Will you carry it?"), "second line")
	_eq(ui.query_all("[data-choice]").size(), 2, "replies")
	_check(ui.assert_visible("#advance", false), "the continue prompt shows while replies wait")
	_check(ui.assert_focused("[data-choice=\"0\"]"), "the first reply has no focus")
	# A reply can be chosen by its number.
	_push(_key_event(KEY_2))
	_eq(chosen, [["no", 1]], "choice_made")
	_check(ui.assert_shown_text("#text", "") or view.is_typing(), "goto jumps to the named line")
	view.advance()
	_check(ui.assert_shown_text("#text", "Then stay."), "the line jumped to")
	view.advance()
	view.advance()
	_check(finished[0], "finished was not emitted")
	_drain(ui)
	# Instant speed and reduced motion show the line whole.
	_kit.settings.set_value("gameplay/text_speed", 3)
	var view2 := await _open("dialogue")
	var ui2 := _tester(view2)
	view2.start([{"speaker": "A", "text": "All at once."}])
	_check(not view2.is_typing(), "instant speed types")
	_check(ui2.assert_shown_text("#text", "All at once."), "instant text")
	_kit.settings.set_value("gameplay/text_speed", 0)
	_kit.settings.set_value("access/reduced_motion", 2)
	view2.start([{"speaker": "A", "text": "Reduced motion."}])
	_check(not view2.is_typing(), "reduced motion types")
	_drain(ui2)


func test_talk_box_plays_a_talk_file() -> void:
	# The box is a page bound to a DialogueRunner: the file says who speaks, what they say and what can be answered.
	_kit.settings.set_value("gameplay/text_speed", 3)
	var talk := DialogueResource.new()
	talk.source = "\n".join([
		"speaker marra \"Marra\" portrait:res://tests/art/icon.svg color:#e6b450",
		"node start {",
		"    cue camera close_up",
		"    marra (hopeful): Will you carry it?  #id:t-0001",
		"    - I will.  #id:t-0002 {",
		"        set Quest.lantern = \"carried\"",
		"        marra: Then take it, [b]and mind the wick[/b].  #id:t-0003",
		"    }",
		"    - I can buy oil.  [if false] [locked \"Costs 3 coins\"]  #id:t-0004 {",
		"        -> END",
		"    }",
		"}",
	])
	_check(talk.is_valid(), "the file has problems: %s" % str(talk.get_problems(false)))
	var quest := {"lantern": ""}
	var cues: Array = []
	var ended := [""]
	var view := await _open("talk")
	var ui := _tester(view)
	view.cue.connect(func(n, a): cues.append([n, a]))
	view.finished.connect(func(reason): ended[0] = reason)
	_check(view.get_css_warnings().is_empty(), "css warnings %s" % str(view.get_css_warnings()))
	_check(ui.assert_visible(".ui-talk", false), "the box shows before anything is said")
	_eq(view.play(talk, "start", {"Quest": quest}), OK, "play")
	ui.settle()
	_eq(cues, [["camera", ["close_up"]]], "the cue reached the game")
	_check(ui.assert_visible(".ui-talk"), "the box does not show while a line is said")
	_check(ui.assert_shown_text("#speaker", "Marra"), "speaker")
	_check(ui.assert_shown_text("#text", "Will you carry it?"), "the line")
	_eq(ui.query(".ui-talk").get_attribute("data-mood"), "hopeful", "the mood is an attribute of the page")
	_check(ui.exists("#portrait img"), "the speaker's portrait")
	_check(ui.assert_visible("#advance"), "the continue prompt shows on a line")
	view.advance()
	ui.settle()
	_eq(ui.query_all(".dlg-choice").size(), 2, "choices")
	_check(ui.assert_visible("#advance", false), "the continue prompt shows while choices wait")
	_check(ui.query_all(".dlg-choice")[1].get_attribute("aria-disabled") == "true", "a locked choice says it is disabled, and stays focusable to be read")
	_check(ui.query(".dlg-reason").get_text_content() == "Costs 3 coins", "its reason shows")
	await _runner.process_frame
	ui.settle()
	_check(ui.assert_focused(".dlg-choice"), "the first choice has the focus")
	_push(_key_event(KEY_1))
	ui.settle()
	_eq(quest["lantern"], "carried", "set reached what the game passed in")
	_check(ui.assert_shown_text("#text", "Then take it, and mind the wick."), "the answer's line")
	_check(ui.query("#text b") != null, "[b] became bold markup")
	_eq(ui.query_all(".dlg-choice").size(), 0, "no choices once one is taken")
	view.advance()
	ui.settle()
	_eq(ended[0], "end", "finished")
	_check(ui.assert_visible(".ui-talk", false), "the box goes when the talk ends")
	_drain(ui)


func test_talk_box_copes_with_long_pseudo_localised_text() -> void:
	# Pseudo-localisation (task 759): every line accented and about 40% longer, to see what a long translation does to the box.
	_kit.settings.set_value("gameplay/text_speed", 3)
	var talk := DialogueResource.new()
	talk.source = "\n".join([
		"speaker marra \"Marra\" color:#e6b450",
		"node start {",
		"    marra: The lantern is failing and the wick is nearly gone, so will you carry it up the stairs for me before the fog comes in?  #id:p-0001",
		"    - I will carry it up the stairs right now, and I will mind the wick.  #id:p-0002 {",
		"        -> END",
		"    }",
		"}",
	])
	_check(talk.is_valid(), "the file has problems: %s" % str(talk.get_problems(false)))
	var view := await _open("talk")
	var ui := _tester(view)
	view.pseudo_localisation = DialogueLocalisation.PSEUDO_BOTH
	_eq(view.play(talk, "start"), OK, "play")
	ui.settle()
	var shown: String = view.dialogue.plain
	_check(shown.begins_with("\u00ab") and shown.ends_with("\u00bb"), "the line is lengthened and marked at both ends: %s" % shown)
	_check(shown.length() > 130 * 1.3, "the line is longer than it was")
	_check(ui.assert_visible(".ui-talk"), "the box shows")
	var viewport := Vector2(1280, 720)
	var r := ui.get_rect(".ui-talk")
	_check(r.position.x >= -0.5 and r.end.x <= viewport.x + 0.5 and r.end.y <= viewport.y + 0.5, "the box stays on the screen with the long line: %s" % str(r))
	var text_rect := ui.get_rect("#text")
	_check(text_rect.end.y <= viewport.y + 0.5 and text_rect.end.x <= r.end.x + 0.5, "the text stays inside the box: %s in %s" % [str(text_rect), str(r)])
	view.advance()
	ui.settle()
	_eq(ui.query_all(".dlg-choice").size(), 1, "the choice shows")
	var choice_rect := ui.get_rect(".dlg-choice")
	_check(choice_rect.end.x <= viewport.x + 0.5 and choice_rect.end.y <= viewport.y + 0.5, "the long choice stays on the screen: %s" % str(choice_rect))
	view.pseudo_localisation = DialogueLocalisation.PSEUDO_OFF
	_drain(ui)


# ---------------------------------------------------------------------------------------------------------------------
# The six dialogue templates (screens/talk*.gd), driven through DialogueRunner with the conversations of modules/dialogue/examples


const TALK_SCREENS := ["talk", "talk_bubbles", "talk_novel", "talk_wheel", "talk_subtitles", "talk_chat"]


class Lamp:
	extends RefCounted
	var oil := 0
	var dimmed := false

	func dim_lamp() -> void:
		dimmed = true


func _example_dir() -> String:
	return (ProjectSettings.globalize_path("res://").path_join("../../../dialogue/examples/").simplify_path() + "/")


## A conversation of the module's examples, with its `res://dialogue/` paths pointed at the examples folder.
func _example(file_name: String) -> DialogueResource:
	var dir := _example_dir()
	var talk := DialogueResource.new()
	talk.source = FileAccess.get_file_as_string(dir + file_name).replace("res://dialogue/", dir)
	return talk


func _talk_context(coins := 1, met_keeper := false) -> Dictionary:
	return {"Quest": {"met_keeper": met_keeper, "lantern": "", "keeper_story": false}, "Player": {"coins": coins}, "Lighthouse": Lamp.new()}


func _play_marra(view: Variant, context: Dictionary) -> int:
	view.dialogue.resources = {"keeper_hall": _example("keeper_hall.talk")}
	return view.play(_example("marra.talk"), "start", context)


func _talk_text(lines: Array) -> DialogueResource:
	var talk := DialogueResource.new()
	talk.source = "\n".join(lines)
	_check(talk.is_valid(), "the test file has problems: %s" % str(talk.get_problems(false)))
	return talk


func test_every_talk_template_plays_a_conversation_by_itself() -> void:
	_kit.settings.set_value("gameplay/text_speed", 3)
	for screen in TALK_SCREENS:
		if screen == "talk_chat":
			continue # lines arrive after the typing dots: its own test
		var view := await _open(screen)
		var ui := _tester(view)
		view.auto = false
		_check(view.get_css_warnings().is_empty(), "%s: css warnings %s" % [screen, str(view.get_css_warnings())])
		_check(ui.assert_visible(".dlg", false), "%s: nothing shows before a conversation" % screen)
		var context := _talk_context()
		_eq(_play_marra(view, context), OK, "%s: play" % screen)
		ui.settle()
		_check(ui.assert_visible(".dlg"), "%s: shows while a line is said" % screen)
		_check(ui.assert_shown_text("#text", "The lantern is failing."), "%s: the line" % screen)
		_eq(ui.query(".dlg").get_attribute("data-speaker"), "marra", "%s: the speaker is an attribute of the page" % screen)
		_eq(ui.query(".dlg").get_attribute("data-mood"), "tired", "%s: so is the mood" % screen)
		view.advance()
		view.advance()
		ui.settle()
		var choices := ui.query_all(".dlg-choice")
		_eq(choices.size(), 3, "%s: the replies that can show (the keeper is hidden)" % screen)
		if choices.size() == 3:
			_check(not choices[0].has_attribute("aria-disabled"), "%s: an open reply is not marked disabled" % screen)
			_eq(choices[2].get_attribute("aria-disabled"), "true", "%s: a locked reply says it is disabled, and stays focusable to be read" % screen)
			_check(choices[2].has_class("locked"), "%s: and is styled as locked" % screen)
			_check(not choices[2].has_attribute("disabled"), "%s: a locked reply is not a disabled button, so a pad can reach it" % screen)
			_eq(choices[2].query_selector(".dlg-reason").get_text_content(), "Costs 3 coins", "%s: it says why" % screen)
		await _runner.process_frame
		ui.settle()
		_check(ui.assert_focused(".dlg-choice"), "%s: the first reply has the focus" % screen)
		_push(_key_event(KEY_3))
		ui.settle()
		_check(ui.query_all(".dlg-choice").size() == 3, "%s: a locked reply cannot be taken by its number" % screen)
		_push(_key_event(KEY_2))
		ui.settle()
		_check(ui.assert_shown_text("#text", "Then it goes dark with me."), "%s: the reply took the conversation on" % screen)
		_eq(ui.query_all(".dlg-choice").size(), 0, "%s: no replies once one is taken" % screen)
		view.stop()
		ui.settle()
		_check(ui.assert_visible(".dlg", false), "%s: gone when the conversation ends" % screen)
		_drain(ui)
		_runner.host.remove_child(view)
		view.queue_free()


func test_talk_page_needs_no_script_with_a_bare_runner_as_its_model() -> void:
	_kit.settings.set_value("gameplay/text_speed", 3)
	for page in ["talk", "talk_wheel", "talk_bubbles", "talk_subtitles"]:
		var view := HtmlView.new()
		view.document = load("res://ui_kit/screens/%s.html" % page)
		_kit.prepare_view(view)
		var runner := DialogueRunner.new()
		view.add_child(runner)
		view.model = runner
		view.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
		_runner.host.add_child(view)
		await _runner.process_frame
		var ui := _tester(view)
		var context := _talk_context()
		runner.resources = {"keeper_hall": _example("keeper_hall.talk")}
		_eq(runner.start(_example("marra.talk"), "start", context), OK, "%s: start" % page)
		ui.settle()
		_check(ui.assert_shown_text("#text", "The lantern is failing."), "%s: a bare runner fills the page" % page)
		ui.click("#text")
		ui.settle()
		_check(ui.assert_shown_text("#text", "Will you carry it?"), "%s: a click on the line goes on" % page)
		runner.advance()
		ui.settle()
		_eq(ui.query_all(".dlg-choice").size(), 3, "%s: replies" % page)
		ui.click(".dlg-choice")
		ui.settle()
		_eq(context["Quest"]["lantern"], "carried", "%s: a click on a reply took it, and set reached the game" % page)
		_check(context["Lighthouse"].dimmed, "%s: do reached the game" % page)
		_drain(ui)
		_runner.host.remove_child(view)
		view.queue_free()


func test_talk_bubbles_follow_their_speaker_and_replies_follow_the_player() -> void:
	_kit.settings.set_value("gameplay/text_speed", 3)
	var view := await _open("talk_bubbles")
	var ui := _tester(view)
	var head := Node2D.new()
	head.position = Vector2(400, 300)
	_runner.host.add_child(head)
	var player := Node2D.new()
	player.position = Vector2(900, 420)
	_runner.host.add_child(player)
	view.anchor_speaker("marra", head)
	view.reply_anchor = player
	var talk := _talk_text([
		"speaker marra \"Marra\"", "speaker sven \"Sven\"",
		"node start {",
		"    marra: Over here.  #id:b-0001",
		"    sven: Nobody is anchored to me.  #id:b-0002",
		"    - Fine.  #id:b-0003 {",
		"        -> END",
		"    }",
		"}",
	])
	_eq(view.play(talk, "start"), OK, "play")
	ui.settle()
	await _runner.process_frame
	ui.settle()
	var bubble: HtmlElement = view.el("bubble")
	_check(not bubble.has_attribute("data-free"), "an anchored speaker's bubble is placed by follow()")
	var rect := bubble.get_transformed_bounding_rect()
	_check(absf(rect.get_center().x - 400.0) < 3.0, "the bubble is centred on its speaker: %s" % str(rect))
	_check(rect.end.y <= 300.0 and rect.end.y > 270.0, "and sits just above: %s" % str(rect))
	head.position = Vector2(700, 250)
	await _runner.process_frame
	await _runner.process_frame
	ui.settle()
	_check(absf(bubble.get_transformed_bounding_rect().get_center().x - 700.0) < 3.0, "the bubble goes with its speaker: %s" % str(bubble.get_transformed_bounding_rect()))
	view.advance()
	ui.settle()
	_check(bubble.has_attribute("data-free"), "a speaker with no anchor gets the bubble at the top centre")
	_check(absf(bubble.get_transformed_bounding_rect().get_center().x - 640.0) < 3.0, "centred: %s" % str(bubble.get_transformed_bounding_rect()))
	view.advance()
	ui.settle()
	await _runner.process_frame
	ui.settle()
	var replies: Rect2 = view.el("replies").get_transformed_bounding_rect()
	_check(absf(replies.get_center().x - 900.0) < 3.0 and replies.end.y <= 420.0, "the replies sit above the player: %s" % str(replies))
	_drain(ui)
	head.queue_free()
	player.queue_free()


func test_talk_novel_puts_speakers_on_a_stage_with_moods_auto_skip_and_a_backlog() -> void:
	_kit.settings.set_value("gameplay/text_speed", 3)
	var view := await _open("talk_novel")
	var ui := _tester(view)
	var art := "res://tests/art/icon.svg"
	var talk := _talk_text([
		"speaker marra \"Marra\" side:left sprite:%s sprite_afraid:%s color:#e6b450" % [art, art],
		"speaker sven \"Sven\" side:right sprite:%s" % art,
		"node start {",
		"    marra (hopeful): One.  #id:n-0001",
		"    sven: Two.  #id:n-0002",
		"    marra (afraid): Three.  #id:n-0003",
		"    cue stage exit sven",
		"    - Go on.  #id:n-0004 {",
		"        -> END",
		"    }",
		"}",
	])
	_eq(view.play(talk, "start"), OK, "play")
	ui.settle()
	_eq(ui.query_all(".dlg-sprite").size(), 1, "one on stage")
	_check(ui.query(".dlg-sprite").has_class("speaking") and ui.query(".dlg-sprite").get_attribute("data-side") == "left", "the speaker is on their side, bright")
	view.advance()
	ui.settle()
	_eq(ui.query_all(".dlg-sprite").size(), 2, "two on stage")
	_check(ui.query('.dlg-sprite[data-side="right"]').has_class("speaking") and not ui.query('.dlg-sprite[data-side="left"]').has_class("speaking"), "the one who speaks is bright, the other dims")
	view.advance()
	ui.settle()
	_eq(ui.query('.dlg-sprite[data-side="left"]').get_attribute("data-mood"), "afraid", "the sprite follows the mood")
	_eq(view.history.size(), 3, "the history keeps what was said")
	_eq(ui.query_all("#log .dlg-msg").size(), 3, "the backlog lists it")
	view.advance()
	ui.settle()
	_eq(ui.query_all(".dlg-sprite").size(), 1, "cue stage exit takes Sven off")
	_check(ui.assert_visible(".dlg-choice"), "the reply shows")
	ui.click("#log-button")
	ui.settle()
	_check(view.el("backlog").has_attribute("open"), "Log opens the backlog")
	view.close_backlog()
	ui.settle()
	_check(not view.el("backlog").has_attribute("open"), "and Close shuts it")
	# Auto and Skip.
	view.stop()
	_eq(view.play(talk, "start"), OK, "play again")
	view.toggle_auto()
	_eq(view.el("auto-button").get_attribute("aria-pressed"), "true", "Auto says it is on")
	view._process(0.2)
	_eq(view.dialogue.speaker_id, "marra", "Auto waits for the line to be read")
	view._process(5.0)
	_eq(view.dialogue.speaker_id, "sven", "then goes on by itself")
	view.toggle_auto()
	view.toggle_skip()
	for i in 6:
		view._process(0.1)
	_check(view.dialogue.has_choices, "Skip goes on through the lines")
	_check(not view.skip, "and stops at the replies, switching itself off")
	_drain(ui)


func test_talk_wheel_places_replies_round_a_hub_and_follows_the_stick() -> void:
	_kit.settings.set_value("gameplay/text_speed", 3)
	var view := await _open("talk_wheel")
	var ui := _tester(view)
	_play_marra(view, _talk_context(1, true))
	view.advance()
	view.advance()
	ui.settle()
	var items := ui.query_all(".dlg-choices > li")
	_eq(items.size(), 4, "four replies")
	_eq(ui.query(".dlg-choices").get_attribute("data-n"), "4", "the list says how many")
	var hub := ui.query(".dlg-hub").get_transformed_bounding_rect().get_center()
	var centres: Array[Vector2] = []
	for i in items.size():
		centres.append(items[i].get_transformed_bounding_rect().get_center())
	for i in centres.size():
		_check(centres[i].distance_to(hub) > 120.0, "reply %d sits away from the hub: %s" % [i, str(centres[i] - hub)])
		for j in range(i + 1, centres.size()):
			_check(centres[i].distance_to(centres[j]) > 60.0, "replies %d and %d are apart" % [i, j])
	_check(centres[0].x < hub.x and centres[1].x > hub.x and centres[2].x > hub.x and centres[3].x < hub.x, "the first is left of the top and the rest follow clockwise: %s" % str(centres))
	var places: Array = [Vector2(-1, -1), Vector2(1, -1), Vector2(1, 1), Vector2(-1, 1)]
	_eq(view.best_toward(Vector2(1, -0.2), places), 1, "a stick pushed right points at the right-hand reply")
	_eq(view.best_toward(Vector2(-0.3, 1), places), 3, "down and left")
	_eq(view.best_toward(Vector2.ZERO, []), -1, "no replies, no answer")
	var motion := InputEventJoypadMotion.new()
	motion.axis = JOY_AXIS_LEFT_X
	motion.axis_value = 1.0
	_push(motion)
	var motion_y := InputEventJoypadMotion.new()
	motion_y.axis = JOY_AXIS_LEFT_Y
	motion_y.axis_value = 0.0
	_push(motion_y)
	ui.settle()
	var focused := ui.get_focused()
	_check(focused != null and focused.get_transformed_bounding_rect().get_center().x > hub.x, "the stick pushed right focuses a reply on the right")
	var before := ui.get_focused()
	ui.press_action("ui_left")
	ui.settle()
	_check(ui.get_focused() != before and ui.get_focused().get_transformed_bounding_rect().get_center().x < before.get_transformed_bounding_rect().get_center().x, "the D-pad moves to the reply on the left")
	_drain(ui)


func test_talk_subtitles_go_on_by_themselves_and_a_timed_reply_takes_the_fallback() -> void:
	_kit.settings.set_value("gameplay/text_speed", 3)
	var view := await _open("talk_subtitles")
	var ui := _tester(view)
	_check(view.auto, "subtitles run by themselves")
	var talk := _example("harbour_barks.talk")
	view.dialogue.resources = {"shared": _example("shared.talk")}
	view.dialogue.set_seed(1)
	_eq(view.play(talk, "shout_from_boat", {"Harbour": {"noise": 0}}), OK, "a bark node")
	ui.settle()
	_eq(view.dialogue.speaker_id, "skipper", "the first line")
	_check(ui.query("#speaker").get_text_content() == "Skipper", "the cast file's name is shown: %s" % ui.query("#speaker").get_text_content())
	view._process(0.3)
	_eq(view.dialogue.speaker_id, "skipper", "a line is read before it goes")
	for i in 40:
		view._process(0.5)
	_check(not view.dialogue.is_active(), "the bark played itself out and ended")
	_check(ui.assert_visible(".dlg", false), "and the captions went")
	# A timed reply.
	var lamp := _talk_context()
	view.choice_timeout = 4.0
	_play_marra(view, lamp)
	view.auto = false
	view.advance()
	view.advance()
	ui.settle()
	_check(view.dialogue.has_choices, "replies wait")
	_check(view.query_selector(".dlg").has_attribute("data-timed"), "the page says the reply is timed")
	_check(ui.assert_visible(".dlg-timer"), "and the timer shows")
	view._process(2.0)
	_check(view.dialogue.has_choices, "half the time is not enough to decide it")
	view._process(2.5)
	ui.settle()
	_eq(lamp["Quest"]["lantern"], "carried", "when time runs out the first reply that can be taken is taken")
	_check(not view.query_selector(".dlg").has_attribute("data-timed"), "and the timer goes")
	# [fallback] is preferred.
	view.stop()
	_eq(view.play(_talk_text([
		"speaker a \"A\"",
		"node start {", "    a: Well?  #id:s-0001", "    - Yes.  #id:s-0002 {", "        -> END", "    }", "    - [fallback]  #id:s-0003 {", "        -> END", "    }", "}",
	]), "start"), OK, "play")
	view.auto = false
	view.advance()
	_check(view.dialogue.has_choices, "a [fallback] reply shows only when nothing else can be taken")
	_drain(ui)


func test_talk_chat_types_then_delivers_follows_the_newest_and_waits_when_read_back() -> void:
	_kit.settings.set_value("gameplay/text_speed", 3)
	_kit.settings.set_value("access/reduced_motion", 1)
	var view := await _open("talk_chat")
	var ui := _tester(view)
	var context := _talk_context()
	_eq(_play_marra(view, context), OK, "play")
	ui.settle()
	_check(not view.el("typing").has_attribute("hidden"), "the dots show while the first message is 'typed'")
	_eq(view.history.size(), 0, "and nothing has arrived")
	view._process(0.2)
	_eq(view.history.size(), 0, "not yet")
	view._process(2.5)
	ui.settle()
	_eq(view.history.size(), 1, "the message arrived")
	_check(not view.el("typing").has_attribute("hidden"), "the dots are back for the next line")
	view._process(2.5)
	ui.settle()
	_eq(view.history.size(), 2, "the second arrived")
	_check(view.el("typing").has_attribute("hidden"), "no dots while it is the player's turn")
	_check(view.dialogue.has_choices, "the replies wait")
	_eq(ui.query_all("#log .dlg-msg").size(), 2, "both are rows of the log")
	_eq(ui.query_all("#log .dlg-msg")[0].get_attribute("data-side"), "left", "the other side is on the left")
	_push(_key_event(KEY_1))
	ui.settle()
	_eq(view.history.size(), 3, "a reply becomes a message")
	_eq(view.history[2]["side"], "right", "on the right")
	_eq(view.history[2]["plain"], "I will.", "with its own words")
	_check(view.get_log_text().begins_with("Marra: The lantern is failing.\nMarra: Will you carry it?\n> I will."), "the log as text: %s" % view.get_log_text())
	# The log follows the newest message, unless the player scrolled up to read.
	for i in 30:
		view._add_history({"kind": "line", "speaker": "Marra", "speaker_id": "marra", "plain": "Filler %d" % i, "html": "Filler %d" % i, "color": "", "mood": "", "portrait": "", "side": "left"})
	await _runner.process_frame
	await _runner.process_frame
	ui.settle()
	var log: HtmlElement = view.el("log")
	var bottom := log.get_scroll_size().y - log.get_bounding_rect().size.y
	_check(bottom > 100.0, "the log is longer than its window (%f)" % bottom)
	_check(log.get_scroll_position().y >= bottom - 14.0, "it stayed at the newest: %s of %f" % [str(log.get_scroll_position().y), bottom])
	log.scroll_to(Vector2.ZERO, 0)
	ui.settle()
	view._add_history({"kind": "line", "speaker": "Marra", "speaker_id": "marra", "plain": "Late", "html": "Late", "color": "", "mood": "", "portrait": "", "side": "left"})
	await _runner.process_frame
	await _runner.process_frame
	ui.settle()
	_check(log.get_scroll_position().y < 20.0, "a reader who scrolled up is not pulled down")
	_check(not view.el("more").has_attribute("hidden"), "the New messages button waits for them")
	ui.click("#more")
	await _runner.process_frame
	ui.settle()
	_check(log.get_scroll_position().y >= bottom - 14.0, "and takes them to the newest")
	_kit.settings.set_value("access/reduced_motion", 0)
	_drain(ui)


func test_talk_themes_restyle_every_template_and_outlast_a_kit_style_change() -> void:
	_kit.settings.set_value("gameplay/text_speed", 3)
	var accents := {}
	for theme in ["light", "dark", "parchment", "scifi"]:
		for screen in TALK_SCREENS:
			var view := await _open(screen)
			var ui := _tester(view)
			view.dialogue_theme = theme
			ui.settle()
			_check(view.get_css_warnings().is_empty(), "%s/%s: css warnings %s" % [theme, screen, str(view.get_css_warnings())])
			var accent := String(view.query_selector(".dlg").get_computed_style("--dlg-accent")).strip_edges().to_lower()
			if screen == "talk":
				accents[theme] = accent
			_check(accent != "" and accent == accents.get(theme, accent), "%s/%s: the theme's accent reaches the page (%s)" % [theme, screen, accent])
			_drain(ui)
			_runner.host.remove_child(view)
			view.queue_free()
	_eq(accents.size(), 4, "four themes")
	var seen := {}
	for t in accents:
		seen[accents[t]] = true
	_eq(seen.size(), 4, "each with an accent of its own: %s" % str(accents))
	var view := await _open("talk")
	var ui := _tester(view)
	view.dialogue_theme = "scifi"
	_kit.set_style("fantasy")
	ui.settle()
	_eq(String(view.query_selector(".dlg").get_computed_style("--dlg-accent")).strip_edges().to_lower(), accents["scifi"], "a theme stays when the kit's style changes")
	_kit.set_style("clean")
	view.dialogue_theme = ""
	ui.settle()
	_eq(String(view.query_selector(".dlg").get_computed_style("--dlg-accent")), "", "no theme, no --dlg-accent: the page follows the kit's tokens")
	_drain(ui)


func test_talk_templates_have_names_for_a_screen_reader_and_big_enough_targets() -> void:
	_kit.settings.set_value("gameplay/text_speed", 3)
	for screen in TALK_SCREENS:
		var view := await _open(screen)
		var ui := _tester(view)
		view.auto = false
		_play_marra(view, _talk_context())
		if screen == "talk_chat":
			view._process(2.5)
			view._process(2.5)
		else:
			view.advance()
			view.advance()
		ui.settle()
		# The page is transparent over the game; the audit measures text against white when nothing is behind it, so give it a scene.
		view.get_document_element().set_style("background-color", "#1c2230")
		ui.settle()
		var problems: Array = []
		for p in view.audit_accessibility():
			if p["severity"] == "error":
				problems.append("%s %s" % [p["type"], p["selector"]])
		_check(problems.is_empty(), "%s: accessibility errors %s" % [screen, str(problems)])
		var tree := view.get_accessibility_tree_text()
		_check(tree.contains("Replies") or tree.contains("replies"), "%s: the replies are a named list: %s" % [screen, tree])
		_check(tree.contains("I can buy oil.") and tree.contains("Costs 3 coins"), "%s: a locked reply is read with its reason" % screen)
		if screen != "talk_chat":
			_check(tree.contains("Will you carry it?"), "%s: the line is read whole: %s" % [screen, tree])
		_drain(ui)
		_runner.host.remove_child(view)
		view.queue_free()


func test_talk_starter_is_a_working_page_and_the_customising_page_lists_every_variable() -> void:
	_kit.settings.set_value("gameplay/text_speed", 3)
	var view: Variant = load("res://ui_kit/dialogue/starter/starter.gd").new()
	view.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_runner.host.add_child(view)
	await _runner.process_frame
	var ui := _tester(view)
	_check(view.get_css_warnings().is_empty(), "starter: css warnings %s" % str(view.get_css_warnings()))
	_eq(_play_marra(view, _talk_context()), OK, "play")
	ui.settle()
	_check(ui.assert_shown_text("#text", "The lantern is failing."), "the starter shows the line")
	view.advance()
	view.advance()
	ui.settle()
	_eq(ui.query_all(".dlg-choice").size(), 3, "and the replies")
	_drain(ui)
	# Every --dlg-* variable that a sheet, a page or a script names is on the customising page, and every one on it is used.
	var dir := "res://ui_kit/dialogue/"
	var used := {}
	var re := RegEx.create_from_string("--dlg-[a-z]+(?:-[a-z]+)*")
	var sources: Array[String] = []
	for f in DirAccess.get_files_at(dir):
		if f.ends_with(".css"):
			sources.append(dir + f)
	for f in DirAccess.get_files_at(dir + "themes"):
		sources.append(dir + "themes/" + f)
	for f in DirAccess.get_files_at("res://ui_kit/screens"):
		if f.begins_with("talk"):
			sources.append("res://ui_kit/screens/" + f)
	for path in sources:
		for m in re.search_all(FileAccess.get_file_as_string(path)):
			used[m.get_string()] = path
	var documented := {}
	for m in re.search_all(FileAccess.get_file_as_string(dir + "CUSTOMISING.md")):
		documented[m.get_string()] = true
	for name in used:
		if name == "--dlg-" or name.ends_with("-"):
			continue
		_check(documented.has(name), "%s (used in %s) is not on CUSTOMISING.md" % [name, used[name]])
	for name in documented:
		_check(used.has(name), "%s is on CUSTOMISING.md but nothing uses it" % name)


func test_shop_buys_sells_and_refuses_what_cannot_be_afforded() -> void:
	var view := await _open("shop")
	var ui := _tester(view)
	var bought: Array = []
	var sold: Array = []
	view.bought.connect(func(id, q, c): bought.append([id, q, c]))
	view.sold.connect(func(id, q, e): sold.append([id, q, e]))
	view.open({"keeper": "Orrin", "gold": 100, "stock": [{"id": "potion", "name": "Potion", "price": 30, "stock": 3}, {"id": "gem", "name": "Gem", "price": 500, "stock": 1}],
		"inventory": [{"id": "pelt", "name": "Pelt", "price": 10, "count": 4}]})
	ui.settle()
	_check(ui.assert_text("#gold", "100"), "gold")
	_check(ui.query("[data-id=gem]").has_class("-unaffordable"), "a ware that costs too much is not marked")
	# What cannot be afforded asks for nothing.
	ui.click("[data-id=gem]")
	_check(ui.assert_visible("#confirm", false), "a deal opened for something unaffordable")
	_check(ui.assert_shown_text("#message", "You cannot afford that."), "no reason given")
	# Buy two potions: the stepper stops at what the gold buys (3 at 30 gold is 90).
	ui.click("[data-id=potion]")
	_check(ui.assert_visible("#confirm"), "no confirm dialog")
	ui.click("#plus")
	ui.click("#plus")
	ui.click("#plus")
	_check(ui.assert_text("#qty", "3"), "the stepper went past the stock")
	ui.click("#minus")
	_check(ui.assert_shown_text("#confirm-text", "Buy 2 x Potion for 60 gold?"), "confirm text")
	ui.click("#confirm-yes")
	_eq(bought, [["potion", 2, 60]], "bought")
	_eq(view.get_gold(), 40, "gold after buying")
	_check(ui.assert_text("#gold", "40"), "gold on screen")
	_check(ui.assert_shown_text("[data-id=potion] .qty", "x1"), "stock after buying")
	# What was bought can be sold back, and the player's list grew.
	_check(ui.exists("[data-mode=sell][data-id=potion]"), "the potion is not on the Sell side")
	ui.click("[data-mode=sell][data-id=pelt]")
	ui.click("#plus")
	ui.click("#confirm-yes")
	_eq(sold, [["pelt", 2, 20]], "sold")
	_eq(view.get_gold(), 60, "gold after selling")
	# Selling the last of something removes it.
	ui.click("[data-mode=sell][data-id=pelt]")
	ui.click("#plus")
	ui.click("#plus")
	ui.click("#confirm-yes")
	_check(not ui.exists("[data-mode=sell][data-id=pelt]"), "a sold-out item is still listed")
	_drain(ui)


func test_main_menu_and_pause_menu_signals() -> void:
	var menu := await _open("main_menu")
	var ui := _tester(menu)
	var log: Array = []
	menu.continue_requested.connect(func(): log.append("continue"))
	menu.new_game_requested.connect(func(): log.append("new"))
	menu.settings_requested.connect(func(): log.append("settings"))
	menu.quit_requested.connect(func(): log.append("quit"))
	ui.click("#continue")
	ui.click("#new-game")
	ui.click("#settings")
	_eq(log, ["continue", "new", "settings"], "main menu signals")
	# Quit asks first.
	ui.click("#quit")
	_check(ui.assert_visible("#confirm"), "Quit did not ask")
	_eq(log.size(), 3, "Quit acted before it was confirmed")
	ui.click("#confirm-no")
	_check(ui.assert_visible("#confirm", false), "Stay did not close the dialog")
	ui.click("#quit")
	ui.click("#confirm-yes")
	_eq(log[-1], "quit", "quit_requested")
	# No save: Continue is disabled and the focus is on New game.
	menu.has_save = false
	ui.settle()
	_check(ui.query("#continue").has_attribute("disabled"), "Continue is enabled with no save")
	_drain(ui)
	var pause := await _open("pause_menu")
	var ui2 := _tester(pause)
	var plog: Array = []
	pause.resume.connect(func(): plog.append("resume"))
	pause.settings_requested.connect(func(tab): plog.append(tab))
	pause.quit_to_menu.connect(func(): plog.append("menu"))
	ui2.click("#resume")
	ui2.click("#settings")
	ui2.click("#controls")
	ui2.click("#menu")
	_check(ui2.assert_visible("#confirm"), "Quit to the main menu did not ask")
	ui2.click("#confirm-yes")
	_eq(plog, ["resume", "video", "controls", "menu"], "pause signals")
	# Cancel on the page with nothing open resumes.
	ui2.cancel()
	_eq(plog[-1], "resume", "cancel on the pause menu")
	_drain(ui2)


# ---------------------------------------------------------------------------------------------------------------------
# Sizes: 720p, 4K, phone portrait


## Every control a screen draws sits inside the viewport sideways, the primary buttons inside it down, and a finger can hit each.
func _assert_fits(screen: String, size: Vector2i, label: String, tab: String = "") -> void:
	var view := await _open(screen, size)
	var ui := _tester(view)
	if tab != "":
		view.show_tab(tab)
		ui.settle()
	var viewport := Vector2(size)
	_eq(view.size, viewport, "%s/%s: the view's size" % [label, screen])
	for e in view.query_selector_all("button, select, input, .ui-panel, .ui-row, h1, ui-rebind"):
		var r := e.get_bounding_rect()
		if r.size.x <= 0.0 or r.size.y <= 0.0:
			continue
		if e.closest("dialog") != null and not e.closest("dialog").has_attribute("open"):
			continue
		_check(r.position.x >= -0.5 and r.end.x <= viewport.x + 0.5, "%s/%s%s: %s sticks out sideways %s of %d" % [label, screen, tab, _key(e), str(r), size.x])
	if screen not in ["hud", "dialogue"]:
		# Controls of the footer (Back, Close) are on screen without scrolling the page.
		for e in view.query_selector_all(".ui-actionbar"):
			var r := e.get_bounding_rect()
			_check(r.end.y <= viewport.y + 0.5, "%s/%s: the action bar is below the screen (%s)" % [label, screen, str(r)])
	# A finger-sized target: at least 40 CSS px tall (a fingertip is about 9 mm).
	for e in _focusables(view):
		if e.closest(".ui-slot") != null or e.get_tag_name() == "input" or e.closest(".ui-stepper") != null:
			continue
		var r := e.get_bounding_rect()
		if size.x <= 900:
			_check(r.size.y >= 40.0, "%s/%s: %s is only %f px tall for a finger" % [label, screen, _key(e), r.size.y])
	_drain(ui)
	_runner.host.remove_child(view)
	view.queue_free()


func test_every_screen_fits_a_720p_window() -> void:
	for screen in SCREENS:
		await _assert_fits(screen, Vector2i(1280, 720), "720p")
	for tab in ["video", "audio", "gameplay", "controls", "access", "language"]:
		await _assert_fits("settings", Vector2i(1280, 720), "720p", tab)


func test_every_screen_fits_a_phone_in_portrait() -> void:
	for size in [Vector2i(720, 1280), Vector2i(414, 896)]:
		for screen in SCREENS:
			await _assert_fits(screen, size, "portrait %dx%d" % [size.x, size.y])
		for tab in ["video", "audio", "gameplay", "controls", "access", "language"]:
			await _assert_fits("settings", size, "portrait %dx%d" % [size.x, size.y], tab)


## A 4K window with the project's stretch settings (canvas_items, base 1280x720) lays out exactly as 720p does, sharp at three times the pixels.
func test_a_4k_window_with_the_stretch_settings_lays_out_as_720p() -> void:
	var win := _runner.root
	win.content_scale_mode = Window.CONTENT_SCALE_MODE_CANVAS_ITEMS
	win.content_scale_aspect = Window.CONTENT_SCALE_ASPECT_EXPAND
	win.content_scale_size = Vector2i(1280, 720)
	win.size = Vector2i(3840, 2160)
	var dumps := {}
	for screen in ["main_menu", "settings", "inventory", "shop"]:
		var view: HtmlView = load("res://ui_kit/screens/%s.gd" % screen).new()
		view.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
		_runner.host.add_child(view)
		await _runner.process_frame
		await _runner.process_frame
		var ui := _tester(view)
		_eq(view.size, Vector2(1280, 720), "%s: the view's size in a 4K window" % screen)
		_check(is_equal_approx(view.get_viewport().get_final_transform().get_scale().x, 3.0), "the window is not drawn at three times: %s" % str(view.get_viewport().get_final_transform()))
		dumps[screen] = view.dump_layout()
		_drain(ui)
		_runner.host.remove_child(view)
		view.queue_free()
	win.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	win.size = Vector2i(1280, 720)
	for screen in dumps:
		var view: HtmlView = load("res://ui_kit/screens/%s.gd" % screen).new()
		view.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
		_runner.host.add_child(view)
		await _runner.process_frame
		await _runner.process_frame
		_tester(view)
		var base: Dictionary = view.dump_layout()
		var big: Dictionary = dumps[screen]
		_eq(big["boxes"].size(), base["boxes"].size(), "%s: boxes at 4K and 720p" % screen)
		var worst := 0.0
		for i in mini(big["boxes"].size(), base["boxes"].size()):
			var a: Dictionary = big["boxes"][i]
			var b: Dictionary = base["boxes"][i]
			worst = maxf(worst, maxf(absf(a["x"] - b["x"]), maxf(absf(a["y"] - b["y"]), maxf(absf(a["w"] - b["w"]), absf(a["h"] - b["h"])))))
		_check(worst < 0.5, "%s: a box differs by %f px between 4K and 720p" % [screen, worst])
		_runner.host.remove_child(view)
		view.queue_free()


# ---------------------------------------------------------------------------------------------------------------------
# Speed


## Time from creating a screen to its first laid-out page, and what one more update costs once something small changes. Budgets are
## loose (a debug editor on a busy machine): they catch a screen that got ten times slower, not a few percent. The numbers go to the
## log and to user://ui_kit_perf.json, which tests/run.sh --perf prints.
func test_every_screen_lays_out_quickly_and_a_change_costs_little() -> void:
	var report := {}
	var content := {
		"inventory": func(v): v.set_items(_many_items(60)),
		"shop": func(v): v.open({"gold": 500, "stock": _many_wares(30), "inventory": _many_wares(30)}),
		"dialogue": func(v): v.start([{"speaker": "A", "text": "Hello there.", "choices": [{"id": "a", "text": "One"}, {"id": "b", "text": "Two"}]}]),
	}
	_kit.settings.set_value("gameplay/text_speed", 3)
	for screen in SCREENS:
		var view: HtmlView = load("res://ui_kit/screens/%s.gd" % screen).new()
		view.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
		var t0 := Time.get_ticks_usec()
		_runner.host.add_child(view)
		if content.has(screen):
			content[screen].call(view)
		view.update_now()
		var first := (Time.get_ticks_usec() - t0) / 1000.0
		var ui := _tester(view)
		# Something small changes: a class on one element, then the update that follows.
		var target := view.query_selector("button, h1, .hud-objective, p")
		var samples: Array[float] = []
		for i in 12:
			target.toggle_class("probe")
			var t1 := Time.get_ticks_usec()
			view.update_now()
			samples.append((Time.get_ticks_usec() - t1) / 1000.0)
		samples.sort()
		var median: float = samples[samples.size() / 2]
		report[screen] = {"first_layout_ms": snappedf(first, 0.1), "update_ms": snappedf(median, 0.01), "boxes": view.dump_layout()["boxes"].size()}
		_check(first < 400.0, "%s: the first layout took %.1f ms" % [screen, first])
		_check(median < 8.0, "%s: a small change costs %.2f ms to update" % [screen, median])
		_drain(ui)
		_runner.host.remove_child(view)
		view.queue_free()
	var f := FileAccess.open("user://ui_kit_perf.json", FileAccess.WRITE)
	f.store_string(JSON.stringify(report, "\t"))
	print("PERF ", JSON.stringify(report))


func _many_items(n: int) -> Array:
	var out := []
	for i in n:
		out.append({"id": "i%d" % i, "name": "Item %d" % i, "category": ["weapon", "consumable", "material"][i % 3], "rarity": ["common", "rare", "epic"][i % 3], "count": 1 + i % 5, "stats": {"Value": i}})
	return out


func _many_wares(n: int) -> Array:
	var out := []
	for i in n:
		out.append({"id": "w%d" % i, "name": "Ware %d" % i, "price": 5 + i, "stock": 3, "count": 2})
	return out


# ---------------------------------------------------------------------------------------------------------------------
# One token sheet restyles everything


func _css_color(text: String) -> Color:
	var m := RegEx.create_from_string("rgba?\\(\\s*([\\d.]+),\\s*([\\d.]+),\\s*([\\d.]+)(?:,\\s*([\\d.]+))?").search(text)
	if m == null:
		return Color.TRANSPARENT
	return Color(float(m.get_string(1)) / 255.0, float(m.get_string(2)) / 255.0, float(m.get_string(3)) / 255.0, float(m.get_string(4)) if m.get_string(4) != "" else 1.0)


func _same_color(a: Color, b: Color) -> bool:
	return absf(a.r - b.r) < 0.01 and absf(a.g - b.g) < 0.01 and absf(a.b - b.b) < 0.01


## The styles are token sheets and nothing else: the same custom properties in each, no rules, and kit.css names no colour.
func test_a_style_is_only_a_list_of_tokens_and_the_rules_name_no_colour() -> void:
	var names := {}
	for style in STYLES + [""]:
		var path: String = _kit.get_style_path(style)
		var text := FileAccess.get_file_as_string(path)
		var sheet: CssStyleSheet = load(path)
		var stripped := RegEx.create_from_string("(?s)/\\*.*?\\*/").sub(text, "", true).strip_edges()
		_check(stripped.begins_with(":root {") and stripped.ends_with("}") and stripped.count("{") == 1, "%s is not one :root block" % path.get_file())
		var found: Array = []
		for m in RegEx.create_from_string("(--[a-z0-9-]+)\\s*:").search_all(stripped):
			found.append(m.get_string(1))
		for n in found:
			_check(n.begins_with("--ui-"), "%s: %s is not a --ui- token" % [path.get_file(), n])
		found.sort()
		names[path.get_file()] = found
		_check(sheet != null and sheet.get_source().length() > 100, "%s did not load" % path)
	var clean: Array = names["clean.css"]
	for file in names:
		_check(names[file] == clean, "%s has other tokens than clean.css: %s" % [file, str(names[file].filter(func(n): return not clean.has(n))) + str(clean.filter(func(n): return not names[file].has(n)))])
	var rules := FileAccess.get_file_as_string("res://ui_kit/kit.css")
	rules = RegEx.create_from_string("(?s)/\\*.*?\\*/").sub(rules, "", true)
	var literal := RegEx.create_from_string("#[0-9a-fA-F]{3,8}\\b|\\brgba?\\(|\\bhsla?\\(").search(rules)
	_check(literal == null, "kit.css names a colour: " + (literal.get_string() if literal else ""))
	# Every token the rules read exists in the sheets, and every token is read by something.
	var used := {}
	for m in RegEx.create_from_string("var\\((--ui-[a-z0-9-]+)").search_all(rules):
		used[m.get_string(1)] = true
	for n in used:
		_check(clean.has(n), "kit.css reads %s, which no style defines" % n)
	for n: String in clean:
		_check(used.has(n), "the token %s is defined and nothing reads it" % n)


func test_changing_the_style_restyles_open_screens_and_native_controls() -> void:
	var view := await _open("main_menu")
	var ui := _tester(view)
	var button := view.query_selector("#continue")
	ui.focus("#settings")  # the primary button shows its focus colour while it has the focus
	ui.settle()  # and a transition between the two
	var accent_clean := _css_color(view.get_computed_style(button, "background-color"))
	_check(_same_color(accent_clean, Color.html("#4f8cff")), "clean: the primary button is not the accent: " + view.get_computed_style(button, "background-color"))
	var native: Button = Button.new()
	native.theme = _kit.make_theme()
	_runner.host.add_child(native)
	var clean_text: Color = native.get_theme_color("font_color", "Button")
	var clean_fill: Color = (native.get_theme_stylebox("normal", "Button") as StyleBoxFlat).bg_color
	_check(_same_color(clean_text, Color.html("#e8ebf3")), "clean: a native Button's text is not the text token: %s" % str(clean_text))
	_check(_same_color(clean_fill, Color.html("#232938")), "clean: a native Button's fill is not the raised surface: %s" % str(clean_fill))
	for style in ["fantasy", "scifi", "neutral"]:
		_kit.set_style(style)
		ui.settle()
		var accent := Color.html({"fantasy": "#e0b050", "scifi": "#19e3ff", "neutral": "#d6d6d9"}[style])
		var shown := _css_color(view.get_computed_style(button, "background-color"))
		_check(_same_color(shown, accent), "%s: the open screen's primary button is %s, expected %s" % [style, str(shown), str(accent)])
		var theme: Theme = _kit.make_theme()
		native.theme = theme
		_check(_same_color(theme.get_stylesheet_variable("--ui-accent"), accent), "%s: the Theme's --ui-accent is %s" % [style, str(theme.get_stylesheet_variable("--ui-accent"))])
		var fill: Color = (native.get_theme_stylebox("normal", "Button") as StyleBoxFlat).bg_color
		_check(not _same_color(fill, clean_fill), "%s: a native Button kept the clean fill" % style)
		_check(theme.get_stylesheet_warnings().is_empty(), "%s: the Theme sheet warns: %s" % [style, str(theme.get_stylesheet_warnings())])
	_kit.set_style("")
	ui.settle()
	_check(_same_color(_css_color(view.get_computed_style(button, "background-color")), accent_clean), "going back to the project tokens did not restore the look")
	_drain(ui)


## The one file a game edits: change a value in tokens.css and a running page and the project Theme follow, with no other edit.
func test_editing_a_token_changes_pages_and_the_project_theme() -> void:
	var view := await _open("pause_menu")
	var ui := _tester(view)
	var tokens: CssStyleSheet = load(_kit.get_dir().path_join("tokens.css"))
	var original := tokens.source
	var theme := ThemeDB.get_project_theme()
	_check(theme != null and theme.stylesheet != null, "the demo project has no project theme with a style sheet")
	var button := view.query_selector("#resume")
	ui.focus("#settings")
	ui.settle()
	_check(_same_color(_css_color(view.get_computed_style(button, "background-color")), Color.html("#4f8cff")), "before: the accent")
	tokens.source = original.replace("--ui-accent: #4f8cff;", "--ui-accent: #ff3366;")
	ui.settle()
	_check(_same_color(_css_color(view.get_computed_style(button, "background-color")), Color.html("#ff3366")), "the page did not follow the edit: " + view.get_computed_style(button, "background-color"))
	if theme:
		_check(_same_color(theme.get_stylesheet_variable("--ui-accent"), Color.html("#ff3366")), "the project Theme did not follow the edit: " + str(theme.get_stylesheet_variable("--ui-accent")))
	tokens.source = original
	ui.settle()
	_check(_same_color(_css_color(view.get_computed_style(button, "background-color")), Color.html("#4f8cff")), "the page did not come back")
	_drain(ui)


# ---------------------------------------------------------------------------------------------------------------------
# The demo: every screen reachable from the main menu with the keyboard, and back


func _frames(n: int) -> void:
	for i in n:
		await _runner.process_frame


## Real time: screen transitions run on the clock, and a frame in a headless run is a fraction of a millisecond.
func _wait(seconds: float) -> void:
	await _runner.create_timer(seconds).timeout
	await _runner.process_frame


func test_the_demo_reaches_every_screen_from_the_main_menu() -> void:
	_kit.settings.set_value("gameplay/text_speed", 3)
	var demo: Control = load("res://demo/demo.tscn").instantiate()
	_runner.host.add_child(demo)
	await _frames(4)
	var stack: HtmlScreenStack = demo.stack
	_eq(stack.get_depth(), 1, "screens in the stack at start")
	var ui := _tester(stack.get_top())
	_check(ui.assert_focused("#continue"), "the main menu has no focus")
	ui.click("#new-game")
	await _wait(0.45)
	_check(demo.playing and demo.hud.visible, "the game did not start")
	_eq(stack.get_depth(), 0, "screens over the game")
	# Escape pauses; Resume goes back to the game.
	_push(_key_event(KEY_ESCAPE))
	await _wait(0.45)
	_eq(stack.get_depth(), 1, "Escape did not open the pause menu")
	_check(not demo.hud.visible, "the HUD stays over the pause menu")
	ui = _tester(stack.get_top())
	ui.click("#settings")
	await _wait(0.45)
	_eq(stack.get_depth(), 2, "Settings did not open over the pause menu")
	ui = _tester(stack.get_top())
	_check(ui.assert_shown_text("h1", "Settings"), "the settings screen")
	stack.back()
	await _wait(0.45)
	_eq(stack.get_depth(), 1, "back did not close Settings")
	ui = _tester(stack.get_top())
	_check(ui.assert_focused("#settings"), "the pause menu did not get its focus back on Settings: " + str(ui.get_focused()))
	ui.click("#controls")
	await _wait(0.45)
	ui = _tester(stack.get_top())
	_check(ui.assert_visible("#panel-controls"), "Controls did not open on the Controls tab")
	_check(ui.exists("ui-rebind[action=inventory]"), "the demo's actions are not listed")
	stack.back()
	await _wait(0.45)
	stack.back()
	await _wait(0.45)
	_eq(stack.get_depth(), 0, "back from the pause menu did not resume")
	_check(demo.hud.visible, "the HUD did not come back")
	# I opens the inventory, T talks, B shops: each closes with back.
	for spec in [[KEY_I, "#slots"], [KEY_T, "#text"], [KEY_B, "#stock"]]:
		_push(_key_event(spec[0]))
		await _wait(0.45)
		_eq(stack.get_depth(), 1, "key %s did not open its screen" % OS.get_keycode_string(spec[0]))
		ui = _tester(stack.get_top())
		_check(ui.exists(spec[1]), "the screen for %s has no %s" % [OS.get_keycode_string(spec[0]), spec[1]])
		stack.back()
		await _wait(0.45)
		_eq(stack.get_depth(), 0, "back did not close the screen for %s" % OS.get_keycode_string(spec[0]))
	# The game goes on: damage shows on the HUD, and quit to menu returns to the main menu.
	_push(_key_event(KEY_H))
	await _frames(4)
	var last = demo.hud.query_selector("#feed li:last-child")
	_check(last != null and last.text_content == "You took a hit", "no notification for the hit")
	_eq(demo.health, 70.0, "health after a hit")
	_push(_key_event(KEY_ESCAPE))
	await _wait(0.45)
	ui = _tester(stack.get_top())
	ui.click("#menu")
	ui.click("#confirm-yes")
	await _wait(0.45)
	_check(not demo.playing and stack.get_top().document.resource_path.ends_with("main_menu.html"), "quit to menu did not return to the main menu")
	_drain(ui)


# ---------------------------------------------------------------------------------------------------------------------
# Pictures (a window: --pictures)


## One golden per screen and state in each style, at 1280x720. They are this kit's own (tests/golden/<style>/<name>.png): look at them
## after --update-goldens, and commit them with the change that moved them.
func test_picture_every_screen_in_every_style() -> void:
	_kit.settings.set_value("gameplay/text_speed", 3)
	var states := ["main_menu", "pause_menu", "settings_video", "settings_audio", "settings_gameplay", "settings_controls", "settings_access", "settings_language",
			"settings_capture", "settings_conflict", "hud", "inventory", "dialogue", "shop", "shop_buy"]
	var bad := 0
	for style in STYLES:
		_kit.set_style(style)
		for state in states:
			var screen: String = state.get_slice("_", 0) if not state.begins_with("main") and not state.begins_with("pause") else state
			if state == "main_menu" or state == "pause_menu":
				screen = state
			elif state.begins_with("shop"):
				screen = "shop"
			var view := await _open(screen)
			var ui := _tester(view)
			match state:
				"pause_menu":
					view.set_location("Lantern Run, level 3")
				"hud":
					view.set_meter("health", 62, 100)
					view.set_meter("stamina", 80, 100)
					view.set_meter("mana", 55, 100)
					view.set_objective("Reach the lighthouse")
					view.set_ammo(12, 90)
					view.set_hotbar([{"icon": "S"}, {"icon": "B"}, {"icon": "P", "count": 3}, {"icon": ""}, {"icon": ""}], 0)
					view.notify("Picked up the last lantern", "success")
					view.show_interact("interact", "Talk to Marra")
				"inventory":
					view.set_gold(120)
					view.set_items(_demo_items())
				"dialogue":
					view.start([{"speaker": "Marra", "text": "Will you carry it to the lighthouse?", "choices": [{"id": "y", "text": "I will."}, {"id": "n", "text": "Not today."}, {"id": "w", "text": "Who are you, exactly?"}]}])
				"shop", "shop_buy":
					view.open({"keeper": "Orrin's Goods", "gold": 120, "stock": [{"id": "potion", "name": "Healing draught", "price": 25, "stock": 5}, {"id": "map", "name": "Hollow map", "price": 90, "stock": 1}, {"id": "charm", "name": "Warding charm", "price": 140, "stock": 2}],
						"inventory": [{"id": "pelt", "name": "Wolf pelt", "price": 8, "count": 4}]})
					if state == "shop_buy":
						view.begin_deal("buy", "potion")
				"settings_capture":
					view.show_tab("controls")
					_kit.input.begin_capture("jump", "keyboard")
				"settings_conflict":
					view.show_tab("controls")
					_kit.input.begin_capture("jump", "keyboard")
					_push(_key_event(KEY_E))
				_:
					if state.begins_with("settings_"):
						view.show_tab(state.trim_prefix("settings_"))
			ui.settle()
			await _wait(0.25)
			ui.settle()
			ui.set_update_goldens(update_goldens)
			ui.set_output_dir("user://golden_output")
			if not ui.compare_golden("res://tests/golden/%s/%s.png" % [style, state], 0.004):
				bad += 1
			_drain(ui)
			if _kit.input.is_capturing():
				_kit.input.cancel_capture()
			_runner.host.remove_child(view)
			view.queue_free()
	_kit.set_style("")


func _demo_items() -> Array:
	return [
		{"id": "sword", "name": "Iron sword", "description": "A plain blade. It has seen better days and worse enemies.", "category": "weapon", "rarity": "common", "count": 1, "stats": {"Damage": 12, "Weight": "3 kg"}, "equippable": true},
		{"id": "bow", "name": "Hollow bow", "description": "Strung with something that hums when the wind is right.", "category": "weapon", "rarity": "rare", "count": 1, "equippable": true},
		{"id": "potion", "name": "Healing draught", "category": "consumable", "rarity": "common", "count": 3, "usable": true},
		{"id": "lantern", "name": "Last lantern", "category": "consumable", "rarity": "epic", "count": 1, "usable": true},
		{"id": "pelt", "name": "Wolf pelt", "category": "material", "rarity": "common", "count": 4},
		{"id": "ember", "name": "Ember stone", "category": "material", "rarity": "rare", "count": 2},
	]


## The arrow keys move between rows even when the focus is on a select, so a keyboard player is never stuck in one; Left and Right change it.
func test_up_and_down_leave_a_select_and_left_and_right_change_it() -> void:
	var view := await _open("settings")
	var ui := _tester(view)
	ui.focus("select[data-setting=\"video/vsync\"]")
	var before: Variant = _kit.settings.get_value("video/vsync")
	ui.press_key(KEY_DOWN)
	_eq(_kit.settings.get_value("video/vsync"), before, "Down changed the select")
	_check(ui.get_focused() != null and ui.get_focused().get_attribute("data-setting") == "video/max_fps", "Down did not move to the next row: " + str(ui.get_focused()))
	ui.press_key(KEY_UP)
	_check(ui.get_focused().get_attribute("data-setting") == "video/vsync", "Up did not come back")
	ui.press_key(KEY_RIGHT)
	_check(_kit.settings.get_value("video/vsync") != before, "Right did not change the select")
	_drain(ui)


# ---------------------------------------------------------------------------------------------------------------------
# Screen transitions: the dark behind a screen never lets go


## How much of what is behind the stack the screens hide right now: each screen's backdrop (its `.ui-screen` background, a solid colour
## or a gradient) at the opacity it is drawn with, laid over one another. A transition that fades a screen's backdrop out while the next
## one's fades in dips here, and the game shows through for a few frames.
func _backdrop_coverage(stack: HtmlScreenStack) -> float:
	var clear := 1.0
	for child in stack.get_children():
		var view := child as HtmlView
		if view == null:
			continue
		var panel := view.query_selector(".ui-screen")
		if panel == null:
			continue
		var alpha := _css_color(view.get_computed_style(panel, "background-color")).a
		if view.get_computed_style(panel, "background-image") != "none":
			alpha = 1.0
		var opacity := 1.0
		for element in [view.get_document_element(), view.get_body(), panel]:
			opacity *= float(view.get_computed_style(element, "opacity"))
		clear *= 1.0 - alpha * opacity
	return 1.0 - clear


## Frames of a transition, as the coverage seen on each, until `settle_seconds` have passed.
func _sample_coverage(stack: HtmlScreenStack, seconds: float) -> Array[float]:
	var samples: Array[float] = []
	var start := Time.get_ticks_msec()
	while (Time.get_ticks_msec() - start) / 1000.0 < seconds:
		await _runner.process_frame
		samples.append(_backdrop_coverage(stack))
	return samples


func _assert_no_dip(samples: Array[float], before: float, what: String) -> void:
	_check(samples.size() > 5, "%s: only %d frames were sampled" % [what, samples.size()])
	var after: float = samples[samples.size() - 1]
	var floor_value := minf(before, after) - 0.02
	var worst := 1.0
	for s in samples:
		worst = minf(worst, s)
	_check(worst >= floor_value, "%s: the backdrop dipped to %.2f between %.2f and %.2f (the game showed through mid-transition)" % [what, worst, before, after])


## A screen pushed over another, and popped again: the dark behind them only ever goes from one steady value to the next, never lower
## than both. Covers a translucent screen over the game, a screen over a solid one and a screen over a translucent one.
func test_screen_transitions_do_not_flash_the_game_through() -> void:
	var stack := HtmlScreenStack.new()
	stack.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_runner.host.add_child(stack)
	for first in ["main_menu", "pause_menu"]:
		var base: HtmlView = load("res://ui_kit/screens/%s.gd" % first).new()
		stack.push(base)
		await _wait(0.5)
		var before := _backdrop_coverage(stack)
		_check(before > 0.5, "%s has no backdrop to speak of: %.2f" % [first, before])
		# A confirm dialog dims the screen's content (it is inert), not its backdrop.
		var confirm := base.get_element_by_id("confirm")
		if confirm != null:
			confirm.show_modal()
			_assert_no_dip(await _sample_coverage(stack, 0.4), before, "%s with a dialog open" % first)
			confirm.close("cancel")
			_assert_no_dip(await _sample_coverage(stack, 0.4), before, "%s with a dialog closed again" % first)
		var over: HtmlView = load("res://ui_kit/screens/settings.gd").new()
		stack.push(over)
		_assert_no_dip(await _sample_coverage(stack, 0.5), before, "%s then Settings" % first)
		var both := _backdrop_coverage(stack)
		stack.back()
		_assert_no_dip(await _sample_coverage(stack, 0.5), both, "back from Settings to %s" % first)
		_check(absf(_backdrop_coverage(stack) - before) < 0.02, "%s: the backdrop after closing Settings is %.2f, was %.2f" % [first, _backdrop_coverage(stack), before])
		stack.clear()
		await _wait(0.1)


# ---------------------------------------------------------------------------------------------------------------------
# Text drawn from distance fields (the hero title is 76 px, so the engine picks them) while another screen opens


## The longest run of near-white pixels along any row of `rect` in `image`, in pixels. Glyph strokes of a 76 px bold title are a dozen
## pixels wide and the foot of an L about 40; a quad drawn with a texture that is not a glyph page (an atlas freed under it) is a solid
## block of the text colour, 95 px wide.
func _longest_ink_run(image: Image, rect: Rect2i) -> int:
	var longest := 0
	for y in range(rect.position.y, rect.end.y, 3):
		var run := 0
		for x in range(rect.position.x, rect.end.x):
			if image.get_pixel(x, y).get_luminance() > 0.7:
				run += 1
				longest = maxi(longest, run)
			else:
				run = 0
	return longest


## A screen opened over the main menu lays out its own text, and the page's fonts are registered again for it. The title of the screen
## below is not redrawn (nothing about it changed), so its glyphs must still find their distance-field pages: for two frames it was
## a solid block, then the text came back when the screen faded.
func test_picture_a_title_is_never_a_solid_block_while_a_screen_opens_over_it() -> void:
	var stack := HtmlScreenStack.new()
	stack.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_runner.host.add_child(stack)
	var base: HtmlView = load("res://ui_kit/screens/main_menu.gd").new()
	stack.push(base)
	await _wait(0.6)
	var title := base.get_element_by_id("game-title")
	var box := title.get_bounding_rect()
	var rect := Rect2i(Vector2i(box.position) + Vector2i(0, 0), Vector2i(box.size))
	await _runner.process_frame
	var settled := _longest_ink_run(_runner.root.get_texture().get_image(), rect)
	_check(settled > 5 and settled < 60, "the title at rest has an ink run of %d px: the title is not where this test looks (%s)" % [settled, rect])
	var worst := 0
	var frames := 0
	var over: HtmlView = load("res://ui_kit/screens/settings.gd").new()
	stack.push(over)
	var start := Time.get_ticks_msec()
	while Time.get_ticks_msec() - start < 600:
		await _runner.process_frame
		worst = maxi(worst, _longest_ink_run(_runner.root.get_texture().get_image(), rect))
		frames += 1
	_check(frames > 5, "only %d frames were sampled" % frames)
	_check(worst < 60, "the title drew a solid block %d px wide while Settings opened over it (at rest its longest run is %d px)" % [worst, settled])
	stack.clear()
	await _wait(0.1)
