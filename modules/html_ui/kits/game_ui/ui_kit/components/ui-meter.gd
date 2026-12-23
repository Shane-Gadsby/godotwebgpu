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


func _refresh() -> void:
	if host == null or not host.is_valid():
		return
	var current := maxf(value, 0.0)
	var maximum := maxf(float(host.get_attribute("max") if host.has_attribute("max") else "100"), 1.0)
	var fraction := clampf(current / maximum, 0.0, 1.0)
	var label_element := host.query_selector(".ui-meter-label")
	var numbers := host.query_selector(".ui-meter-numbers")
	var track := host.query_selector(".ui-meter-track")
	var fill := host.query_selector(".ui-meter-fill")
	if label_element:
		label_element.text_content = tr(label)
	if numbers:
		numbers.text_content = "%d / %d" % [roundi(current), roundi(maximum)]
	if track:
		track.set_attribute("aria-valuenow", str(roundi(current)))
		track.set_attribute("aria-valuemin", "0")
		track.set_attribute("aria-valuemax", str(roundi(maximum)))
		track.set_attribute("aria-label", tr(label))
	if fill:
		fill.set_style("width", "%s%%" % snappedf(fraction * 100.0, 0.1))
	host.toggle_class("-low", fraction < 0.25)
