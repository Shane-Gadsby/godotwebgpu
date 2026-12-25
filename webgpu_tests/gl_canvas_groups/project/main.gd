# Canvas groups, picked by the page's query (or `-- key=value` on the command line):
#   n=<N> [mode=group|clip|draw] [nested=1] [overlap=1]   N groups in a grid, each followed by a plain item.
#   html=1                                                an HtmlView page of opacity and rounded-clip groups.
#   cases=1                                               every kind mixed, for comparing pictures.
# `shot=<png>` (native) saves the picture and quits.
extends Node2D

var query := {}


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		args = PackedStringArray(str(JavaScriptBridge.eval("location.search.slice(1)")).split("&", false))
	for a in args:
		var kv := a.split("=")
		query[kv[0]] = kv[1] if kv.size() > 1 else "1"

	_backdrop()
	if query.has("html"):
		_html()
	elif query.has("cases"):
		_cases()
	else:
		for i in int(query.get("n", "10")):
			var at := Vector2(4 + (i % 10) * 63, 4 + (i / 10) * 70)
			if query.has("overlap"):
				at = Vector2(4 + (i % 10) * 30, 4 + (i / 10) * 70)
			_group(self, query.get("mode", "group"), at, i, query.has("nested"))
			_rect(self, Rect2(at + Vector2(2, 56), Vector2(40, 6)), Color(1, 1, 1, 0.8))

	for f in 10:
		await RenderingServer.frame_post_draw
	print("[GLGROUPS] ready")
	if query.has("shot"):
		get_viewport().get_texture().get_image().save_png(query["shot"])
		print("[GLGROUPS] adapter ", RenderingServer.get_video_adapter_name())
		get_tree().quit()


func _backdrop() -> void:
	for i in 32:
		_rect(self, Rect2(i * 20, 0, 10, 360), Color(0.2, 0.3 + i * 0.02, 0.5))


func _rect(parent: Node, r: Rect2, color: Color) -> ColorRect:
	var c := ColorRect.new()
	c.position = r.position
	c.size = r.size
	c.color = color
	parent.add_child(c)
	return c


func _group(parent: Node, mode: String, at: Vector2, i: int, nested: bool) -> Node:
	var owner: CanvasItem
	if mode == "group":
		var g := CanvasGroup.new()
		g.position = at
		g.self_modulate = Color(1, 1, 1, 0.6)
		g.fit_margin = 2.0 # the default 10 would make neighbours in the grid overlap
		owner = g
		parent.add_child(g)
		_rect(g, Rect2(0, 0, 34, 34), Color.from_hsv(i * 0.07, 0.7, 0.9))
		_rect(g, Rect2(16, 16, 34, 34), Color.from_hsv(i * 0.07 + 0.3, 0.7, 0.9))
	else:
		var p := Panel.new()
		p.position = at
		p.size = Vector2(50, 50)
		var style := StyleBoxFlat.new()
		style.set_corner_radius_all(14)
		style.bg_color = Color(0.85, 0.8, 0.6, 1)
		p.add_theme_stylebox_override("panel", style)
		p.clip_children = CanvasItem.CLIP_CHILDREN_ONLY if mode == "clip" else CanvasItem.CLIP_CHILDREN_AND_DRAW
		owner = p
		parent.add_child(p)
		_rect(p, Rect2(-2, 20, 32, 32), Color.from_hsv(i * 0.07, 0.7, 0.9, 0.8))
		_rect(p, Rect2(20, -2, 32, 32), Color.from_hsv(i * 0.07 + 0.5, 0.7, 0.9, 0.8))
	if nested:
		_group(owner, mode, Vector2(10, 10), i + 3, false)
	return owner


func _cases() -> void:
	# Apart, so they can share their passes.
	for i in 6:
		_group(self, "group", Vector2(8 + i * 64, 8), i, false)
		_rect(self, Rect2(8 + i * 64, 62, 40, 6), Color(1, 1, 1, 0.8))
	# Overlapping each other, and items over and under them.
	for i in 6:
		_group(self, "group", Vector2(8 + i * 30, 80), i, false)
		_rect(self, Rect2(20 + i * 30, 100, 20, 20), Color(0, 0, 0, 0.7))
	# Nested, clip-only, clip-and-draw, then more plain ones after them.
	_group(self, "group", Vector2(8, 150), 1, true)
	_group(self, "clip", Vector2(72, 150), 2, false)
	_group(self, "clip", Vector2(136, 150), 3, true)
	_group(self, "draw", Vector2(200, 150), 4, false)
	_group(self, "group", Vector2(264, 150), 5, false)
	_group(self, "group", Vector2(328, 150), 6, false)
	# A material that moves no pixels of its own, a mipmapped group, and one half off the screen.
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\nrender_mode unshaded;\nuniform sampler2D screen : hint_screen_texture, filter_nearest;\nvoid fragment() { vec4 c = textureLod(screen, SCREEN_UV, 0.0); COLOR = vec4(c.bgr / max(c.a, 0.001), c.a); }"
	var material := ShaderMaterial.new()
	material.shader = shader
	(_group(self, "group", Vector2(8, 220), 7, false) as CanvasGroup).material = material
	_group(self, "group", Vector2(72, 220), 8, false)
	var blurred := _group(self, "group", Vector2(136, 220), 9, false) as CanvasGroup
	blurred.use_mipmaps = true
	_group(self, "group", Vector2(200, 220), 10, false)
	_group(self, "group", Vector2(-20, 220), 11, false)
	_group(self, "group", Vector2(610, 330), 12, false)
	for i in 8:
		_group(self, "group", Vector2(8 + i * 60, 290), i + 13, false)


func _html() -> void:
	var view := HtmlView.new()
	view.size = Vector2(640, 360)
	add_child(view)
	var html := "<style>body{margin:0;font:12px sans-serif;color:white;display:flex;flex-wrap:wrap;gap:8px;padding:6px}" \
			+ ".o{opacity:.6;width:52px;height:40px;background:#c63}.o b{display:block;width:30px;height:30px;background:#36c}" \
			+ ".c{width:52px;height:40px;border-radius:14px;overflow:hidden;background:#ddc}.c i{display:block;width:70px;height:24px;background:#393}</style>"
	for i in 30:
		html += "<div class=o><b></b></div>"
	for i in 10:
		html += "<div class=c><i></i></div>"
	view.load_html_string(html)
