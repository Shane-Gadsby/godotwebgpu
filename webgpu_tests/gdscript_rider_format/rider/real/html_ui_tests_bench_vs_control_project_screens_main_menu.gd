extends "res://screens/base.gd"

# A title screen: a title, six buttons, a news panel, a patch notes panel and a version label. Static: measured idle.

const BUTTONS := ["Continue", "New Game", "Load Game", "Options", "Credits", "Quit"]
const NEWS := ["Season 4 begins on Friday", "Double embers all weekend", "New map: The Cinder Vale",
	"Servers will restart at 03:00", "Community event: build a beacon"]
const NOTES := ["Fixed the lantern flicker", "Raised the arrow damage by 5%", "Smoother camera on slopes",
	"Shop prices rebalanced", "Fewer crashes when loading saves", "Better controller support"]

var status: Label
var status_el: HtmlElement

func screen_name() -> String:
	return "main_menu"

func is_static() -> bool:
	return true

func build_control(p_root: Control) -> void:
	background(p_root)
	theme_ = make_theme()
	var col := VBoxContainer.new()
	col.theme = theme_
	col.position = Vector2(780, 180)
	col.custom_minimum_size = Vector2(360, 0)
	col.size = Vector2(360, 700)
	col.add_theme_constant_override("separation", 14)
	p_root.add_child(col)
	label(col, "ASHFALL", 72, ACCENT, Vector2.ZERO, Vector2.ZERO, HORIZONTAL_ALIGNMENT_CENTER)
	label(col, "A game of embers", 20, MUTED, Vector2.ZERO, Vector2.ZERO, HORIZONTAL_ALIGNMENT_CENTER)
	var gap := Control.new()
	gap.custom_minimum_size = Vector2(0, 24)
	col.add_child(gap)
	for b in BUTTONS:
		var btn := Button.new()
		btn.text = b
		btn.custom_minimum_size = Vector2(360, 56)
		btn.add_theme_font_size_override("font_size", 22)
		col.add_child(btn)
		if b == "New Game":
			click_control = btn
			btn.pressed.connect(_on_pressed)
	status = label(col, "", 16, MUTED, Vector2.ZERO, Vector2.ZERO, HORIZONTAL_ALIGNMENT_CENTER)
	_panel_control(p_root, Vector2(60, 700), Vector2(460, 300), "News", NEWS)
	_panel_control(p_root, Vector2(1400, 700), Vector2(460, 300), "Patch notes", NOTES)
	label(p_root, "v1.4.2 build 18734", 14, MUTED, Vector2(1700, 1040))

func _panel_control(p_root: Control, p_pos: Vector2, p_size: Vector2, p_title: String, p_lines: Array) -> void:
	var p := PanelContainer.new()
	p.theme = theme_
	p.position = p_pos
	p.size = p_size
	p_root.add_child(p)
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 8)
	p.add_child(v)
	label(v, p_title, 22, ACCENT)
	for l in p_lines:
		label(v, l, 16, MUTED)

func _on_pressed() -> void:
	if status:
		status.text = "Starting a new game..."
	if status_el:
		status_el.text_content = "Starting a new game..."
	clicked.emit()

func build_html(p_root: Control) -> void:
	var css := """
	.menu { position: absolute; left: 780px; top: 180px; width: 360px; display: flex; flex-direction: column; gap: 14px; }
	h1 { margin: 0; font-size: 72px; line-height: 1.17; color: #ffb000; text-align: center; font-weight: normal; }
	.sub { font-size: 20px; color: #8a93a8; text-align: center; }
	.gap { height: 24px; }
	button { width: 360px; height: 56px; font-size: 22px; color: #e8ecf4; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; padding: 8px 16px; }
	button:hover { background: #3a4560; border-color: #ffb000; }
	button:active { background: #4a5578; }
	.status { text-align: center; color: #8a93a8; }
	.panel { position: absolute; top: 700px; width: 460px; height: 300px; padding: 12px; background: #1d2330; border: 1px solid #333c52; border-radius: 8px; display: flex; flex-direction: column; gap: 8px; }
	.panel h2 { margin: 0; font-size: 22px; font-weight: normal; color: #ffb000; }
	.panel p { margin: 0; color: #8a93a8; }
	.ver { position: absolute; left: 1700px; top: 1040px; font-size: 14px; color: #8a93a8; }
	"""
	var h := "<div class='menu'><h1>ASHFALL</h1><div class='sub'>A game of embers</div><div class='gap'></div>"
	for b in BUTTONS:
		h += "<button id='%s'>%s</button>" % [b.replace(" ", "_"), b]
	h += "<div class='status' id='status'></div></div>"
	h += "<div class='panel' style='left:60px'><h2>News</h2>"
	for l in NEWS:
		h += "<p>%s</p>" % l
	h += "</div><div class='panel' style='left:1400px'><h2>Patch notes</h2>"
	for l in NOTES:
		h += "<p>%s</p>" % l
	h += "</div><div class='ver'>v1.4.2 build 18734</div>"
	make_view(p_root, css, h)
	status_el = view.get_element_by_id("status")
	click_element = view.get_element_by_id("New_Game")
	click_element.add_event_listener("click", func(): _on_pressed())
