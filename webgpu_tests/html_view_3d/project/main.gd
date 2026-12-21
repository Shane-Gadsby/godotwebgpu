extends Node3D
## HtmlView3D the way a game uses it: a near panel, a far tilted one (its mip chain shows), a curved lit one, and one behind the
## camera that must not draw. Prints "PANEL <check> PASS|FAIL <detail>", a "PANEL stage <name>" line for each picture, "PANEL done".

const PAGE := """<!DOCTYPE html><style>
	body { margin: 0; padding: 24px; background: #1b2a41; color: #fff; font-size: 34px }
	h1 { margin: 0 0 16px; font-size: 52px; color: #ffd166 }
	.row { display: flex; gap: 12px; margin-bottom: 16px }
	.row div { flex: 1; height: 90px; background: #3a86ff } .row div:nth-child(even) { background: #ef476f }
	.lines { height: 120px; background: repeating-linear-gradient(90deg, #fff 0 4px, #000 4px 8px) }
	button { margin-top: 18px; font-size: 34px; padding: 10px 26px; background: #06d6a0; color: #000; border: 0 }
	button.on { background: #ffd166 }
	</style><h1>%s</h1><div class=row><div></div><div></div><div></div><div></div></div><div class=lines></div><button id=b>Press</button><p id=out>not pressed</p>"""

var camera := Camera3D.new()
var clicks := 0
## Places on screen and the colour the page gives them, checked in the "start" picture (natively here, on the web by run_web.mjs).
var probes: Array = []


func _ready() -> void:
	camera.position = Vector3(0, 0, 3)
	camera.fov = 60
	add_child(camera)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 25, 0)
	add_child(sun)
	var near := _panel("Near", Vector3(-0.85, 0.15, 0.6))
	var far := _panel("Far", Vector3(2.6, 0.8, -5.5))
	far.rotation_degrees = Vector3(0, -50, 0)
	var curved := _panel("Curved", Vector3(0.95, -0.55, 0.2))
	curved.shape = HtmlView3D.SHAPE_CURVED
	curved.shading = HtmlView3D.SHADING_LIT
	var behind := _panel("Behind", Vector3(0, 0, 8))
	await _frames(40)
	for p: HtmlView3D in [near, far, curved]:
		_check("%s draws once" % p.name, p.get_redraw_count() >= 1, "%d redraws" % p.get_redraw_count())
		_check("%s has its mip copy" % p.name, p.get_blit_count() >= 1 and p.get_texture() is DrawableTexture2D, "%d copies, %s" % [p.get_blit_count(), p.get_texture()])
		_check("%s is on screen" % p.name, p.is_on_screen(), "")
	_check("Behind is not on screen", not behind.is_on_screen(), "")
	var still := near.get_redraw_count()
	var hidden := behind.get_redraw_count()
	behind.get_view().query_selector("h1").text_content = "Changed"
	await _frames(20)
	_check("a still page is not drawn again", near.get_redraw_count() == still, "%d then %d" % [still, near.get_redraw_count()])
	_check("a change out of view is not drawn", behind.get_redraw_count() == hidden, "%d then %d" % [hidden, behind.get_redraw_count()])
	var boxes: Array = near.get_view().query_selector_all(".row div")
	for i in 2:
		var spot := camera.unproject_position(near.page_to_world(boxes[i].get_bounding_rect().get_center()))
		var want := Color("#3a86ff") if i == 0 else Color("#ef476f")
		probes.append([spot, want])
		print("PANEL probe %d %d %d %d %d" % [roundi(spot.x), roundi(spot.y), want.r8, want.g8, want.b8])
	await _stage("start")
	# A click through the window's own input, at the place on screen where the button is.
	var button: HtmlElement = near.get_view().query_selector("#b")
	button.add_event_listener("click", func(_e: Variant) -> void:
		clicks += 1
		button.set_attribute("class", "on")
		near.get_view().query_selector("#out").text_content = "pressed")
	var at := camera.unproject_position(near.page_to_world(button.get_bounding_rect().get_center()))
	await _mouse(at)
	_check("a click reaches the button", clicks == 1, "%d clicks at %s" % [clicks, at])
	_check("the click drew the page again", near.get_redraw_count() > still, "%d then %d" % [still, near.get_redraw_count()])
	await _stage("pressed")
	camera.rotation_degrees.y = 180
	await _frames(20)
	_check("Behind draws once it is seen", behind.is_on_screen() and behind.get_redraw_count() > hidden, "%d then %d" % [hidden, behind.get_redraw_count()])
	await _stage("behind")
	print("PANEL done")
	if not OS.has_feature("web"):
		get_tree().quit()


func _panel(p_name: String, p_at: Vector3) -> HtmlView3D:
	var p := HtmlView3D.new()
	p.name = p_name
	p.position = p_at
	if p_name == "Behind":
		p.rotation_degrees.y = 180
	add_child(p)
	p.load_html_string(PAGE % p_name)
	return p


func _frames(p_count: int) -> void:
	for i in p_count:
		await get_tree().process_frame


func _mouse(p_at: Vector2) -> void:
	var move := InputEventMouseMotion.new()
	move.position = p_at
	Input.parse_input_event(move)
	await _frames(3)
	for down: bool in [true, false]:
		var e := InputEventMouseButton.new()
		e.button_index = MOUSE_BUTTON_LEFT
		e.pressed = down
		e.position = p_at
		Input.parse_input_event(e)
		await _frames(3)
	await _frames(12)


# The browser takes its own picture at each stage line; natively the window is saved to SHOTS.
func _stage(p_name: String) -> void:
	await RenderingServer.frame_post_draw
	if not OS.has_feature("web"):
		var picture := get_viewport().get_texture().get_image()
		if OS.has_environment("SHOTS"):
			picture.save_png(OS.get_environment("SHOTS").path_join("native_%s.png" % p_name))
		if p_name == "start":
			for probe: Array in probes:
				_check_colour(picture.get_pixelv(Vector2i(probe[0].round())), probe[1])
	print("PANEL stage ", p_name)
	await get_tree().create_timer(1.5 if OS.has_feature("web") else 0.1).timeout


# Each channel within 24 of the page's colour: an sRGB page read as linear on the web was 76 off (lighter, washed out).
func _check_colour(p_got: Color, p_want: Color) -> void:
	var off := maxi(maxi(absi(p_got.r8 - p_want.r8), absi(p_got.g8 - p_want.g8)), absi(p_got.b8 - p_want.b8))
	_check("the page's colours on screen", off <= 24, "#%s for #%s, %d off" % [p_got.to_html(false), p_want.to_html(false), off])


func _check(p_name: String, p_ok: bool, p_detail: String) -> void:
	print("PANEL %s %s %s" % [p_name, "PASS" if p_ok else "FAIL", p_detail])
