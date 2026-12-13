# Look hand-off for LottieTexture (task 362): a Lottie animation as a Texture2D on a Sprite2D, three TextureRects of one dotLottie in
# three themes, an HtmlView with <lottie theme=...>, and the texture on a quad in 3D.
#
#   xvfb-run -a godot --path modules/html_ui/tests/lottie --rendering-driver vulkan --fixed-fps 30 --write-movie out.avi --quit-after 150 -s res://look_texture.gd
#   xvfb-run -a godot --path modules/html_ui/tests/lottie --rendering-driver vulkan -s res://look_texture.gd -- --still out.png
extends SceneTree

const SAMPLES := "res://samples/"

func _label(parent: Node, text: String, pos: Vector2) -> void:
	var l := Label.new()
	l.text = text
	l.position = pos
	l.add_theme_color_override("font_color", Color.BLACK)
	parent.add_child(l)

func _initialize() -> void:
	root.size = Vector2i(960, 540)
	var bg := ColorRect.new()
	bg.color = Color(0.93, 0.93, 0.95)
	bg.size = Vector2(960, 540)
	root.add_child(bg)

	# 1. A Sprite2D with the loader animation as its texture.
	var spin := LottieTexture.new()
	spin.file = SAMPLES + "loader.json"
	spin.render_size = Vector2i(160, 160)
	var sprite := Sprite2D.new()
	sprite.texture = spin
	sprite.position = Vector2(100, 100)
	root.add_child(sprite)
	_label(root, "Sprite2D with a\nLottieTexture", Vector2(20, 190))

	# 2. One dotLottie in three themes (the file's circle colour and opacity are slots).
	var themes := ["", "blue", "none"]
	var names := ["theme \"\"\n(the manifest's: green)", "theme = blue\n(and half opacity)", "theme = none\n(the file's own)"]
	for i in 3:
		var t := LottieTexture.new()
		t.file = SAMPLES + "themed.lottie"
		t.render_size = Vector2i(120, 120)
		t.theme = themes[i]
		var r := TextureRect.new()
		r.texture = t
		r.position = Vector2(240 + i * 190, 40)
		r.size = Vector2(120, 120)
		root.add_child(r)
		_label(root, names[i], Vector2(230 + i * 190, 170))

	# 3. The element: <lottie theme=...> in an HtmlView.
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2(20, 270)
	view.size = Vector2(500, 240)
	var src := "res://samples/themed.lottie"
	view.call("load_html_string", "<body style='margin:0;font:13px sans-serif;color:#000'><div style='display:flex;gap:18px'>"
		+ "<div><lottie src='%s' style='width:100px;height:100px'></lottie><br>no theme attribute</div>" % src
		+ "<div><lottie src='%s' theme=blue style='width:100px;height:100px'></lottie><br>theme=blue</div>" % src
		+ "<div><lottie src='%s' theme=none style='width:100px;height:100px'></lottie><br>theme=none</div>" % src
		+ "</div><p>The manifest says autoplay, loop and speed 2: none of these elements has an attribute for it.</p></body>")

	# 4. The texture on a quad in 3D.
	var tex3d := LottieTexture.new()
	tex3d.file = SAMPLES + "loader.json"
	tex3d.render_size = Vector2i(256, 256)
	var vp := SubViewport.new()
	vp.size = Vector2i(300, 240)
	vp.transparent_bg = false
	var cam := Camera3D.new()
	cam.position = Vector3(0, 0, 2.2)
	vp.add_child(cam)
	var quad := MeshInstance3D.new()
	var pm := QuadMesh.new()
	pm.size = Vector2(1.6, 1.6)
	quad.mesh = pm
	var mat := StandardMaterial3D.new()
	mat.albedo_texture = tex3d
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	quad.material_override = mat
	quad.rotation_degrees = Vector3(0, 25, 0)
	vp.add_child(quad)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.2, 0.25, 0.35)
	vp.add_child(env)
	var vc := SubViewportContainer.new()
	vc.position = Vector2(620, 270)
	vc.add_child(vp)
	root.add_child(vc)
	_label(root, "A quad in 3D, material albedo", Vector2(620, 515))

	var args := OS.get_cmdline_user_args()
	var i := args.find("--still")
	if i >= 0 and i + 1 < args.size():
		var out := args[i + 1]
		await create_timer(1.2).timeout
		await RenderingServer.frame_post_draw
		root.get_texture().get_image().save_png(out)
		print("look: saved ", out)
		quit()
