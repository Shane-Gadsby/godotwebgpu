extends SceneTree
## Drives the demo like a player for a video: keyboard through the main menu and the settings, a key remapped with a conflict, then a
## gamepad (D-pad, face buttons) through the same screens with the prompts changing to the pad's glyphs.
##   tests/video.sh <out.mp4> [style]

var demo: Control
var kit: RefCounted


func _initialize() -> void:
	_run.call_deferred()


func _wait(seconds: float) -> void:
	await create_timer(seconds).timeout


func _key(code: Key, shift := false) -> void:
	for pressed in [true, false]:
		var e := InputEventKey.new()
		e.keycode = code
		e.physical_keycode = code
		e.pressed = pressed
		e.shift_pressed = shift
		root.push_input(e)
	await _wait(0.45)


func _pad(button: JoyButton) -> void:
	for pressed in [true, false]:
		var e := InputEventJoypadButton.new()
		e.button_index = button
		e.pressed = pressed
		root.push_input(e)
	await _wait(0.5)


func _focus_top() -> void:
	var top: HtmlView = demo.stack.get_top()
	if top:
		top.grab_focus()


func _run() -> void:
	root.size = Vector2i(1280, 720)
	var style := OS.get_cmdline_user_args()[0] if OS.get_cmdline_user_args().size() > 0 else ""
	var Kit := load("res://ui_kit/kit.gd")
	kit = Kit.get_instance()
	kit.settings.delete_file()
	kit.input.delete_file()
	if not style.is_empty():
		kit.set_style(style)
	demo = load("res://demo/demo.tscn").instantiate()
	root.add_child(demo)
	await _wait(1.0)
	_focus_top()
	# --- Keyboard: main menu, settings, tabs, a slider, a select ---
	await _key(KEY_DOWN)
	await _key(KEY_DOWN)
	await _key(KEY_ENTER)  # Settings
	await _wait(0.6)
	_focus_top()
	await _key(KEY_DOWN)   # into the rows
	await _key(KEY_DOWN)
	await _key(KEY_DOWN)
	await _key(KEY_DOWN)
	await _key(KEY_DOWN)   # render scale
	for i in 4:
		await _key(KEY_LEFT)
	await _key(KEY_DOWN)   # anti-aliasing
	await _key(KEY_PAGEDOWN)  # Audio
	await _key(KEY_DOWN)
	for i in 5:
		await _key(KEY_LEFT)
	await _key(KEY_PAGEDOWN)  # Gameplay
	await _key(KEY_PAGEDOWN)  # Controls
	await _wait(0.4)
	# --- Remap Jump to V, then to E: Interact has E, so the conflict dialog asks ---
	for i in 5:
		await _key(KEY_DOWN)  # down to Jump's row
	await _key(KEY_ENTER)    # the keyboard binding: waits for a key
	await _wait(0.7)
	await _key(KEY_V)
	await _wait(0.6)
	await _key(KEY_ENTER)    # the same binding again
	await _wait(0.5)
	await _key(KEY_E)        # taken by Interact
	await _wait(1.0)
	await _key(KEY_ENTER)    # Swap
	await _wait(0.9)
	await _key(KEY_PAGEDOWN)  # Accessibility
	await _key(KEY_PAGEDOWN)  # Language
	await _key(KEY_ESCAPE)    # back to the main menu
	await _wait(0.8)
	# --- Gamepad: the prompts change to the pad's glyphs ---
	_focus_top()
	await _pad(JOY_BUTTON_DPAD_DOWN)
	await _pad(JOY_BUTTON_DPAD_UP)
	await _pad(JOY_BUTTON_A)  # Continue: the game starts
	await _wait(1.2)
	await _pad(JOY_BUTTON_START)  # pause
	await _wait(0.8)
	_focus_top()
	await _pad(JOY_BUTTON_DPAD_DOWN)
	await _pad(JOY_BUTTON_A)  # Settings
	await _wait(0.8)
	_focus_top()
	await _pad(JOY_BUTTON_RIGHT_SHOULDER)  # Audio
	await _pad(JOY_BUTTON_RIGHT_SHOULDER)  # Gameplay
	await _pad(JOY_BUTTON_RIGHT_SHOULDER)  # Controls
	await _pad(JOY_BUTTON_DPAD_DOWN)
	await _pad(JOY_BUTTON_DPAD_DOWN)
	await _pad(JOY_BUTTON_DPAD_DOWN)
	await _pad(JOY_BUTTON_A)   # rebind: the pad slot is not reached from here, the keyboard slot is
	await _wait(0.6)
	await _pad(JOY_BUTTON_START)  # cancels the capture on a gamepad slot; for the keyboard slot Escape does
	await _key(KEY_ESCAPE)
	await _wait(0.5)
	await _pad(JOY_BUTTON_B)  # back
	await _wait(0.8)
	await _pad(JOY_BUTTON_B)  # resume
	await _wait(1.0)
	kit.settings.delete_file()
	kit.input.delete_file()
	quit()
