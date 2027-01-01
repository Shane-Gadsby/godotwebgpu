extends HtmlComponent
## <ui-meter>: label, a fill that follows value/max, and the numbers. Under a quarter full the host gets the class `-low`.
## `value` and `label` are exported variables: the attributes of the same name set them, typed, before `_ready` and whenever they
## change (`bind:attr.value="hp"` passes the number itself). `max` is read by hand, because a variable called max would hide the
## built-in function.

const UiKit := preload("../kit.gd")

@export var value := 0.0
@export var label := ""

var _kit: RefCounted


func _ready(_host_element: HtmlElement) -> void:
	_kit = UiKit.get_instance()
	_kit.settings.changed.connect(_on_setting_changed)
	_refresh()


func _removed() -> void:
	if _kit:
		_kit.settings.changed.disconnect(_on_setting_changed)


func _on_setting_changed(key: String, _value: Variant) -> void:
	if key == "language/locale":
		_refresh()


func _attribute_changed(_name: String, _old: String, _new: String) -> void:
	_refresh()


# The template calls these (a binding in a component's template finds a method of the component's script).
func label_text() -> String:
	return tr(label)


func shown_value() -> int:
	return roundi(maxf(value, 0.0))


func shown_max() -> int:
	return roundi(_maximum())


func numbers() -> String:
	return "%d / %d" % [shown_value(), shown_max()]


func percent() -> float:
	return snappedf(_fraction() * 100.0, 0.1)


func _maximum() -> float:
	return maxf(float(host.get_attribute("max") if host != null and host.has_attribute("max") else "100"), 1.0)


func _fraction() -> float:
	return clampf(maxf(value, 0.0) / _maximum(), 0.0, 1.0)


func _refresh() -> void:
	if host == null or not host.is_valid():
		return
	host.notify_changed("")
	host.toggle_class("-low", _fraction() < 0.25)
