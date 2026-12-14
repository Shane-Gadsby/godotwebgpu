extends RefCounted
## Input remapping for the Controls tab: a list of rebindable actions, two slots each (keyboard and mouse, gamepad), capture of the next
## input, conflicts and a save file.
##
## A game lists its actions once:
##
##   UiKit.get_instance().input.configure([
##       {"action": "move_forward", "label": "Move forward", "group": "Movement"},
##       {"action": "jump", "label": "Jump", "group": "Movement"},
##   ])
##
## The InputMap at that moment is the default binding. The player's changes go into the InputMap at once and into
## user://ui_kit_input.cfg on `save()`; `load_file()` puts a saved layout back. The Controls tab drives `begin_capture()` and
## `feed_event()`; a game with its own UI can do the same.
##
## Conflicts are checked per `context` (an action's own, "game" by default), so a key may be used by a menu action and a gameplay one,
## but not by two gameplay actions: the capture then ends with status "conflict" and the caller picks `resolve_conflict()`.

signal bindings_changed(action: String)
signal capture_started(action: String, slot: String)
## status is "bound", "cancelled", "conflict" (see `get_pending_conflict()`) or "reserved" (the input is not allowed).
signal capture_ended(status: String)

const PATH := "user://ui_kit_input.cfg"
const SLOT_KEYBOARD := "keyboard"
const SLOT_GAMEPAD := "gamepad"
const SLOTS := [SLOT_KEYBOARD, SLOT_GAMEPAD]
const AXIS_ENGAGE := 0.6
## Seconds after the capture starts in which a mouse button is ignored: the click that started it is still being released.
const MOUSE_GRACE := 0.3
## A capture nobody answers ends by itself (a gamepad player has no key to cancel with).
const CAPTURE_TIMEOUT := 12.0

## True: every change is written to the file at once, so a layout survives a crash and no screen has to remember to save.
var autosave := true
var actions: Array[Dictionary] = []
var _defaults := {}   # action -> Array[InputEvent]
var _capture_action := ""
var _capture_slot := ""
var _capture_started_msec := 0
var _pending: Dictionary = {}   # {action, slot, event, other, other_label}
var _quiet := false


func configure(list: Array) -> void:
	actions.clear()
	_defaults.clear()
	for entry in list:
		var item: Dictionary = {
			"action": String(entry["action"]),
			"label": String(entry.get("label", entry["action"])),
			"group": String(entry.get("group", "")),
			"context": String(entry.get("context", "game")),
		}
		actions.append(item)
		if InputMap.has_action(item.action):
			_defaults[item.action] = InputMap.action_get_events(item.action).duplicate(true)
		else:
			_defaults[item.action] = []
			InputMap.add_action(item.action)


func get_actions() -> Array[Dictionary]:
	return actions


func get_groups() -> PackedStringArray:
	var out := PackedStringArray()
	for a in actions:
		if not out.has(a.group):
			out.append(a.group)
	return out


func get_label(action: String) -> String:
	for a in actions:
		if a.action == action:
			return a.label
	return action


# ---------------------------------------------------------------------------------------------------------------------
# Reading


## The events an action has in a slot (usually one).
func get_events(action: String, slot: String) -> Array[InputEvent]:
	var out: Array[InputEvent] = []
	if not InputMap.has_action(action):
		return out
	for e in InputMap.action_get_events(action):
		if slot_of(e) == slot:
			out.append(e)
	return out


func get_event(action: String, slot: String) -> InputEvent:
	var events := get_events(action, slot)
	return events[0] if not events.is_empty() else null


## Which slot an event belongs to: keys and mouse buttons are the keyboard's, buttons and sticks the gamepad's.
static func slot_of(event: InputEvent) -> String:
	if event is InputEventJoypadButton or event is InputEventJoypadMotion:
		return SLOT_GAMEPAD
	return SLOT_KEYBOARD


func is_default(action: String) -> bool:
	var now := InputMap.action_get_events(action)
	var base: Array = _defaults.get(action, [])
	if now.size() != base.size():
		return false
	for e in now:
		var found := false
		for b in base:
			if same_input(e, b):
				found = true
				break
		if not found:
			return false
	return true


## Text for a binding, for a button: "Space", "Ctrl+S", "Mouse left", "A (south)", "Left stick right".
static func describe(event: InputEvent) -> String:
	if event == null:
		return ""
	if event is InputEventKey:
		var code: int = event.get_physical_keycode_with_modifiers() if event.physical_keycode != 0 else event.get_keycode_with_modifiers()
		return OS.get_keycode_string(code)
	if event is InputEventMouseButton:
		match event.button_index:
			MOUSE_BUTTON_LEFT: return "Mouse left"
			MOUSE_BUTTON_RIGHT: return "Mouse right"
			MOUSE_BUTTON_MIDDLE: return "Mouse middle"
			MOUSE_BUTTON_WHEEL_UP: return "Wheel up"
			MOUSE_BUTTON_WHEEL_DOWN: return "Wheel down"
			MOUSE_BUTTON_XBUTTON1: return "Mouse back"
			MOUSE_BUTTON_XBUTTON2: return "Mouse forward"
		return "Mouse %d" % event.button_index
	if event is InputEventJoypadButton:
		return _button_name(event.button_index)
	if event is InputEventJoypadMotion:
		return _axis_name(event.axis, event.axis_value)
	return event.as_text()


static func _button_name(button: int) -> String:
	match button:
		JOY_BUTTON_A: return "South (A)"
		JOY_BUTTON_B: return "East (B)"
		JOY_BUTTON_X: return "West (X)"
		JOY_BUTTON_Y: return "North (Y)"
		JOY_BUTTON_BACK: return "Back"
		JOY_BUTTON_GUIDE: return "Guide"
		JOY_BUTTON_START: return "Start"
		JOY_BUTTON_LEFT_STICK: return "Left stick press"
		JOY_BUTTON_RIGHT_STICK: return "Right stick press"
		JOY_BUTTON_LEFT_SHOULDER: return "Left bumper"
		JOY_BUTTON_RIGHT_SHOULDER: return "Right bumper"
		JOY_BUTTON_DPAD_UP: return "D-pad up"
		JOY_BUTTON_DPAD_DOWN: return "D-pad down"
		JOY_BUTTON_DPAD_LEFT: return "D-pad left"
		JOY_BUTTON_DPAD_RIGHT: return "D-pad right"
	return "Button %d" % button


static func _axis_name(axis: int, value: float) -> String:
	match axis:
		JOY_AXIS_LEFT_X: return "Left stick right" if value > 0.0 else "Left stick left"
		JOY_AXIS_LEFT_Y: return "Left stick down" if value > 0.0 else "Left stick up"
		JOY_AXIS_RIGHT_X: return "Right stick right" if value > 0.0 else "Right stick left"
		JOY_AXIS_RIGHT_Y: return "Right stick down" if value > 0.0 else "Right stick up"
		JOY_AXIS_TRIGGER_LEFT: return "Left trigger"
		JOY_AXIS_TRIGGER_RIGHT: return "Right trigger"
	return "Axis %d" % axis


## True when two events are the same physical input (a key with the same modifiers, a button, a stick direction).
static func same_input(a: InputEvent, b: InputEvent) -> bool:
	if a == null or b == null or a.get_class() != b.get_class():
		return false
	if a is InputEventKey:
		var ka: int = (a.physical_keycode if a.physical_keycode != 0 else a.keycode)
		var kb: int = (b.physical_keycode if b.physical_keycode != 0 else b.keycode)
		return ka == kb and a.ctrl_pressed == b.ctrl_pressed and a.shift_pressed == b.shift_pressed and a.alt_pressed == b.alt_pressed and a.meta_pressed == b.meta_pressed
	if a is InputEventMouseButton:
		return a.button_index == b.button_index
	if a is InputEventJoypadButton:
		return a.button_index == b.button_index
	if a is InputEventJoypadMotion:
		return a.axis == b.axis and signf(a.axis_value) == signf(b.axis_value)
	return false


# ---------------------------------------------------------------------------------------------------------------------
# Capturing


func is_capturing() -> bool:
	return not _capture_action.is_empty()


func get_capture_action() -> String:
	return _capture_action


func get_capture_slot() -> String:
	return _capture_slot


func begin_capture(action: String, slot: String) -> void:
	if not SLOTS.has(slot) or not InputMap.has_action(action):
		push_error("UiKit input: cannot capture '%s' in slot '%s'" % [action, slot])
		return
	_pending = {}
	_capture_action = action
	_capture_slot = slot
	_capture_started_msec = Time.get_ticks_msec()
	capture_started.emit(action, slot)


func cancel_capture() -> void:
	if not is_capturing():
		return
	_capture_action = ""
	_capture_slot = ""
	capture_ended.emit("cancelled")


## Offers a raw input event to the capture. True when it was used up (the caller then marks it handled). Escape cancels a keyboard
## capture and Back or Start a gamepad one; nothing else of those is bindable.
func feed_event(event: InputEvent) -> bool:
	if not is_capturing():
		return false
	if _capture_slot == SLOT_KEYBOARD:
		if event is InputEventKey and event.pressed and not event.echo:
			if event.keycode == KEY_ESCAPE:
				cancel_capture()
				return true
			if event.keycode in [KEY_SHIFT, KEY_CTRL, KEY_ALT, KEY_META]:
				return true
			return _finish(_clean_key(event))
		if event is InputEventMouseButton and event.pressed:
			if (Time.get_ticks_msec() - _capture_started_msec) / 1000.0 < MOUSE_GRACE:
				return true
			var mouse := InputEventMouseButton.new()
			mouse.button_index = event.button_index
			return _finish(mouse)
		return false
	if event is InputEventJoypadButton and event.pressed:
		if event.button_index in [JOY_BUTTON_BACK, JOY_BUTTON_START, JOY_BUTTON_GUIDE]:
			cancel_capture()
			return true
		var button := InputEventJoypadButton.new()
		button.button_index = event.button_index
		return _finish(button)
	if event is InputEventJoypadMotion and absf(event.axis_value) >= AXIS_ENGAGE:
		var motion := InputEventJoypadMotion.new()
		motion.axis = event.axis
		motion.axis_value = signf(event.axis_value)
		return _finish(motion)
	return event is InputEventJoypadMotion or event is InputEventJoypadButton


## Milliseconds the capture has waited: the screen calls cancel_capture() past CAPTURE_TIMEOUT.
func get_capture_age() -> float:
	return (Time.get_ticks_msec() - _capture_started_msec) / 1000.0 if is_capturing() else 0.0


func _clean_key(event: InputEventKey) -> InputEventKey:
	var key := InputEventKey.new()
	key.physical_keycode = event.physical_keycode if event.physical_keycode != 0 else event.keycode
	key.ctrl_pressed = event.ctrl_pressed
	key.shift_pressed = event.shift_pressed
	key.alt_pressed = event.alt_pressed
	key.meta_pressed = event.meta_pressed
	return key


func _finish(event: InputEvent) -> bool:
	var action := _capture_action
	var slot := _capture_slot
	_capture_action = ""
	_capture_slot = ""
	var other := find_conflict(action, event)
	if other.is_empty():
		bind(action, slot, event)
		capture_ended.emit("bound")
	else:
		_pending = {"action": action, "slot": slot, "event": event, "other": other, "other_label": get_label(other)}
		capture_ended.emit("conflict")
	return true


## The action in the same context that already uses this input, or "".
func find_conflict(action: String, event: InputEvent) -> String:
	var context := _context_of(action)
	for a in actions:
		if a.action == action or a.context != context:
			continue
		for e in InputMap.action_get_events(a.action):
			if same_input(e, event):
				return a.action
	return ""


func get_pending_conflict() -> Dictionary:
	return _pending


## "swap": the other action takes this action's old binding in the slot. "replace": the other action loses the input. "cancel":
## nothing changes. Emits capture_ended("bound") or ("cancelled").
func resolve_conflict(choice: String) -> void:
	if _pending.is_empty():
		return
	var p := _pending
	_pending = {}
	match choice:
		"swap":
			var old := get_event(p.action, p.slot)
			unbind(p.other, p.slot, p.event)
			if old != null:
				bind(p.other, p.slot, old)
			bind(p.action, p.slot, p.event)
			capture_ended.emit("bound")
		"replace":
			unbind(p.other, p.slot, p.event)
			bind(p.action, p.slot, p.event)
			capture_ended.emit("bound")
		_:
			capture_ended.emit("cancelled")


# ---------------------------------------------------------------------------------------------------------------------
# Changing


## Makes `event` the action's binding in the slot, replacing the slot's old one. It does not look for conflicts (capturing does):
## the input is shared with any action that has it.
func bind(action: String, slot: String, event: InputEvent) -> void:
	for e in get_events(action, slot):
		InputMap.action_erase_event(action, e)
	InputMap.action_add_event(action, event)
	_changed(action)


## Removes the binding of `like` (any, with null) in the slot from an action.
func unbind(action: String, slot: String, like: InputEvent = null) -> void:
	for e in get_events(action, slot):
		if like == null or same_input(e, like):
			InputMap.action_erase_event(action, e)
	_changed(action)


func reset_action(action: String) -> void:
	if not InputMap.has_action(action):
		return
	InputMap.action_erase_events(action)
	for e in _defaults.get(action, []):
		InputMap.action_add_event(action, e.duplicate())
	_changed(action)


func reset_all() -> void:
	_quiet = true
	for a in actions:
		reset_action(a.action)
	_quiet = false
	if autosave:
		save()


func _changed(action: String) -> void:
	if autosave and not _quiet:
		save()
	bindings_changed.emit(action)


func _context_of(action: String) -> String:
	for a in actions:
		if a.action == action:
			return a.context
	return "game"


# ---------------------------------------------------------------------------------------------------------------------
# Saving


func save() -> Error:
	var file := ConfigFile.new()
	for a in actions:
		if is_default(a.action):
			continue
		var list := []
		for e in InputMap.action_get_events(a.action):
			var d := serialize(e)
			if not d.is_empty():
				list.append(d)
		file.set_value("bindings", a.action, list)
	return file.save(PATH)


func load_file() -> Error:
	var file := ConfigFile.new()
	var err := file.load(PATH)
	if err != OK:
		return err
	if not file.has_section("bindings"):
		return OK
	for a in actions:
		if not file.has_section_key("bindings", a.action):
			continue
		var saved: Variant = file.get_value("bindings", a.action)
		if typeof(saved) != TYPE_ARRAY:
			continue
		InputMap.action_erase_events(a.action)
		for d in saved:
			var e := deserialize(d)
			if e != null:
				InputMap.action_add_event(a.action, e)
		bindings_changed.emit(a.action)
	return OK


func delete_file() -> void:
	if FileAccess.file_exists(PATH):
		DirAccess.remove_absolute(ProjectSettings.globalize_path(PATH))


## An event as plain data (a file of ours is never read back as objects).
static func serialize(event: InputEvent) -> Dictionary:
	if event is InputEventKey:
		return {"t": "key", "p": event.physical_keycode, "k": event.keycode, "c": event.ctrl_pressed, "s": event.shift_pressed, "a": event.alt_pressed, "m": event.meta_pressed}
	if event is InputEventMouseButton:
		return {"t": "mouse", "b": event.button_index}
	if event is InputEventJoypadButton:
		return {"t": "pad", "b": event.button_index}
	if event is InputEventJoypadMotion:
		return {"t": "axis", "x": event.axis, "v": signf(event.axis_value)}
	return {}


static func deserialize(d: Variant) -> InputEvent:
	if typeof(d) != TYPE_DICTIONARY or not d.has("t"):
		return null
	match d["t"]:
		"key":
			var key := InputEventKey.new()
			key.physical_keycode = int(d.get("p", 0))
			key.keycode = int(d.get("k", 0))
			key.ctrl_pressed = bool(d.get("c", false))
			key.shift_pressed = bool(d.get("s", false))
			key.alt_pressed = bool(d.get("a", false))
			key.meta_pressed = bool(d.get("m", false))
			return key
		"mouse":
			var mouse := InputEventMouseButton.new()
			mouse.button_index = int(d.get("b", 0))
			return mouse
		"pad":
			var button := InputEventJoypadButton.new()
			button.button_index = int(d.get("b", 0))
			return button
		"axis":
			var motion := InputEventJoypadMotion.new()
			motion.axis = int(d.get("x", 0))
			motion.axis_value = float(d.get("v", 1.0))
			return motion
	return null
