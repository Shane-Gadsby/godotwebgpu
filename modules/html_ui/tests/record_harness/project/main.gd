extends Control

# The game of the record harness: an HtmlView on ui.html, and user://state.json, which the editor side reads to find where to click (the
# border boxes of the elements, in window pixels) and to see what the page did.

var view: HtmlView

func _ready() -> void:
	view = HtmlView.new()
	view.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	view.document = load("res://ui.html")
	add_child(view)
	RecordPage.wire(view)
	var timer := Timer.new()
	timer.wait_time = 0.2
	timer.autostart = true
	timer.timeout.connect(_tick)
	add_child(timer)

func _rect(el) -> Array:
	if el == null:
		return []
	var r: Rect2 = el.get_bounding_rect()
	return [r.position.x, r.position.y, r.size.x, r.size.y]

func _tick() -> void:
	var out = view.get_element_by_id("out")
	if out == null:
		return
	var dlg = view.get_element_by_id("dlg")
	var state := {
		"out": str(out.text_content),
		"dialog_shown": dlg != null and dlg.get_computed_style("display") != "none",
		"open": _rect(view.get_element_by_id("open")),
		"nm": _rect(view.get_element_by_id("nm")),
		"ok": _rect(view.query_selector("[data-test=ok]")),
		"nm_value": str(view.get_element_by_id("nm").value),
	}
	var f := FileAccess.open("user://state.json", FileAccess.WRITE)
	f.store_string(JSON.stringify(state))
