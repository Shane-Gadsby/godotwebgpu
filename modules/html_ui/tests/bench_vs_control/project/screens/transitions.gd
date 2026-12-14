extends "res://screens/base.gd"
# 60 cards that every 0.7 s move, shrink, fade and change colour over 0.6 s: CSS transitions in the HtmlView, one parallel
# Tween (position, scale, modulate and the colour: 4 tweeners per card) in the Control version. The fade is a group fade on
# both sides: CSS `opacity` composites the card (box, border and text) as one picture and then fades it, so each Control card is
# a CanvasGroup (at the card's centre, so that scaling it is scaling about the centre, as `transform` does) faded through its
# self_modulate. Its modulate would also be passed down to every node inside the group, fading each one before the group is
# faded again; fading each node with its own modulate draws the border, background and text blended one by one: a different
# picture, and cheaper.

const CARDS := 60
const COLS := 10
const PERIOD := 0.7
const DURATION := 0.6
const COLOR_A := Color("#2b3243")
const COLOR_B := Color("#a35bd6")

var cards: Array[CanvasGroup] = []
var styles: Array[StyleBoxFlat] = []
var e_cards: Array[HtmlElement] = []
var timer := 0.0
var state := false
var tween: Tween
var e_status: HtmlElement
var status: Label

func screen_name() -> String:
	return "transitions"

func _pos(p_i: int) -> Vector2:
	return Vector2(80 + (p_i % COLS) * 180, 80 + (p_i / COLS) * 150)

func build_control(p_root: Control) -> void:
	background(p_root)
	theme_ = make_theme()
	p_root.theme = theme_
	for i in CARDS:
		var sb := flat(COLOR_A, 10, BORDER, 1)
		var g := CanvasGroup.new()
		g.position = _pos(i) + Vector2(70, 55) # the card's centre: the group scales about it
		var c := Panel.new()
		c.add_theme_stylebox_override("panel", sb)
		c.position = Vector2(-70, -55)
		c.size = Vector2(140, 110)
		label(c, "Card %d" % i, 18, TEXT, Vector2(16, 40))
		g.add_child(c)
		p_root.add_child(g)
		cards.append(g)
		styles.append(sb)
	var btn := Button.new()
	btn.text = "Replay"
	btn.position = Vector2(80, 960)
	btn.size = Vector2(160, 48)
	btn.pressed.connect(func(): status.text = "Replayed"; clicked.emit())
	p_root.add_child(btn)
	click_control = btn
	status = label(p_root, "", 16, MUTED, Vector2(260, 972))

func build_html(p_root: Control) -> void:
	var css := """
	.card { position: absolute; width: 140px; height: 110px; background: #2b3243; border: 1px solid #333c52; border-radius: 10px; padding: 40px 16px; font-size: 18px;
		transition: transform 0.6s ease-in-out, opacity 0.6s ease-in-out, background-color 0.6s ease-in-out; }
	.card.on { transform: translateY(60px) scale(0.8); opacity: 0.4; background: #a35bd6; }
	#replay { position: absolute; left: 80px; top: 960px; width: 160px; height: 48px; color: #e8ecf4; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; }
	#replay:hover { background: #3a4560; border-color: #ffb000; }
	#status { position: absolute; left: 260px; top: 972px; color: #8a93a8; }
	"""
	var h := ""
	for i in CARDS:
		var p := _pos(i)
		h += "<div class='card' id='k%d' style='left:%dpx;top:%dpx'>Card %d</div>" % [i, p.x, p.y, i]
	h += "<button id='replay'>Replay</button><div id='status'></div>"
	make_view(p_root, css, h)
	for i in CARDS:
		e_cards.append(view.get_element_by_id("k%d" % i))
	e_status = view.get_element_by_id("status")
	click_element = view.get_element_by_id("replay")
	click_element.add_event_listener("click", func(): e_status.text_content = "Replayed"; clicked.emit())

func step(p_impl: String, _frame: int, p_delta: float) -> void:
	timer += p_delta
	if timer < PERIOD:
		return
	timer = 0.0
	state = not state
	if p_impl == "html":
		for c in e_cards:
			if state:
				c.add_class("on")
			else:
				c.remove_class("on")
		return
	if tween:
		tween.kill()
	tween = holder.create_tween().set_parallel(true)
	for i in CARDS:
		var c := cards[i]
		var to_pos := _pos(i) + Vector2(70, 55) + (Vector2(0, 60) if state else Vector2.ZERO)
		tween.tween_property(c, "position", to_pos, DURATION).set_trans(Tween.TRANS_SINE).set_ease(Tween.EASE_IN_OUT)
		tween.tween_property(c, "scale", Vector2(0.8, 0.8) if state else Vector2.ONE, DURATION).set_trans(Tween.TRANS_SINE).set_ease(Tween.EASE_IN_OUT)
		tween.tween_property(c, "self_modulate:a", 0.4 if state else 1.0, DURATION).set_trans(Tween.TRANS_SINE).set_ease(Tween.EASE_IN_OUT)
		tween.tween_property(styles[i], "bg_color", COLOR_B if state else COLOR_A, DURATION).set_trans(Tween.TRANS_SINE).set_ease(Tween.EASE_IN_OUT)
