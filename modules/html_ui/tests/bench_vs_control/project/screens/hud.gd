extends "res://screens/base.gd"
# An in-game HUD whose values change every frame: three bars with text, score, timer, ammo, fps, a compass, eight status
# effect counters, a quest tracker and a chat log (about 15 values rewritten per frame), a minimap, a crosshair.

const QUESTS := ["Find the beacon", "Light 5 braziers", "Escort the caravan", "Collect 20 embers"]
const CHAT := ["Mira: over here", "Tomas: covering the left", "Ash: reload!", "Mira: nice shot", "Tomas: they are flanking", "Ash: moving up"]

var hp_fill: Panel
var mana_fill: Panel
var stam_fill: Panel
var hp_txt: Label
var mana_txt: Label
var score_l: Label
var timer_l: Label
var ammo_l: Label
var fps_l: Label
var status_l: Array[Label] = []
var quest_l: Array[Label] = []
var chat_l: Array[Label] = []
var btn_status: Label

var e_hp: HtmlElement
var e_mana: HtmlElement
var e_stam: HtmlElement
var e_hp_txt: HtmlElement
var e_mana_txt: HtmlElement
var e_score: HtmlElement
var e_timer: HtmlElement
var e_ammo: HtmlElement
var e_fps: HtmlElement
var e_status: Array[HtmlElement] = []
var e_quest: Array[HtmlElement] = []
var e_chat: Array[HtmlElement] = []
var e_btn_status: HtmlElement

func screen_name() -> String:
	return "hud"

func _values(p_frame: int) -> Dictionary:
	var t := p_frame * 0.016
	return {
		"hp": 50 + int(50 * sin(t * 0.7)),
		"mana": 50 + int(50 * sin(t * 1.1 + 1.0)),
		"stam": 50 + int(50 * sin(t * 1.7 + 2.0)),
		"score": "SCORE %06d" % (p_frame * 37),
		"timer": "TIME %02d:%04.1f" % [int(t) / 60, fmod(t, 60.0)],
		"ammo": "%d / %d" % [30 - p_frame % 31, 120 - p_frame / 31 % 120],
		"fps": "FPS %d  PING %dms" % [140 + p_frame % 9, 20 + p_frame % 7],
	}

func build_control(p_root: Control) -> void:
	background(p_root)
	theme_ = make_theme()
	p_root.theme = theme_
	var bar_bg := flat(Color("#151a24"), 4, BORDER, 1)
	panel(p_root, Vector2(40, 32), Vector2(420, 28), bar_bg)
	hp_fill = panel(p_root, Vector2(41, 33), Vector2(418, 26), flat(HP, 3))
	hp_txt = label(p_root, "HP 100", 16, TEXT, Vector2(52, 34))
	panel(p_root, Vector2(40, 68), Vector2(420, 20), bar_bg)
	mana_fill = panel(p_root, Vector2(41, 69), Vector2(418, 18), flat(MANA, 3))
	mana_txt = label(p_root, "MP 100", 12, TEXT, Vector2(52, 68))
	panel(p_root, Vector2(40, 94), Vector2(420, 12), bar_bg)
	stam_fill = panel(p_root, Vector2(41, 95), Vector2(418, 10), flat(Color("#3aa05a"), 3))
	score_l = label(p_root, "SCORE 000000", 28, ACCENT, Vector2(1500, 32), Vector2(380, 40), HORIZONTAL_ALIGNMENT_RIGHT)
	timer_l = label(p_root, "TIME 00:00.0", 20, TEXT, Vector2(1500, 76), Vector2(380, 30), HORIZONTAL_ALIGNMENT_RIGHT)
	ammo_l = label(p_root, "30 / 120", 44, TEXT, Vector2(1560, 960), Vector2(320, 60), HORIZONTAL_ALIGNMENT_RIGHT)
	fps_l = label(p_root, "FPS 144  PING 23ms", 14, MUTED, Vector2(40, 1030), Vector2(300, 24))
	label(p_root, "N   NE   E   SE   S", 20, TEXT, Vector2(760, 24), Vector2(400, 30), HORIZONTAL_ALIGNMENT_CENTER)
	panel(p_root, Vector2(1620, 130), Vector2(240, 240), flat(Color("#101520"), 120, ACCENT, 2))
	for k in 3:
		rect(p_root, Vector2(1700 + k * 30, 220 + k * 20), Vector2(8, 8), HP if k == 0 else TEXT)
	for k in 8:
		var icon := panel(p_root, Vector2(40 + k * 44, 120), Vector2(36, 36), flat(SLOT, 6, BORDER, 1))
		status_l.append(label(icon, str(k * 3 + 1), 14, TEXT, Vector2(8, 6)))
	var q := panel(p_root, Vector2(40, 420), Vector2(420, 200), flat(PANEL, 8, BORDER, 1))
	label(q, "QUESTS", 20, ACCENT, Vector2(12, 8))
	for k in QUESTS.size():
		quest_l.append(label(q, "%s  0/10" % QUESTS[k], 16, TEXT, Vector2(12, 44 + k * 30)))
	var c := panel(p_root, Vector2(40, 760), Vector2(520, 200), flat(Color(0.08, 0.1, 0.14, 0.8), 6))
	for k in CHAT.size():
		chat_l.append(label(c, CHAT[k], 14, MUTED, Vector2(10, 8 + k * 28)))
	for r in [Rect2(950, 530, 8, 2), Rect2(962, 530, 8, 2), Rect2(960, 520, 2, 8), Rect2(960, 532, 2, 8)]:
		rect(p_root, r.position, r.size, TEXT)
	var btn := Button.new()
	btn.text = "Use potion"
	btn.position = Vector2(1560, 880)
	btn.custom_minimum_size = Vector2(200, 44)
	btn.size = Vector2(200, 44)
	btn.pressed.connect(func(): btn_status.text = "Potion used"; clicked.emit())
	p_root.add_child(btn)
	click_control = btn
	btn_status = label(p_root, "", 16, MUTED, Vector2(1780, 890))

func build_html(p_root: Control) -> void:
	var css := """
	.a { position: absolute; }
	.bar { position: absolute; left: 40px; background: #151a24; border: 1px solid #333c52; border-radius: 4px; width: 420px; }
	.fill { height: 100%; border-radius: 3px; white-space: nowrap; overflow: hidden; padding-left: 11px; }
	.score { right: 40px; width: 380px; text-align: right; font-size: 28px; color: #ffb000; height: 40px; top: 32px; }
	.timer { right: 40px; width: 380px; text-align: right; font-size: 20px; top: 76px; }
	.ammo { right: 40px; width: 320px; text-align: right; font-size: 44px; top: 960px; }
	.fps { left: 40px; top: 1030px; font-size: 14px; color: #8a93a8; }
	.compass { left: 760px; top: 24px; width: 400px; text-align: center; font-size: 20px; }
	.mini { left: 1620px; top: 130px; width: 240px; height: 240px; background: #101520; border: 2px solid #ffb000; border-radius: 120px; }
	.dot { position: absolute; width: 8px; height: 8px; background: #e8ecf4; }
	.st { top: 120px; width: 36px; height: 36px; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; font-size: 14px; padding: 6px 0 0 8px; }
	.quests { left: 40px; top: 420px; width: 420px; height: 200px; background: #1d2330; border: 1px solid #333c52; border-radius: 8px; padding: 8px 12px; }
	.quests h3 { margin: 0 0 12px 0; font-size: 20px; font-weight: normal; color: #ffb000; }
	.quests p { margin: 0 0 6px 0; height: 24px; }
	.chat { left: 40px; top: 760px; width: 520px; height: 200px; background: rgba(20,26,36,0.8); border-radius: 6px; padding: 8px 10px; }
	.chat p { margin: 0 0 4px 0; font-size: 14px; color: #8a93a8; height: 24px; }
	.ch { background: #e8ecf4; }
	.btn { left: 1560px; top: 880px; width: 200px; height: 44px; font-size: 16px; color: #e8ecf4; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; }
	.btn:hover { background: #3a4560; border-color: #ffb000; }
	.bs { left: 1780px; top: 890px; color: #8a93a8; }
	"""
	var h := "<div class='bar' style='top:32px;height:28px'><div class='fill' id='hp' style='background:#d03a3a;width:100%'><span id='hptxt'>HP 100</span></div></div>"
	h += "<div class='bar' style='top:68px;height:20px'><div class='fill' id='mana' style='background:#3a6fd0;width:100%;font-size:12px'><span id='mptxt'>MP 100</span></div></div>"
	h += "<div class='bar' style='top:94px;height:12px'><div class='fill' id='stam' style='background:#3aa05a;width:100%'></div></div>"
	h += "<div class='a score' id='score'>SCORE 000000</div><div class='a timer' id='timer'>TIME 00:00.0</div><div class='a ammo' id='ammo'>30 / 120</div>"
	h += "<div class='a fps' id='fps'>FPS 144  PING 23ms</div><div class='a compass'>N   NE   E   SE   S</div>"
	h += "<div class='a mini'></div><div class='dot' style='left:1700px;top:220px;background:#d03a3a'></div><div class='dot' style='left:1730px;top:240px'></div><div class='dot' style='left:1760px;top:260px'></div>"
	for k in 8:
		h += "<div class='a st' style='left:%dpx' id='st%d'>%d</div>" % [40 + k * 44, k, k * 3 + 1]
	h += "<div class='a quests'><h3>QUESTS</h3>"
	for k in QUESTS.size():
		h += "<p id='q%d'>%s  0/10</p>" % [k, QUESTS[k]]
	h += "</div><div class='a chat'>"
	for k in CHAT.size():
		h += "<p id='c%d'>%s</p>" % [k, CHAT[k]]
	h += "</div>"
	h += "<div class='a ch' style='left:950px;top:530px;width:8px;height:2px'></div><div class='a ch' style='left:962px;top:530px;width:8px;height:2px'></div>"
	h += "<div class='a ch' style='left:960px;top:520px;width:2px;height:8px'></div><div class='a ch' style='left:960px;top:532px;width:2px;height:8px'></div>"
	h += "<button class='a btn' id='potion'>Use potion</button><div class='a bs' id='bs'></div>"
	make_view(p_root, css, h)
	e_hp = view.get_element_by_id("hp")
	e_mana = view.get_element_by_id("mana")
	e_stam = view.get_element_by_id("stam")
	e_hp_txt = view.get_element_by_id("hptxt")
	e_mana_txt = view.get_element_by_id("mptxt")
	e_score = view.get_element_by_id("score")
	e_timer = view.get_element_by_id("timer")
	e_ammo = view.get_element_by_id("ammo")
	e_fps = view.get_element_by_id("fps")
	for k in 8:
		e_status.append(view.get_element_by_id("st%d" % k))
	for k in QUESTS.size():
		e_quest.append(view.get_element_by_id("q%d" % k))
	for k in CHAT.size():
		e_chat.append(view.get_element_by_id("c%d" % k))
	e_btn_status = view.get_element_by_id("bs")
	click_element = view.get_element_by_id("potion")
	click_element.add_event_listener("click", func(): e_btn_status.text_content = "Potion used"; clicked.emit())

func step(p_impl: String, p_frame: int, _delta: float) -> void:
	var v := _values(p_frame)
	if p_impl == "control":
		hp_fill.size.x = 418.0 * v.hp / 100.0
		mana_fill.size.x = 418.0 * v.mana / 100.0
		stam_fill.size.x = 418.0 * v.stam / 100.0
		hp_txt.text = "HP %d" % v.hp
		mana_txt.text = "MP %d" % v.mana
		score_l.text = v.score
		timer_l.text = v.timer
		ammo_l.text = v.ammo
		fps_l.text = v.fps
		status_l[p_frame % 8].text = str(p_frame % 97)
		quest_l[p_frame % 4].text = "%s  %d/10" % [QUESTS[p_frame % 4], p_frame % 11]
		chat_l[p_frame % 6].text = "%s %d" % [CHAT[p_frame % 6], p_frame % 100]
		return
	e_hp.set_style("width", "%d%%" % v.hp)
	e_mana.set_style("width", "%d%%" % v.mana)
	e_stam.set_style("width", "%d%%" % v.stam)
	e_hp_txt.text_content = "HP %d" % v.hp
	e_mana_txt.text_content = "MP %d" % v.mana
	e_score.text_content = v.score
	e_timer.text_content = v.timer
	e_ammo.text_content = v.ammo
	e_fps.text_content = v.fps
	e_status[p_frame % 8].text_content = str(p_frame % 97)
	e_quest[p_frame % 4].text_content = "%s  %d/10" % [QUESTS[p_frame % 4], p_frame % 11]
	e_chat[p_frame % 6].text_content = "%s %d" % [CHAT[p_frame % 6], p_frame % 100]
