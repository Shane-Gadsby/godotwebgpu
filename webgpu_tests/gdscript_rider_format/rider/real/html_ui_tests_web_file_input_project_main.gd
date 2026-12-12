extends Control

# An HtmlView with a single and a multiple file input. What a browser test cannot read from a canvas is published to window.__fi as JSON: the
# files each field holds (paths in the engine's file system), what the engine can read of them, the events fired and the fields' rectangles.
# `?disabled` in the page's URL disables both fields (the selftest: no chooser may open).

var view: HtmlView
var events: Array = []
var last_json := ""


func _ready() -> void:
	view = HtmlView.new()
	view.set_anchors_preset(Control.PRESET_FULL_RECT)
	add_child(view)
	var off := ""
	if OS.has_feature("web") and str(JavaScriptBridge.eval("location.search")).contains("disabled"):
		off = " disabled"
	view.load_html_string("""<style>
		body { margin: 0; background: #f4f4f4; font: 20px sans-serif }
		input { display: block; margin: 20px; font: 20px sans-serif }
	</style>
	<body><input id="f" type="file"%s><input id="m" type="file" multiple accept=".txt,image/*"%s>""" % [off, off])
	view.update_now()
	for id in ["f", "m"]:
		var el := view.get_element_by_id(id)
		for type in ["input", "change"]:
			el.add_event_listener(type, func(_e): _log(id + ":" + type))
	view.grab_focus()


func _log(entry: String) -> void:
	events.append(entry)
	_publish()


func _rect(id: String) -> Array:
	var r := view.get_element_by_id(id).get_bounding_rect()
	return [r.position.x, r.position.y, r.size.x, r.size.y]


func _read(paths: PackedStringArray) -> Array:
	var out := []
	for p in paths:
		out.append({"path": p, "name": p.get_file(), "text": FileAccess.get_file_as_string(p),
			"length": FileAccess.get_file_as_bytes(p).size()})
	return out


func _publish() -> void:
	var state := {
		"f": _read(view.get_element_by_id("f").get_files()),
		"m": _read(view.get_element_by_id("m").get_files()),
		"events": events,
		"rect_f": _rect("f"), "rect_m": _rect("m"),
	}
	var json := JSON.stringify(state)
	if json != last_json:
		last_json = json
		JavaScriptBridge.eval("window.__fi = " + json)


func _process(_delta: float) -> void:
	_publish()
