extends Node
## Drives the kit by itself with injected input, the way a person with a pad, a mouse or two fingers would, and prints one
## `SELFCHECK <name> PASS|FAIL <detail>` line per check. Run: `godot --path tests/html_ui_device_checks -- --selfcheck`
## (tests/html_ui_device_checks/run.sh does it under Xvfb). Exit code is the number of failures.

var kit: Control
var page: HtmlView
var failures := 0
var _entered: Array[String] = [] ## slots a drag entered, in order (dragenter), the pad drag's visible path
var _entered_t: Array[int] = []


func run(p_kit: Control) -> void:
	kit = p_kit
	page = kit.page
	await _frames(20)
	for slot in page.query_selector_all(".slot"):
		slot.add_event_listener("dragenter", _on_dragenter)
	await _check_pad_dpad()
	await _check_pad_cancel()
	await _check_pad_stick()
	await _check_pad_stick_hold()
	await _check_pinch()
	await _check_mouse_to_godot_slot()
	await _check_verdict_saved()
	print("SELFCHECK_DONE failures=%d" % failures)
	get_tree().quit(failures)


func _on_dragenter(event: HtmlEvent) -> void:
	var slot: HtmlElement = event.current_target
	_entered.append(slot.get_attribute("data-slot"))
	_entered_t.append(Time.get_ticks_msec())


func _report(name: String, ok: bool, detail: String = "") -> void:
	if not ok:
		failures += 1
	print("SELFCHECK %s %s %s" % [name, "PASS" if ok else "FAIL", detail])


func _frames(n: int) -> void:
	for i in n:
		await get_tree().process_frame


func _reset_board() -> void:
	page.get_element_by_id("reset").click()
	await _frames(3)
	kit.drop_slot.reset()
	_entered.clear()
	_entered_t.clear()


# ---- Pad input ----

func _joy_button(index: JoyButton) -> void:
	for pressed in [true, false]:
		var ev := InputEventJoypadButton.new()
		ev.button_index = index
		ev.pressed = pressed
		Input.parse_input_event(ev)
		await _frames(2)


func _joy_axis(axis: JoyAxis, value: float) -> void:
	var ev := InputEventJoypadMotion.new()
	ev.axis = axis
	ev.axis_value = value
	Input.parse_input_event(ev)
	await _frames(2)


## Moves the focus with the D-pad until `target` has it (the pad's way to "D-pad to Card 1"): each press goes the way the card lies.
func _focus_with_dpad(target: String) -> bool:
	page.grab_focus()
	await _frames(2)
	var goal: Vector2 = page.query_selector(".card[data-name='%s']" % target).get_bounding_rect().get_center()
	for i in 30:
		var f := page.get_focused_element()
		if f != null and f.get_attribute("data-name") == target:
			return true
		var from := goal + Vector2(0, 400) if f == null else f.get_bounding_rect().get_center()
		var d := goal - from
		var button := JOY_BUTTON_DPAD_RIGHT if d.x > 0 else JOY_BUTTON_DPAD_LEFT
		if absf(d.y) > absf(d.x):
			button = JOY_BUTTON_DPAD_DOWN if d.y > 0 else JOY_BUTTON_DPAD_UP
		await _joy_button(button)
	return false


func _check_pad_dpad() -> void:
	await _reset_board()
	var focused := await _focus_with_dpad("Card 1")
	var f := page.get_focused_element()
	_report("pad.dpad_reaches_card", focused, "page focus %s, focused element %s, window focus %s" % [page.has_focus(), f.get_tag_name() if f else "none", get_window().has_focus()])
	await _joy_button(JOY_BUTTON_A)
	_report("pad.dpad_pick_up", page.is_dragging())
	_entered.clear()
	var presses := 0
	for i in 12:
		if not _entered.is_empty() and _entered[-1] == "3":
			break
		await _joy_button(JOY_BUTTON_DPAD_RIGHT if i > 0 else JOY_BUTTON_DPAD_DOWN)
		presses += 1
	_report("pad.dpad_reaches_slot_3", not _entered.is_empty() and _entered[-1] == "3", "path %s in %d presses" % [str(_entered), presses])
	await _joy_button(JOY_BUTTON_A)
	await _frames(3)
	var state: Dictionary = kit.board_state()
	_report("pad.dpad_card_lands", state["Card 1"] == "slot 3" and not page.is_dragging(), str(state))


func _check_pad_cancel() -> void:
	await _reset_board()
	await _focus_with_dpad("Card 2")
	await _joy_button(JOY_BUTTON_A)
	var up := page.is_dragging()
	await _joy_button(JOY_BUTTON_DPAD_DOWN)
	var over := page.is_dragging()
	await _joy_button(JOY_BUTTON_B)
	await _frames(3)
	var state: Dictionary = kit.board_state()
	_report("pad.cancel_with_b", up and over and not page.is_dragging() and state["Card 2"] == "list", "picked up %s, still carried %s, dragging after B %s, state %s" % [up, over, page.is_dragging(), str(state)])
	if page.is_dragging():
		page.cancel_drag() # so the checks after this one start clean
		await _frames(3)


func _check_pad_stick() -> void:
	await _reset_board()
	await _focus_with_dpad("Card 1")
	await _joy_button(JOY_BUTTON_A)
	_entered.clear()
	await _joy_button(JOY_BUTTON_DPAD_DOWN) # onto the first slot
	var first := _entered.size()
	# One tilt, one slot.
	for i in 2:
		await _joy_axis(JOY_AXIS_LEFT_X, 1.0)
		await _joy_axis(JOY_AXIS_LEFT_X, 0.0)
		await _frames(2)
	_report("pad.stick_one_slot_per_tilt", _entered.size() == first + 2, "path %s" % str(_entered))
	await _joy_button(JOY_BUTTON_A)
	await _frames(3)
	var state: Dictionary = kit.board_state()
	_report("pad.stick_card_lands", state["Card 1"] != "list" and not page.is_dragging(), str(state))


## Held, the stick repeats at a steady rate (after a short delay) and never skips a slot: 1 to 4 is three steps, 2, 3, 4.
func _check_pad_stick_hold() -> void:
	await _reset_board()
	await _focus_with_dpad("Card 1")
	await _joy_button(JOY_BUTTON_A)
	await _joy_button(JOY_BUTTON_DPAD_DOWN)
	_entered.clear()
	_entered_t.clear()
	await _joy_axis(JOY_AXIS_LEFT_X, 1.0)
	var t0 := Time.get_ticks_msec()
	while Time.get_ticks_msec() - t0 < 1500:
		await get_tree().process_frame
	await _joy_axis(JOY_AXIS_LEFT_X, 0.0)
	var gaps: Array[int] = []
	for i in range(1, _entered_t.size()):
		gaps.append(_entered_t[i] - _entered_t[i - 1])
	# The first step is the tilt itself, the second comes after the repeat delay (0.4 s), the rest at the repeat interval (0.18 s).
	var steady := gaps.size() == 2 and gaps[0] >= 300 and gaps[0] <= 520 and gaps[1] >= 120 and gaps[1] <= 260
	_report("pad.stick_hold_repeats_steadily", _entered == ["2", "3", "4"] and steady, "path %s, gaps %s ms" % [str(_entered), str(gaps)])
	page.cancel_drag()
	await _frames(3)


# ---- Mouse and touch ----

func _mouse(pos: Vector2, pressed: bool, moving: bool) -> void:
	if moving:
		var m := InputEventMouseMotion.new()
		m.position = pos
		m.global_position = pos
		m.button_mask = MOUSE_BUTTON_MASK_LEFT if pressed else 0
		Input.parse_input_event(m)
	else:
		var b := InputEventMouseButton.new()
		b.position = pos
		b.global_position = pos
		b.button_index = MOUSE_BUTTON_LEFT
		b.pressed = pressed
		b.button_mask = MOUSE_BUTTON_MASK_LEFT if pressed else 0
		Input.parse_input_event(b)
	await _frames(1)


func _check_mouse_to_godot_slot() -> void:
	await _reset_board()
	var card := page.query_selector(".card")
	var from := card.get_bounding_rect().get_center()
	var to: Vector2 = kit.drop_slot.get_global_rect().get_center()
	await _mouse(from, false, true)
	await _mouse(from, true, false)
	for i in range(1, 25):
		await _mouse(from.lerp(to, float(i) / 24.0), true, true)
	await _frames(3)
	await _mouse(to, false, false)
	await _frames(3)
	_report("mouse.drop_on_godot_button", kit.drop_slot.text == "dropped: Card 1", kit.drop_slot.text)


func _touch(index: int, pos: Vector2, pressed: bool) -> void:
	var t := InputEventScreenTouch.new()
	t.index = index
	t.position = pos
	t.pressed = pressed
	page.get_viewport().push_input(t)
	await _frames(2)


func _touch_move(index: int, pos: Vector2, rel: Vector2) -> void:
	var d := InputEventScreenDrag.new()
	d.index = index
	d.position = pos
	d.relative = rel
	page.get_viewport().push_input(d)
	await _frames(2)


## Two fingers on the pinch panel, pushed into the viewport as touches (the emulated mouse off, as the card asks).
func _check_pinch() -> void:
	var was := Input.emulate_mouse_from_touch
	Input.emulate_mouse_from_touch = false
	var frame := page.get_element_by_id("pinchframe")
	frame.scroll_into_view()
	await _frames(60) # the scroll is smooth
	var c := frame.get_bounding_rect().get_center() - page.get_element_by_id("checks").get_scroll_position()
	kit._set_pinch(1.0)
	await _touch(0, c + Vector2(-30, 0), true)
	await _touch(1, c + Vector2(30, 0), true)
	for i in range(1, 9):
		var o := 30.0 + 8.0 * i
		await _touch_move(0, c + Vector2(-o, 0), Vector2(-8, 0))
		await _touch_move(1, c + Vector2(o, 0), Vector2(8, 0))
	await _touch(1, c + Vector2(94, 0), false)
	await _touch(0, c + Vector2(-94, 0), false)
	var ok: bool = kit.pinch_scale > 1.5
	_report("touch.pinch_scales_panel", ok, "scale %.2f" % kit.pinch_scale)
	Input.emulate_mouse_from_touch = was


# ---- Results ----

func _check_verdict_saved() -> void:
	var check_el := page.query_selector(".check[data-id='pad.pickup_drop']")
	check_el.query_selector(".passb").click()
	await _frames(3)
	var saved: Variant = JSON.parse_string(FileAccess.get_file_as_string(kit.RESULTS_PATH))
	var ok: bool = saved is Dictionary and saved.get("results", {}).get("pad.pickup_drop", {}).get("result", "") == "pass"
	_report("results.pass_saved_to_json", ok)
	check_el.query_selector(".failb").click()
	await _frames(3)
	saved = JSON.parse_string(FileAccess.get_file_as_string(kit.RESULTS_PATH))
	_report("results.fail_overwrites", saved.get("results", {}).get("pad.pickup_drop", {}).get("result", "") == "fail")
	page.get_element_by_id("clear").click()
	await _frames(3)
	_report("results.clear_removes_file", not FileAccess.file_exists(kit.RESULTS_PATH))
