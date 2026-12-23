extends "res://screens/base.gd"
# A dialogue box on a busy HUD (task 627): the page features the other screens leave out. A line of dialogue types itself out at
# 40 letters a second and is replaced every four seconds (HtmlView: -godot-typewriter, the text swapped for the next line; Control: a
# Label's visible_characters stepped by the script), a numbered list of choices (HtmlView: CSS counters; Control: the numbers written
# into the text), an input prompt (HtmlView: <godot-input action="ui_accept">; Control: a Label with the key's name), and a glow behind
# the speaker that blends (HtmlView: mix-blend-mode: screen; Control: a CanvasItemMaterial in additive mode). Under them 300 static
# chips, so the page has the size a HUD has: a cost that follows the page (a whole-page repaint for the typewriter or the blend) shows.

const COLS := 20
const ROWS := 15
const CHIP := Vector2(88, 40)
const PITCH := Vector2(92, 48)
const ORIGIN := Vector2(40, 40)
const LINE_FRAMES := 240
const LETTERS_PER_SECOND := 40.0
const LINES := [
	"The beacon went dark three nights ago, and nobody in the valley has dared to climb the ridge since.",
	"You can take the road through the pass, but the toll keeper does not like strangers after dusk.",
	"I kept this key for years without knowing what it opened. Now I think I do, and I wish I did not.",
	"There is a boat at the old pier. It leaves before the tide turns, with you on it or without you.",
]
const CHOICES := ["Tell me about the beacon", "Where does the road go?", "What does the key open?", "I will take the boat"]

var line_l: Label
var e_line: HtmlElement
var shown := -1

func screen_name() -> String:
	return "dialogue"

func build_control(p_root: Control) -> void:
	background(p_root)
	theme_ = make_theme()
	p_root.theme = theme_
	var chip := flat(SLOT, 6, BORDER, 1)
	for i in COLS * ROWS:
		var c := Panel.new()
		c.position = ORIGIN + Vector2((i % COLS) * PITCH.x, (i / COLS) * PITCH.y)
		c.size = CHIP
		c.add_theme_stylebox_override("panel", chip)
		c.mouse_filter = Control.MOUSE_FILTER_IGNORE
		label(c, "A%d" % i, 16, TEXT, Vector2(12, 8)).mouse_filter = Control.MOUSE_FILTER_IGNORE
		p_root.add_child(c)
	panel(p_root, Vector2(260, 800), Vector2(1400, 240), flat(Color(0.1, 0.13, 0.19, 0.92), 8, ACCENT, 2))
	var glow := ColorRect.new()
	glow.color = Color(0.4, 0.25, 0.05)
	glow.position = Vector2(280, 780)
	glow.size = Vector2(160, 90)
	var mat := CanvasItemMaterial.new()
	mat.blend_mode = CanvasItemMaterial.BLEND_MODE_ADD
	glow.material = mat
	p_root.add_child(glow)
	label(p_root, "Warden Ilse", 22, ACCENT, Vector2(300, 810))
	line_l = label(p_root, LINES[0], 20, TEXT, Vector2(300, 850), Vector2(1020, 80))
	line_l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	line_l.custom_minimum_size = Vector2(1020, 80)
	line_l.visible_characters = 0
	for k in CHOICES.size():
		label(p_root, "%d. %s" % [k + 1, CHOICES[k]], 18, MUTED, Vector2(300, 940 + k * 24))
	label(p_root, "[Enter] Continue", 16, ACCENT, Vector2(1440, 1000))

func build_html(p_root: Control) -> void:
	var css := """
	.chip { position: absolute; width: 88px; height: 40px; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; padding: 8px 12px; font-size: 16px; }
	#box { position: absolute; left: 260px; top: 800px; width: 1400px; height: 240px; background: rgba(26,33,48,0.92); border: 2px solid #ffb000; border-radius: 8px; }
	#glow { position: absolute; left: 280px; top: 780px; width: 160px; height: 90px; background: #664008; mix-blend-mode: screen; }
	#who { position: absolute; left: 300px; top: 810px; font-size: 22px; color: #ffb000; }
	#line { position: absolute; left: 300px; top: 850px; width: 1020px; height: 80px; font-size: 20px; margin: 0; -godot-typewriter: 25ms; }
	#choices { position: absolute; left: 300px; top: 940px; margin: 0; padding: 0; list-style: none; counter-reset: n; font-size: 18px; color: #8a93a8; }
	#choices li { height: 24px; counter-increment: n; }
	#choices li::before { content: counter(n) '. '; }
	#prompt { position: absolute; left: 1440px; top: 1000px; font-size: 16px; color: #ffb000; }
	"""
	var h := ""
	for i in COLS * ROWS:
		h += "<div class='chip' style='left:%dpx;top:%dpx'>A%d</div>" % [ORIGIN.x + (i % COLS) * PITCH.x, ORIGIN.y + (i / COLS) * PITCH.y, i]
	h += "<div id='box'></div><div id='glow'></div><div id='who'>Warden Ilse</div><p id='line'>%s</p><ul id='choices'>" % LINES[0]
	for k in CHOICES.size():
		h += "<li>%s</li>" % CHOICES[k]
	h += "</ul><div id='prompt'><godot-input action='ui_accept'></godot-input> Continue</div>"
	make_view(p_root, css, h)
	e_line = view.get_element_by_id("line")
	click_element = view.get_element_by_id("prompt")
	click_element.add_event_listener("click", func(): clicked.emit())

func is_static() -> bool:
	return false

func step(p_impl: String, p_frame: int, _delta: float) -> void:
	var which := (p_frame / LINE_FRAMES) % LINES.size()
	var at := p_frame % LINE_FRAMES
	if p_impl == "control":
		if which != shown:
			line_l.text = LINES[which]
			shown = which
		line_l.visible_characters = int(at * 0.016 * LETTERS_PER_SECOND)
		return
	if at == 0 and which != shown:
		e_line.text_content = LINES[which] # a new text starts the typewriter again
		shown = which
