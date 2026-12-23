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


func _refresh() -> void:
	if host == null or not host.is_valid():
		return
	var label := host.query_selector(".ui-row-label")
	if label:
		label.text_content = tr(_kit.input.get_label(action))
	for slot in ["keyboard", "gamepad"]:
		var button := host.query_selector("button[data-slot=%s]" % slot)
		if button == null:
			continue
		var event: InputEvent = _kit.input.get_event(action, slot)
		var listening: bool = _kit.input.is_capturing() and _kit.input.get_capture_action() == action and _kit.input.get_capture_slot() == slot
		var text := ""
		if listening:
			text = tr("Press a button...") if slot == "gamepad" else tr("Press a key...")
		elif event == null:
			text = tr("Unbound")
		else:
			text = _kit.input.describe(event)
		button.text_content = text
		button.toggle_class("-listening", listening)
		button.toggle_class("-unbound", event == null and not listening)
		button.set_attribute("aria-label", "%s, %s: %s" % [tr(_kit.input.get_label(action)), tr("Keyboard and mouse") if slot == "keyboard" else tr("Gamepad"), text])
	var reset := host.query_selector("button.reset")
	if reset:
		reset.set_attribute("aria-label", "%s: %s" % [tr("Reset to default"), tr(_kit.input.get_label(action))])
		if _kit.input.is_default(action):
			reset.set_attribute("disabled", "")
		else:
			reset.remove_attribute("disabled")
