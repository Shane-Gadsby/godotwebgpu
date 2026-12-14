extends "res://screens/base.gd"
# A settings form: three columns of sliders, check boxes, drop-downs, text fields and key binding buttons (about 45 widgets)
# and Apply/Reset buttons. Each frame three sliders move and one check box flips every 10 frames.

const RES := ["1280x720", "1600x900", "1920x1080", "2560x1440", "3840x2160"]
const LANG := ["English", "Francais", "Deutsch", "Espanol", "Japanese"]
const SLIDERS := ["Master volume", "Music volume", "Effects volume", "Voice volume", "Field of view", "Brightness", "Contrast", "Mouse sensitivity", "Render scale"]
const CHECKS := ["Fullscreen", "VSync", "Motion blur", "Subtitles", "Invert Y axis", "Show hints", "Screen shake", "Auto save"]
const KEYS := ["Move forward", "Move back", "Strafe left", "Strafe right", "Jump", "Crouch", "Reload", "Use", "Inventory", "Map"]
const KEYNAMES := ["W", "S", "A", "D", "Space", "Ctrl", "R", "E", "Tab", "M"]

var sliders: Array[HSlider] = []
var checks: Array[CheckBox] = []
var apply_status: Label
var e_sliders: Array[HtmlElement] = []
var e_checks: Array[HtmlElement] = []
var e_status: HtmlElement

func screen_name() -> String:
	return "settings"

func _section(p_root: Control, p_x: float, p_title: String) -> GridContainer:
	var p := PanelContainer.new()
	p.position = Vector2(p_x, 40)
	p.custom_minimum_size = Vector2(580, 0)
	p_root.add_child(p)
	var v := VBoxContainer.new()
	v.add_theme_constant_override("separation", 12)
	p.add_child(v)
	label(v, p_title, 24, ACCENT)
	var g := GridContainer.new()
	g.columns = 2
	g.add_theme_constant_override("h_separation", 16)
	g.add_theme_constant_override("v_separation", 12)
	v.add_child(g)
	return g

func build_control(p_root: Control) -> void:
	background(p_root)
	theme_ = make_theme()
	p_root.theme = theme_
	var g := _section(p_root, 40, "Video and audio")
	var l := label(g, "Resolution", 16, TEXT, Vector2.ZERO, Vector2(200, 0))
	var ob := OptionButton.new()
	for r in RES:
		ob.add_item(r)
	ob.select(2)
	ob.custom_minimum_size = Vector2(300, 36)
	g.add_child(ob)
	for s in SLIDERS:
		label(g, s, 16, TEXT, Vector2.ZERO, Vector2(200, 0))
		var sl := HSlider.new()
		sl.custom_minimum_size = Vector2(300, 24)
		sl.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		sl.value = 50
		g.add_child(sl)
		sliders.append(sl)
	g = _section(p_root, 670, "Gameplay")
	for c in CHECKS:
		label(g, c, 16, TEXT, Vector2.ZERO, Vector2(200, 0))
		var cb := CheckBox.new()
		g.add_child(cb)
		checks.append(cb)
	label(g, "Language", 16, TEXT, Vector2.ZERO, Vector2(200, 0))
	var lo := OptionButton.new()
	for x in LANG:
		lo.add_item(x)
	lo.custom_minimum_size = Vector2(300, 36)
	g.add_child(lo)
	label(g, "Player name", 16, TEXT, Vector2.ZERO, Vector2(200, 0))
	var le := LineEdit.new()
	le.text = "Ember"
	le.custom_minimum_size = Vector2(300, 36)
	g.add_child(le)
	label(g, "Server", 16, TEXT, Vector2.ZERO, Vector2(200, 0))
	var le2 := LineEdit.new()
	le2.text = "eu-west.example.org"
	le2.custom_minimum_size = Vector2(300, 36)
	g.add_child(le2)
	g = _section(p_root, 1300, "Controls")
	for k in KEYS.size():
		label(g, KEYS[k], 16, TEXT, Vector2.ZERO, Vector2(200, 0))
		var b := Button.new()
		b.text = KEYNAMES[k]
		b.custom_minimum_size = Vector2(120, 36)
		g.add_child(b)
	var apply := Button.new()
	apply.text = "Apply"
	apply.position = Vector2(1500, 900)
	apply.size = Vector2(160, 48)
	apply.pressed.connect(func(): apply_status.text = "Applied"; clicked.emit())
	p_root.add_child(apply)
	click_control = apply
	var reset := Button.new()
	reset.text = "Reset"
	reset.position = Vector2(1690, 900)
	reset.size = Vector2(160, 48)
	p_root.add_child(reset)
	apply_status = label(p_root, "", 16, MUTED, Vector2(1300, 910))

func build_html(p_root: Control) -> void:
	var css := """
	.sec { position: absolute; top: 40px; width: 580px; padding: 12px; background: #1d2330; border: 1px solid #333c52; border-radius: 8px; }
	.sec h2 { margin: 0 0 12px 0; font-size: 24px; font-weight: normal; color: #ffb000; }
	.g { display: grid; grid-template-columns: 200px 300px; column-gap: 16px; row-gap: 12px; align-items: center; }
	input[type=range] { width: 300px; height: 24px; accent-color: #ffb000; }
	input[type=text] { width: 300px; height: 36px; color: #e8ecf4; background: #151a24; border: 1px solid #333c52; border-radius: 4px; padding: 4px 8px; }
	select { width: 300px; height: 36px; color: #e8ecf4; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; padding: 6px 12px; }
	button { color: #e8ecf4; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; padding: 8px 16px; }
	button:hover { background: #3a4560; border-color: #ffb000; }
	.key { width: 120px; height: 36px; }
	.big { position: absolute; top: 900px; width: 160px; height: 48px; }
	#status { position: absolute; left: 1300px; top: 910px; color: #8a93a8; }
	"""
	var h := "<div class='sec' style='left:40px'><h2>Video and audio</h2><div class='g'><span>Resolution</span><select>"
	for r in RES:
		h += "<option%s>%s</option>" % [" selected" if r == "1920x1080" else "", r]
	h += "</select>"
	for k in SLIDERS.size():
		h += "<span>%s</span><input type='range' min='0' max='100' value='50' id='sl%d'>" % [SLIDERS[k], k]
	h += "</div></div><div class='sec' style='left:670px'><h2>Gameplay</h2><div class='g'>"
	for k in CHECKS.size():
		h += "<span>%s</span><input type='checkbox' id='ck%d'>" % [CHECKS[k], k]
	h += "<span>Language</span><select>"
	for x in LANG:
		h += "<option>%s</option>" % x
	h += "</select><span>Player name</span><input type='text' value='Ember'><span>Server</span><input type='text' value='eu-west.example.org'></div></div>"
	h += "<div class='sec' style='left:1300px'><h2>Controls</h2><div class='g'>"
	for k in KEYS.size():
		h += "<span>%s</span><button class='key'>%s</button>" % [KEYS[k], KEYNAMES[k]]
	h += "</div></div><button class='big' style='left:1500px' id='apply'>Apply</button><button class='big' style='left:1690px'>Reset</button><div id='status'></div>"
	make_view(p_root, css, h)
	for k in SLIDERS.size():
		e_sliders.append(view.get_element_by_id("sl%d" % k))
	for k in CHECKS.size():
		e_checks.append(view.get_element_by_id("ck%d" % k))
	e_status = view.get_element_by_id("status")
	click_element = view.get_element_by_id("apply")
	click_element.add_event_listener("click", func(): e_status.text_content = "Applied"; clicked.emit())

func step(p_impl: String, p_frame: int, _delta: float) -> void:
	for k in 3:
		var v := 50.0 + 50.0 * sin(p_frame * 0.05 + k)
		if p_impl == "control":
			sliders[k].value = v
		else:
			e_sliders[k].value = str(int(v))
	if p_frame % 10 == 0:
		var on := (p_frame / 10) % 2 == 0
		if p_impl == "control":
			checks[(p_frame / 10) % checks.size()].button_pressed = on
		else:
			e_checks[(p_frame / 10) % e_checks.size()].checked = on
