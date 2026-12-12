extends Control

# An HtmlView with a text field and a textarea. The state a browser test cannot read from a canvas is published to
# window.__ime as JSON: the values, the events fired, the IME text the display server reports and the fields' rectangles.

var view: HtmlView
var events: Array = []
var last_json := ""


func _ready() -> void:
	view = HtmlView.new()
	view.set_anchors_preset(Control.PRESET_FULL_RECT)
	add_child(view)
	view.load_html_string("""<style>
		body { margin: 0; background: #f4f4f4; font: 24px sans-serif }
		input, textarea { box-sizing: border-box; display: block; margin: 20px; width: 400px; font: 24px sans-serif }
		input { height: 44px }
		textarea { height: 120px }
		#g { margin-top: 60px }
	</style>
	<body><input id="f" value="ab"><textarea id="t"></textarea><input id="g" value="low">""")
	view.update_now()
	for id in ["f", "t", "g"]:
		var el := view.get_element_by_id(id)
		for type in ["input", "change", "focus", "blur"]:
			el.add_event_listener(type, func(_e): _log(id + ":" + type))
	view.grab_focus()


func _log(entry: String) -> void:
	events.append(entry)
	_publish()


func _rect(id: String) -> Array:
	var r := view.get_element_by_id(id).get_bounding_rect()
	return [r.position.x, r.position.y, r.size.x, r.size.y]


func _publish() -> void:
	var f := view.get_element_by_id("f")
	var t := view.get_element_by_id("t")
	var focused := view.get_focused_element()
	var state := {
		"f": f.get_value(), "t": t.get_value(),
		"ime": DisplayServer.ime_get_text(),
		"ime_selection": [DisplayServer.ime_get_selection().x, DisplayServer.ime_get_selection().y],
		"events": events,
		"focused": focused.get_id() if focused else "",
		"rect_f": _rect("f"), "rect_t": _rect("t"), "rect_g": _rect("g"),
		"scroll": view.get_scroll_offset().y,
		"vk_height": DisplayServer.virtual_keyboard_get_height(),
		"selection_f": [f.get_selection_range().x, f.get_selection_range().y],
	}
	var json := JSON.stringify(state)
	if json != last_json:
		last_json = json
		JavaScriptBridge.eval("window.__ime = " + json)


func _process(_delta: float) -> void:
	_publish()
