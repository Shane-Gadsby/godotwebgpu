# A clip of the prompts following the player: keyboard to pad (and pad families), a nudged mouse and a drifting stick that change
# nothing, the mouse moving for real, and the Input Map remapped while the prompts are on screen. Devices are simulated with
# Input.parse_input_event, as a real one would arrive; a pad's family comes from the pad's name, which no simulated event has, so the
# families are set with HtmlUI.set_input_device (the call a game makes when it knows better).
#
#   silent-audio.sh xvfb-run -a -s "-screen 0 1280x720x24" godot --path modules/html_ui/tests/input_prompts --rendering-driver vulkan \
#       --resolution 960x540 --fixed-fps 30 --write-movie clip.avi -s res://video.gd
extends SceneTree

const PAGE := """<!doctype html>
<meta charset="utf-8">
<style>
	body { margin: 0; padding: 0; background: #151a28; color: #e8ecf6; font: 20px sans-serif; }
	#menu { margin: 28px 36px; }
	h1 { margin: 0 0 4px; font-size: 26px; font-weight: 600; }
	#device { color: #8fa0c2; font-size: 17px; margin-bottom: 16px; height: 24px; }
	#device b { color: #ffcf5a; font-weight: 600; }
	.row { display: flex; align-items: center; height: 58px; border-bottom: 1px solid #28314a; }
	.row .label { width: 170px; }
	.row godot-input { font-size: 24px; margin-right: 14px; }
	#hints { margin-top: 18px; display: flex; gap: 26px; color: #9aa8c8; font-size: 17px; height: 40px; align-items: center; }
	.pad-only, .kb-only { display: none; }
	:-godot-device(gamepad) .pad-only { display: inline-flex; align-items: center; gap: 8px; }
	:-godot-device(keyboard) .kb-only { display: inline-flex; align-items: center; gap: 8px; }
	#caption { position: fixed; left: 0; right: 0; bottom: 0; padding: 14px 36px; background: #0b0e17; color: #ffffff; font-size: 21px; height: 30px; }
	#caption em { color: #ffcf5a; font-style: normal; }
</style>
<div id="menu">
	<h1>Controls</h1>
	<div id="device"></div>
	<div class="row"><span class="label">Jump</span><godot-input action="jump"></godot-input></div>
	<div class="row"><span class="label">Interact</span><godot-input action="interact" bindings="all"></godot-input></div>
	<div class="row"><span class="label">Move</span><godot-input action="move_up"></godot-input><godot-input action="move_left"></godot-input><godot-input action="move_down"></godot-input><godot-input action="move_right"></godot-input></div>
	<div class="row"><span class="label">Pause</span><godot-input action="pause"></godot-input></div>
	<div id="hints">
		<span class="kb-only">Hover or click with the mouse</span>
		<span class="pad-only"><godot-input action="ui_accept"></godot-input> Select</span>
		<span class="pad-only"><godot-input action="ui_cancel"></godot-input> Back</span>
	</div>
</div>
<div id="caption"></div>
"""

var view: Control

func _key(code: Key) -> InputEventKey:
	var k := InputEventKey.new()
	k.keycode = code
	k.physical_keycode = code
	return k

func _button(b: JoyButton) -> InputEventJoypadButton:
	var e := InputEventJoypadButton.new()
	e.button_index = b
	e.pressed = true
	return e

func _axis(a: JoyAxis, v: float) -> InputEventJoypadMotion:
	var e := InputEventJoypadMotion.new()
	e.axis = a
	e.axis_value = v
	return e

func _add(action: String, events: Array) -> void:
	if not InputMap.has_action(action):
		InputMap.add_action(action)
	for e in events:
		InputMap.action_add_event(action, e)

func _initialize() -> void:
	HtmlUI.ensure_input_actions()
	_add("jump", [_key(KEY_SPACE), _button(JOY_BUTTON_A)])
	_add("interact", [_key(KEY_E), _key(KEY_ENTER), _button(JOY_BUTTON_X)])
	_add("move_up", [_key(KEY_W), _axis(JOY_AXIS_LEFT_Y, -1.0)])
	_add("move_left", [_key(KEY_A), _axis(JOY_AXIS_LEFT_X, -1.0)])
	_add("move_down", [_key(KEY_S), _axis(JOY_AXIS_LEFT_Y, 1.0)])
	_add("move_right", [_key(KEY_D), _axis(JOY_AXIS_LEFT_X, 1.0)])
	_add("pause", [_key(KEY_ESCAPE), _button(JOY_BUTTON_START)])
	view = HtmlView.new()
	view.set("fit_content", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(960, 540)
	view.call("load_html_string", PAGE)
	HtmlUI.input_device_changed.connect(_on_device)
	_on_device(HtmlUI.get_input_device(), HtmlUI.get_gamepad_family())
	_run.call_deferred()

func _on_device(device: HtmlUI.InputDevice, family: HtmlUI.GamepadFamily) -> void:
	var text := "Device in use: <b>%s</b>" % ["keyboard", "gamepad", "touch"][device]
	if device == HtmlUI.INPUT_DEVICE_GAMEPAD:
		text += " (%s)" % ["generic", "xbox", "playstation", "switch"][family]
	view.call("get_element_by_id", "device").set_inner_html(text)

func _caption(text: String) -> void:
	view.call("get_element_by_id", "caption").set_inner_html(text)

func _wait(seconds: float) -> void:
	await create_timer(seconds).timeout

func _motion(dx: float) -> void:
	var mm := InputEventMouseMotion.new()
	mm.relative = Vector2(dx, 0)
	mm.position = Vector2(300, 300)
	Input.parse_input_event(mm)

func _run() -> void:
	await _wait(0.5)
	_caption("The keyboard is in use: the prompts show keys")
	await _wait(2.5)
	_caption("A pad button arrives: the prompts show <em>the pad's</em> buttons (and the hints appear)")
	Input.parse_input_event(_button(JOY_BUTTON_B))
	await _wait(3.0)
	_caption("The pad is a <em>PlayStation</em> one")
	HtmlUI.set_input_device(HtmlUI.INPUT_DEVICE_GAMEPAD, HtmlUI.GAMEPAD_FAMILY_PLAYSTATION)
	await _wait(2.5)
	_caption("...a <em>Switch</em> one: the bottom button is B")
	HtmlUI.set_input_device(HtmlUI.INPUT_DEVICE_GAMEPAD, HtmlUI.GAMEPAD_FAMILY_SWITCH)
	await _wait(2.5)
	_caption("The mouse twitches (3 px, three times): <em>nothing changes</em>")
	for i in 3:
		_motion(3.0)
		await _wait(0.4)
	await _wait(0.8)
	_caption("A stick drifts to 0.3: <em>nothing changes</em>")
	Input.parse_input_event(_axis(JOY_AXIS_LEFT_X, 0.3))
	await _wait(2.0)
	_caption("The mouse is moved for real: back to the keyboard")
	for i in 4:
		_motion(14.0)
		await get_process_frame()
	await _wait(2.5)
	_caption("The player remaps <em>Jump</em> to F in the Input Map: the prompt follows")
	InputMap.action_erase_events("jump")
	_add("jump", [_key(KEY_F), _button(JOY_BUTTON_A)])
	await _wait(3.0)
	_caption("...and on the pad, <em>Jump</em> moves to the top button")
	Input.parse_input_event(_button(JOY_BUTTON_START))
	HtmlUI.set_input_device(HtmlUI.INPUT_DEVICE_GAMEPAD, HtmlUI.GAMEPAD_FAMILY_XBOX)
	await _wait(1.5)
	InputMap.action_erase_events("jump")
	_add("jump", [_key(KEY_F), _button(JOY_BUTTON_Y)])
	await _wait(3.0)
	quit()

func get_process_frame() -> Signal:
	return process_frame
