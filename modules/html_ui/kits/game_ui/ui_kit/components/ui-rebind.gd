extends HtmlComponent
## <ui-rebind action="...">: shows an action's keyboard and gamepad binding, starts a capture when one is pressed and follows the
## input map while it changes. The Controls tab owns the "press a key" dialog; this row only starts the capture.
## `action` is an exported variable: the attribute of the same name sets it before `_ready` and whenever it changes.

const UiKit := preload("../kit.gd")

@export var action := ""

var _kit: RefCounted



func _ready(_host_element: HtmlElement) -> void:
	_kit = UiKit.get_instance()
	_kit.input.bindings_changed.connect(_on_bindings_changed)
	_kit.input.capture_started.connect(_on_capture_changed)
	_kit.input.capture_ended.connect(_on_capture_changed)
	_kit.settings.changed.connect(_on_setting_changed)
	_refresh()


func _removed() -> void:
	if _kit == null:
		return
	_kit.input.bindings_changed.disconnect(_on_bindings_changed)
	_kit.input.capture_started.disconnect(_on_capture_changed)
	_kit.input.capture_ended.disconnect(_on_capture_changed)
	_kit.settings.changed.disconnect(_on_setting_changed)


func _attribute_changed(name: String, _old: String, _new_value: String) -> void:
	if name == "action":
		_refresh() # `action` already holds the new value


func _on_bindings_changed(changed_action: String) -> void:
	if changed_action == action:
		_refresh()


func _on_setting_changed(key: String, _value: Variant) -> void:
	if key == "language/locale":
		_refresh()


func _on_capture_changed(_a = null, _b = null) -> void:
	_refresh()


func _on_bind_keyboard() -> void:
	_kit.input.begin_capture(action, "keyboard")


func _on_bind_gamepad() -> void:
	_kit.input.begin_capture(action, "gamepad")


func _on_reset() -> void:
	_kit.input.reset_action(action)


# The template calls these (a binding in a component's template finds a method of the component's script); they only read the input map.
# `action` arrives with the page's `bind:attr.action`, after `_ready`, so until then there is nothing to show.
func _ready_to_show() -> bool:
	return _kit != null and not action.is_empty()


func label_text() -> String:
	return tr(_kit.input.get_label(action)) if _ready_to_show() else ""


func reset_name() -> String:
	if not _ready_to_show():
		return ""
	return "%s: %s" % [tr("Reset to default"), label_text()]


func reset_disabled() -> bool:
	return _kit.input.is_default(action) if _ready_to_show() else true


func slot_listening(slot: String) -> bool:
	return _ready_to_show() and _kit.input.is_capturing() and _kit.input.get_capture_action() == action and _kit.input.get_capture_slot() == slot


func slot_unbound(slot: String) -> bool:
	return _ready_to_show() and _kit.input.get_event(action, slot) == null and not slot_listening(slot)


func slot_text(slot: String) -> String:
	if not _ready_to_show():
		return ""
	if slot_listening(slot):
		return tr("Press a button...") if slot == "gamepad" else tr("Press a key...")
	var event: InputEvent = _kit.input.get_event(action, slot)
	return tr("Unbound") if event == null else _kit.input.describe(event)


func slot_name(slot: String) -> String:
	if not _ready_to_show():
		return ""
	var slot_label := tr("Keyboard and mouse") if slot == "keyboard" else tr("Gamepad")
	return "%s, %s: %s" % [label_text(), slot_label, slot_text(slot)]


# An input, a language or a capture changed something the template reads: it reads it all again.
func _refresh() -> void:
	if host == null or not host.is_valid():
		return
	host.notify_changed("")
	# An attribute of the component's own elements is set here, not bound: a row the page makes in the same update as its own bindings
	# would have an attribute binding read before this script is attached (a console warning), where a text or class binding just reads again.
	for slot in ["keyboard", "gamepad"]:
		var button := host.query_selector("button[data-slot=%s]" % slot)
		if button:
			button.set_attribute("aria-label", slot_name(slot))
	var reset := host.query_selector("button.reset")
	if reset:
		reset.set_attribute("aria-label", reset_name())
		if reset_disabled():
			reset.set_attribute("disabled", "")
		else:
			reset.remove_attribute("disabled")
