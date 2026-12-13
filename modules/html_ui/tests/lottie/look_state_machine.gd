# Look hand-off for dotLottie state machines (task 375): the same machine ("demo" of samples/statemachine.lottie) played by a <lottie
# state-machine=demo> element in an HtmlView (left) and by a LottieTexture on a TextureRect (right), driven by the same script:
# a hover, a click (start -> active and back), three presses (count 3 -> counted, a final state, which stops the machine), a restart,
# a fired Event (a tweened transition: the colour blends), a String input (back to start).
# The button is blue while marker a plays, turns orange through b and green through c, so the colour shows the state.
#
#   xvfb-run -a godot --path modules/html_ui/tests/lottie --rendering-driver vulkan --fixed-fps 30 --write-movie out.avi --quit-after 450 -s res://look_state_machine.gd
#   xvfb-run -a godot --path modules/html_ui/tests/lottie --rendering-driver vulkan -s res://look_state_machine.gd -- --still out.png
#
# With --write-movie the clip is the engine's own clock at 30 frames a second (a tour of 15 s).
extends SceneTree

const SRC := "res://samples/statemachine.lottie"

var view: Control
var element: RefCounted
var tex: LottieTexture
var html_log: PackedStringArray = []
var tex_log: PackedStringArray = []
var caption: Label
var html_state: Label
var tex_state: Label
var html_events: Label
var tex_events: Label

func _label(text: String, pos: Vector2, size: int = 14, color: Color = Color.BLACK) -> Label:
	var l := Label.new()
	l.text = text
	l.position = pos
	l.add_theme_font_size_override("font_size", size)
	l.add_theme_color_override("font_color", color)
	root.add_child(l)
	return l

func _motion(pos: Vector2) -> InputEventMouseMotion:
	var m := InputEventMouseMotion.new()
	m.position = pos
	m.global_position = pos
	return m

func _button(pos: Vector2, pressed: bool) -> InputEventMouseButton:
	var b := InputEventMouseButton.new()
	b.position = pos
	b.global_position = pos
	b.button_index = MOUSE_BUTTON_LEFT
	b.pressed = pressed
	if pressed:
		b.button_mask = MOUSE_BUTTON_MASK_LEFT
	return b

# The page's picture is 100x100 drawn at 3x from (90, 60): the button is (120, 90) to (240, 210) there; the texture is 300x300 at (540, 60).
const HTML_BUTTON := Vector2(180, 150)
const HTML_AWAY := Vector2(330, 330)
const TEX_BUTTON := Vector2(90, 90)
const TEX_AWAY := Vector2(240, 240)

func _both(kind: String) -> void:
	match kind:
		"hover":
			root.push_input(_motion(HTML_BUTTON))
			tex.post_pointer_event("move", TEX_BUTTON)
		"leave":
			root.push_input(_motion(HTML_AWAY))
			tex.post_pointer_event("move", TEX_AWAY)
		"press":
			root.push_input(_button(HTML_BUTTON, true))
			tex.post_pointer_event("down", TEX_BUTTON)
		"release":
			root.push_input(_button(HTML_BUTTON, false))
			tex.post_pointer_event("up", TEX_BUTTON)
			tex.post_pointer_event("click", TEX_BUTTON)

func _show_logs() -> void:
	html_events.text = "\n".join(html_log.slice(maxi(0, html_log.size() - 5)))
	tex_events.text = "\n".join(tex_log.slice(maxi(0, tex_log.size() - 5)))

func _on_html_event(e) -> void:
	var t: String = e.type.trim_prefix("statemachine")
	match t:
		"transition": html_log.append("transition %s > %s" % [e.old_state, e.new_state])
		"stateenter": html_log.append("enter %s" % e.new_state)
		"stateexit": html_log.append("exit %s" % e.old_state)
		"input": html_log.append("%s: %s > %s" % [e.input_name, e.old_value, e.new_value])
		"fired": html_log.append("fired %s" % e.input_name)
		"custom": html_log.append("custom %s" % e.message)
		_: html_log.append(t)
	_show_logs()

func _process_frame_labels() -> void:
	html_state.text = "state: %s (%s)   count %s   mode %s" % [element.call("get_state_machine_state"), element.call("get_state_machine_status"), element.call("state_machine_get_input", "count"), element.call("state_machine_get_input", "mode")]
	tex_state.text = "state: %s (%s)   count %s   mode %s" % [tex.get_state_machine_state(), tex.get_state_machine_status(), tex.get_state_machine_input("count"), tex.get_state_machine_input("mode")]

func _initialize() -> void:
	root.size = Vector2i(960, 540)
	var bg := ColorRect.new()
	bg.color = Color(0.94, 0.94, 0.96)
	bg.size = Vector2(960, 540)
	root.add_child(bg)

	view = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(480, 540)
	view.call("load_html_string", "<body style='margin:0;font:15px sans-serif;color:#000'><div style='height:30px;padding:6px 14px;font-weight:bold'>&lt;lottie state-machine=demo&gt;</div>"
		+ "<lottie id=a src='%s' state-machine=demo style='display:block;margin:24px 0 0 90px;width:300px;height:300px;background:#fff;border-radius:8px'></lottie></body>" % SRC)
	view.call("update_now")
	element = view.call("get_element_by_id", "a")
	for type in ["statemachinestart", "statemachinestop", "statemachinetransition", "statemachinestateenter", "statemachinestateexit", "statemachineinput", "statemachinefired", "statemachinecustom"]:
		element.call("add_event_listener", type, Callable(self, "_on_html_event"))

	tex = LottieTexture.new()
	tex.file = SRC
	tex.render_size = Vector2i(300, 300)
	tex.state_machine = "demo"
	var rect := TextureRect.new()
	rect.texture = tex
	rect.position = Vector2(540, 60)
	rect.size = Vector2(300, 300)
	root.add_child(rect)
	var white := ColorRect.new()
	white.color = Color.WHITE
	white.position = Vector2(540, 60)
	white.size = Vector2(300, 300)
	root.add_child(white)
	root.move_child(white, rect.get_index())
	_label("LottieTexture, state_machine = \"demo\"", Vector2(510, 20), 15)
	tex.state_changed.connect(func(a, b): tex_log.append("transition %s > %s" % [a, b]); _show_logs())
	tex.state_entered.connect(func(s): tex_log.append("enter %s" % s); _show_logs())
	tex.state_exited.connect(func(s): tex_log.append("exit %s" % s); _show_logs())
	tex.input_changed.connect(func(n, o, v): tex_log.append("%s: %s > %s" % [n, o, v]); _show_logs())
	tex.input_fired.connect(func(n): tex_log.append("fired %s" % n); _show_logs())
	tex.state_machine_started.connect(func(): tex_log.append("start"); _show_logs())
	tex.state_machine_stopped.connect(func(): tex_log.append("stop"); _show_logs())
	tex.custom_event.connect(func(m): tex_log.append("custom %s" % m); _show_logs())

	html_state = _label("", Vector2(14, 410), 13)
	tex_state = _label("", Vector2(510, 372), 13)
	html_events = _label("", Vector2(14, 436), 12, Color(0.2, 0.2, 0.35))
	tex_events = _label("", Vector2(510, 398), 12, Color(0.2, 0.2, 0.35))
	caption = _label("", Vector2(14, 512), 15, Color(0.55, 0.1, 0.1))

	var args := OS.get_cmdline_user_args()
	var still := args.find("--still")
	if still >= 0 and still + 1 < args.size():
		await create_timer(1.0).timeout
		_both("hover")
		await create_timer(0.3).timeout
		_process_frame_labels()
		await RenderingServer.frame_post_draw
		root.get_texture().get_image().save_png(args[still + 1])
		print("look: saved ", args[still + 1])
		quit()
		return

	# The tour, on the engine's own clock (so --fixed-fps gives the same clip every time).
	var steps := [
		[0.8, "Both machines started: state start plays marker a (blue), looping.", ""],
		[2.0, "The pointer moves onto the button layer: the PointerEnter interaction sets mode = hover.", "hover"],
		[3.2, "A press and a release on the button: Click toggles `on`, start -> active (marker b, orange) and OnComplete turns it off again.", "press"],
		[3.35, "", "release"],
		[5.0, "Away from the button: PointerExit sets mode = idle.", "leave"],
		[6.0, "Three presses on the button: PointerDown counts, count >= 3 sends start to `counted` (marker c, green), a final state.", "hover"],
		[6.4, "", "press"],
		[6.55, "", "release"],
		[6.8, "", "press"],
		[6.95, "", "release"],
		[7.2, "", "press"],
		[7.35, "", "release"],
		[9.0, "A final state stops the machine: the colour stays green. Restarting it from a script.", "restart"],
		[10.5, "An Event input (go) fires a Tweened transition: the picture blends to marker c over 0.2 s.", "fire"],
		[12.2, "mode = back (a String input) sends tweened back to start.", "back"],
		[14.5, "", "end"],
	]
	var t := 0.0
	var i := 0
	while i < steps.size():
		await process_frame
		t += 1.0 / 30.0
		_process_frame_labels()
		while i < steps.size() and t >= steps[i][0]:
			var s: Array = steps[i]
			if s[1] != "":
				caption.text = s[1]
			match s[2]:
				"hover", "leave", "press", "release":
					_both(s[2])
				"restart":
					element.call("state_machine_start")
					tex.start_state_machine()
				"fire":
					element.call("state_machine_fire", "go")
					tex.fire_state_machine_event("go")
				"back":
					element.call("state_machine_set_input", "mode", "back")
					tex.set_state_machine_input("mode", "back")
				"end":
					quit()
					return
			i += 1
