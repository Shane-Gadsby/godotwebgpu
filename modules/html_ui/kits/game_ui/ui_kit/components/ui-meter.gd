extends RefCounted
## <ui-meter>: label, a fill that follows value/max, and the numbers. Under a quarter full the host gets the class `-low`.

const UiKit := preload("../kit.gd")

var _host: HtmlElement
var _kit: RefCounted


func _ready(host: HtmlElement) -> void:
	_host = host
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
	if _host == null or not _host.is_valid():
		return
	var value := maxf(float(_host.get_attribute("value")), 0.0)
	var maximum := maxf(float(_host.get_attribute("max") if _host.has_attribute("max") else "100"), 1.0)
	var fraction := clampf(value / maximum, 0.0, 1.0)
	var label := _host.query_selector(".ui-meter-label")
	var numbers := _host.query_selector(".ui-meter-numbers")
	var track := _host.query_selector(".ui-meter-track")
	var fill := _host.query_selector(".ui-meter-fill")
	if label:
		label.text_content = tr(_host.get_attribute("label"))
	if numbers:
		numbers.text_content = "%d / %d" % [roundi(value), roundi(maximum)]
	if track:
		track.set_attribute("aria-valuenow", str(roundi(value)))
		track.set_attribute("aria-valuemin", "0")
		track.set_attribute("aria-valuemax", str(roundi(maximum)))
		track.set_attribute("aria-label", tr(_host.get_attribute("label")))
	if fill:
		fill.set_style("width", "%s%%" % snappedf(fraction * 100.0, 0.1))
	_host.toggle_class("-low", fraction < 0.25)
