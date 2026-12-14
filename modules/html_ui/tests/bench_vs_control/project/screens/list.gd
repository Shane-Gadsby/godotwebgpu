extends "res://screens/base.gd"
# A 5,000 row scrolling list in a 1000x940 scroll area: rank, name and score per row, alternate row shading. Each frame sends
# one mouse wheel notch to it, the direction flipping every 100 frames.

const ROWS := 5000
const AREA := Rect2(24, 100, 1000, 940)

var scroller: ScrollContainer
var status: Label
var e_status: HtmlElement
var e_list: HtmlElement
var row_css := "" # list_cv.gd adds content-visibility: auto to the rows

func screen_name() -> String:
	return "list"

func build_control(p_root: Control) -> void:
	background(p_root)
	theme_ = make_theme()
	p_root.theme = theme_
	label(p_root, "Leaderboard", 28, ACCENT, Vector2(24, 24))
	var btn := Button.new()
	btn.text = "Sort"
	btn.position = Vector2(700, 24)
	btn.size = Vector2(120, 44)
	btn.pressed.connect(func(): status.text = "Sorted"; clicked.emit())
	p_root.add_child(btn)
	click_control = btn
	status = label(p_root, "", 16, MUTED, Vector2(840, 34))
	scroller = ScrollContainer.new()
	scroller.position = AREA.position
	scroller.size = AREA.size
	scroller.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	p_root.add_child(scroller)
	var box := VBoxContainer.new()
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.add_theme_constant_override("separation", 0)
	scroller.add_child(box)
	var odd := flat(Color("#181e2b"), 0, Color(0, 0, 0, 0), 0, Vector4(8, 0, 8, 0))
	var even := flat(PANEL, 0, Color(0, 0, 0, 0), 0, Vector4(8, 0, 8, 0))
	for i in ROWS:
		var row := PanelContainer.new()
		row.custom_minimum_size = Vector2(0, 28)
		row.add_theme_stylebox_override("panel", odd if i % 2 else even)
		var hb := HBoxContainer.new()
		row.add_child(hb)
		var rank := label(hb, str(i + 1), 16, MUTED, Vector2.ZERO, Vector2(80, 0))
		var who := label(hb, "Player %d" % i, 16, ACCENT if i % 7 == 0 else TEXT)
		who.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		label(hb, str(100000 - i * 7), 16, TEXT, Vector2.ZERO, Vector2(120, 0), HORIZONTAL_ALIGNMENT_RIGHT)
		box.add_child(row)
		rank.mouse_filter = Control.MOUSE_FILTER_PASS

func build_html(p_root: Control) -> void:
	var css := """
	.title { position: absolute; left: 24px; top: 24px; font-size: 28px; color: #ffb000; }
	.sort { position: absolute; left: 700px; top: 24px; width: 120px; height: 44px; color: #e8ecf4; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; }
	.sort:hover { background: #3a4560; border-color: #ffb000; }
	#status { position: absolute; left: 840px; top: 34px; color: #8a93a8; }
	#list { position: absolute; left: 24px; top: 100px; width: 1000px; height: 940px; overflow-y: auto; margin: 0; padding: 0; list-style: none; }
	#list li { display: flex; flex-direction: row; align-items: center; height: 28px; padding: 0 8px; background: #1d2330; ROWCSS }
	#list li:nth-child(odd) { background: #181e2b; }
	.rank { width: 80px; color: #8a93a8; }
	.who { flex: 1 1 auto; }
	.me { color: #ffb000; }
	.score { width: 120px; text-align: right; }
	"""
	css = css.replace("ROWCSS", row_css)
	var h := "<div class='title'>Leaderboard</div><button class='sort' id='sort'>Sort</button><div id='status'></div><ul id='list'>"
	for i in ROWS:
		h += "<li><span class='rank'>%d</span><span class='who%s'>Player %d</span><span class='score'>%d</span></li>" % [i + 1, " me" if i % 7 == 0 else "", i, 100000 - i * 7]
	h += "</ul>"
	make_view(p_root, css, h)
	e_status = view.get_element_by_id("status")
	click_element = view.get_element_by_id("sort")
	click_element.add_event_listener("click", func(): e_status.text_content = "Sorted"; clicked.emit())

func step(_impl: String, p_frame: int, _delta: float) -> void:
	var button := MOUSE_BUTTON_WHEEL_DOWN if (p_frame / 100) % 2 == 0 else MOUSE_BUTTON_WHEEL_UP
	inject_wheel(AREA.get_center(), button)

func extra_stats(p_impl: String) -> Dictionary:
	if p_impl == "control":
		return {"scroll_px": scroller.scroll_vertical}
	return {}
