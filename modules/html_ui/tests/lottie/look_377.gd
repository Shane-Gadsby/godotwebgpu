# Look hand-off for the Lottie leftovers of task 377, one still: text layers (a font that has only a name, a font held in the file, a font
# in a dotLottie's f/ folder), merge paths (merge, add, subtract, intersect, exclude), a state machine's backgroundColor and SetTheme,
# and a pointer over a rotated <lottie> (it hovers the button where it is drawn).
#
#   xvfb-run -a godot --path modules/html_ui/tests/lottie --rendering-driver vulkan -s res://look_377.gd -- --still out.png
extends SceneTree

func _label(text: String, pos: Vector2, size: int = 13, color: Color = Color.BLACK) -> Label:
	var l := Label.new()
	l.text = text
	l.position = pos
	l.add_theme_font_size_override("font_size", size)
	l.add_theme_color_override("font_color", color)
	root.add_child(l)
	return l

func _panel(tex: Texture2D, pos: Vector2, size: Vector2) -> void:
	var white := ColorRect.new()
	white.color = Color.WHITE
	white.position = pos
	white.size = size
	root.add_child(white)
	var r := TextureRect.new()
	r.texture = tex
	r.position = pos
	r.size = size
	r.stretch_mode = TextureRect.STRETCH_SCALE
	r.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	root.add_child(r)

func _rect(cx: float, w: float) -> String:
	return '{"ty":"rc","d":1,"s":{"a":0,"k":[%s,50]},"p":{"a":0,"k":[%s,50]},"r":{"a":0,"k":0}}' % [w, cx]

func _merge_json(mode: int) -> String:
	var items := _rect(35, 50) + "," + _rect(65, 50) + ',{"ty":"mm","mm":%d}' % mode + ',{"ty":"fl","c":{"a":0,"k":[0.9,0.1,0.1,1]},"o":{"a":0,"k":100},"r":1},{"ty":"tr","p":{"a":0,"k":[0,0]},"a":{"a":0,"k":[0,0]},"s":{"a":0,"k":[100,100]},"r":{"a":0,"k":0},"o":{"a":0,"k":100}}'
	return '{"v":"5.7.0","fr":30,"ip":0,"op":30,"w":100,"h":100,"nm":"mm","ddd":0,"assets":[],"layers":[{"ddd":0,"ind":1,"ty":4,"nm":"l","sr":1,"ks":{"o":{"a":0,"k":100},"r":{"a":0,"k":0},"p":{"a":0,"k":[0,0,0]},"a":{"a":0,"k":[0,0,0]},"s":{"a":0,"k":[100,100,100]}},"ao":0,"shapes":[{"ty":"gr","it":[' + items + ']}],"ip":0,"op":30,"st":0,"bm":0}]}'

func _initialize() -> void:
	root.size = Vector2i(960, 540)
	var bg := ColorRect.new()
	bg.color = Color(0.92, 0.92, 0.95)
	bg.size = Vector2(960, 540)
	root.add_child(bg)

	# Text
	_label("Text layers", Vector2(10, 6), 15)
	var names := ["font only named (fallback DM Sans)", "font in the file (data URI)", "font in a dotLottie (f/boxes.ttf)"]
	var files := ["res://samples/text_named.json", "res://samples/text_embedded.json", "res://samples/font_file.lottie"]
	for i in 3:
		var t := LottieTexture.new()
		t.file = files[i]
		t.render_size = Vector2i(300, 120)
		_panel(t, Vector2(10 + i * 316, 30), Vector2(300, 120))
		_label(names[i], Vector2(10 + i * 316, 154))

	# Merge paths
	_label("Merge paths: A (left) and B (right) overlap; the nearest path to the merge item is B", Vector2(10, 182), 15)
	var modes := ["1 merge", "2 add", "3 subtract", "4 intersect", "5 exclude"]
	for m in 5:
		var t := LottieTexture.new()
		t.render_size = Vector2i(150, 150)
		t.load_from_buffer(_merge_json(m + 1).to_utf8_buffer())
		_panel(t, Vector2(10 + m * 188, 206), Vector2(150, 150))
		_label(modes[m], Vector2(10 + m * 188, 360))

	# State machine: backgroundColor and SetTheme
	_label("State machine: backgroundColor, SetTheme (a Color rule and a BezierPath rule)", Vector2(10, 388), 15)
	var steps := [["plain", ""], ["bg: backgroundColor yellow", "to_bg"], ["themed: bg + SetTheme red", "to_theme"], ["dynamic: SetTheme $theme (blue)", "to_dynamic"]]
	for i in 4:
		var t := LottieTexture.new()
		t.file = "res://samples/statemachine_extras.lottie"
		t.render_size = Vector2i(120, 120)
		t.state_machine = "extras"
		t.start_state_machine()
		if steps[i][1] != "":
			t.fire_state_machine_event(steps[i][1])
		t.advance(0.05)
		_panel(t, Vector2(10 + i * 150, 412), Vector2(120, 120))
		_label(steps[i][0], Vector2(10 + i * 150, 515), 11)

	# A rotated <lottie>
	var view = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2(630, 400)
	view.size = Vector2(320, 140)
	view.call("load_html_string", "<body style='margin:0;font:12px sans-serif'><lottie id=a src='res://samples/statemachine.lottie' state-machine=demo style='display:block;margin:20px 0 0 100px;width:100px;height:100px;background:#fff;transform:rotate(90deg)'></lottie><div style='position:absolute;left:4px;top:4px'>rotate(90deg): pointer on the drawn button</div></body>")
	view.call("update_now")
	var args := OS.get_cmdline_user_args()
	var still := args.find("--still")
	await create_timer(1.0).timeout
	var m := InputEventMouseMotion.new()
	# the 100px picture sits at (100,20) in the view, rotated about its centre (150,70): its button centre (30,30) is drawn at (170,50)
	m.position = Vector2(630, 400) + Vector2(170, 50)
	m.global_position = m.position
	root.push_input(m)
	await create_timer(0.3).timeout
	var el = view.call("get_element_by_id", "a")
	_label("mode input: %s" % el.call("state_machine_get_input", "mode"), Vector2(634, 520), 12, Color(0.55, 0.1, 0.1))
	await RenderingServer.frame_post_draw
	if still >= 0 and still + 1 < args.size():
		root.get_texture().get_image().save_png(args[still + 1])
		print("look: saved ", args[still + 1])
	quit()
