# Text directly inside a flex or grid box looks as it does in a <span> of its own there, whatever the box has: the box around bare text is
# anonymous and takes only the inherited properties of its parent, so a filter or a border image is not drawn a second time on it. Run by run.sh.
extends SceneTree

const SIZE := Vector2i(400, 300)
# What the box has, beside its display.
const CASES: Array[String] = [
	"",
	"filter:drop-shadow(1px 0 #000)",
	"filter:drop-shadow(3px 3px 2px #f00) brightness(0.7)",
	"filter:url(res://fade.gdshader)",
	"-godot-material:url(res://fade.tres)",
	"backdrop-filter:invert(1)",
	"mix-blend-mode:difference",
	"opacity:0.5",
	"mask-image:linear-gradient(90deg,#000,transparent)",
	"clip-path:inset(0 20px 10px 0)",
	"clip-path:circle(40%)",
	"border:6px solid;border-image:linear-gradient(#f00,#00f) 1",
	"-godot-stylebox:url(res://panel.tres)",
	"-webkit-box-reflect:below 4px",
	"transform:rotate(8deg)",
	"translate:10px 5px",
	"outline:3px solid #0f0;outline-offset:4px",
	"box-shadow:0 0 0 4px #0ff",
	"text-decoration:underline #f00",
	"text-decoration:line-through 5px #f00",
	"-webkit-text-stroke:2px #f00",
	"text-shadow:3px 3px #00f",
	"columns:2",
]

func _initialize() -> void:
	_run()

func _picture(view: Control, style: String, display: String, inner: String) -> Image:
	view.load_html_string("<style>body{margin:0;background:#9ac}#b{display:%s;position:absolute;left:60px;top:60px;font:bold 56px sans-serif;color:#fff;%s}</style><div id=b>%s</div>" % [display, style, inner])
	for i in 4:
		await process_frame
	await RenderingServer.frame_post_draw
	return root.get_texture().get_image().get_region(Rect2i(Vector2i(), SIZE))

func _off(a: Image, b: Image) -> int:
	var n := 0
	for y in SIZE.y:
		for x in SIZE.x:
			var p := a.get_pixel(x, y)
			var q := b.get_pixel(x, y)
			n += int(maxf(absf(p.r - q.r), maxf(absf(p.g - q.g), absf(p.b - q.b))) > 0.02)
	return n

func _run() -> void:
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\nuniform sampler2D screen_texture : hint_screen_texture, repeat_disable;\nvoid fragment() { COLOR = texture(screen_texture, SCREEN_UV) * vec4(0.5, 1.0, 1.0, 0.5); }"
	ResourceSaver.save(shader, "res://fade.gdshader")
	var material := ShaderMaterial.new()
	material.shader = load("res://fade.gdshader")
	ResourceSaver.save(material, "res://fade.tres")
	var panel := StyleBoxFlat.new()
	panel.bg_color = Color(1, 0, 0, 0.4)
	panel.set_border_width_all(3)
	ResourceSaver.save(panel, "res://panel.tres")
	var view: Control = ClassDB.instantiate("HtmlView")
	view.size = SIZE
	root.add_child(view)
	var bad := 0
	var plain := await _picture(view, "", "flex", "<span>Hi!</span>")
	for style in CASES:
		for display: String in ["flex", "grid"]:
			var wanted := await _picture(view, style, display, "<span>Hi!</span>")
			var got := await _picture(view, style, display, "Hi!")
			var off := _off(got, wanted)
			if style != "" and style != "columns:2" and _off(wanted, plain) == 0:
				print("bare_text: %s changes nothing, so it proves nothing" % style)
				bad += 1
			if off > 0:
				print("bare_text: %s, %s: %d pixels off" % [display, style, off])
				bad += 1
	print("bare_text: %s" % ("PASS" if bad == 0 else "FAIL"))
	quit(0 if bad == 0 else 1)
