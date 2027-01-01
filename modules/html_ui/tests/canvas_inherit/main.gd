# A page and the CanvasItem settings of its view: material, use_parent_material, light mask, visibility layer. Run by run.sh.
extends SceneTree

const SIZE := Vector2i(400, 200)
# A red box on the left half of the view (a rounded clip with a child in it, so the page is more than one run).
const PAGE := "<body style='margin:0'><div style='width:200px;height:200px;background:#c83232'></div></body>"
# The page is one canvas group, as under a CanvasGroup: the shader reads it through the screen texture.
# The same box inside a rounded clip, which the page draws as a canvas group of its own (groups do not nest).
const CLIPPED := "<body style='margin:0'><div style='width:200px;height:200px;border-radius:30px;overflow:hidden'><div style='height:200px;background:#c83232'></div></div></body>"
const SWAP := "shader_type canvas_item;\nuniform sampler2D page : hint_screen_texture, repeat_disable, filter_nearest;\nvoid fragment() { vec4 c = textureLod(page, SCREEN_UV, 0.0); COLOR = vec4(c.bgr, c.a); }\n"

var failures := 0

func _initialize() -> void:
	_run()

func _check(label: String, got: Color, want: Color, tol := 0.08) -> void:
	var ok: bool = absf(got.r - want.r) <= tol and absf(got.g - want.g) <= tol and absf(got.b - want.b) <= tol
	print("canvas_inherit: %s %s got %s want %s" % ["ok  " if ok else "FAIL", label, got, want])
	if not ok:
		failures += 1

func _make_view(page := PAGE) -> Control:
	var view: Control = ClassDB.instantiate("HtmlView")
	view.size = Vector2(SIZE)
	view.call("load_html_string", page, "res://page.html")
	return view

func _material() -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = SWAP
	var m := ShaderMaterial.new()
	m.shader = shader
	return m

# The colour of the page's pixel and of the one beside it, after a few frames.
func _look() -> Array:
	for i in 5:
		await process_frame
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	return [img.get_pixel(100, 100), img.get_pixel(300, 100)]

func _run() -> void:
	root.size = SIZE
	RenderingServer.set_default_clear_color(Color.BLACK)
	await process_frame
	var red := Color8(200, 50, 50)
	var blue := Color8(50, 50, 200)

	# 1. The view's own material, set and taken away while the page is up.
	var view := _make_view()
	root.add_child(view)
	var px: Array = await _look()
	_check("plain page", px[0], red)
	_check("beside the page", px[1], Color.BLACK)
	view.material = _material()
	px = await _look()
	_check("material set: the shader's picture", px[0], blue)
	_check("material set: beside the page", px[1], Color.BLACK)
	view.modulate = Color(0.5, 0.5, 0.5, 1)
	px = await _look()
	_check("material and modulate", px[0], Color(0.1, 0.1, 0.4))
	view.modulate = Color.WHITE
	view.position = Vector2(50, 0)
	view.size = Vector2(300, 200)
	px = await _look()
	_check("material, view moved and resized: inside", px[0], blue)
	var img := root.get_texture().get_image()
	_check("material, view moved: the page's left edge", img.get_pixel(40, 100), Color.BLACK)
	_check("material, view moved: the page's first pixels", img.get_pixel(60, 100), blue)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	view.material = null
	px = await _look()
	_check("material taken away", px[0], red)
	view.free()

	# A page with a rounded clip (a group of its own) under a material.
	view = _make_view(CLIPPED)
	root.add_child(view)
	view.material = _material()
	px = await _look()
	_check("material over a rounded clip: the clip's content", px[0], blue)
	view.free()

	# 2. A material on the parent, used by the view with use_parent_material.
	var parent := Control.new()
	parent.size = Vector2(SIZE)
	parent.material = _material()
	root.add_child(parent)
	view = _make_view()
	parent.add_child(view)
	px = await _look()
	_check("parent has a material, the view does not use it", px[0], red)
	view.use_parent_material = true
	px = await _look()
	_check("use_parent_material", px[0], blue)
	view.use_parent_material = false
	px = await _look()
	_check("use_parent_material off again", px[0], red)
	parent.free()

	# 3. The light mask: a dark scene, and a light that reaches only items whose light mask has bit 2.
	view = _make_view()
	root.add_child(view)
	var dark := CanvasModulate.new()
	dark.color = Color(0.2, 0.2, 0.2)
	root.add_child(dark)
	var gradient := Gradient.new()
	gradient.colors = PackedColorArray([Color.WHITE, Color.WHITE])
	var tex := GradientTexture2D.new()
	tex.gradient = gradient
	tex.width = 64
	tex.height = 64
	var light := PointLight2D.new()
	light.texture = tex
	light.texture_scale = 8.0
	light.position = Vector2(100, 100)
	light.energy = 1.0
	light.range_item_cull_mask = 2
	root.add_child(light)
	px = await _look()
	_check("dark scene, light mask 1", px[0], Color(red.r * 0.2, red.g * 0.2, red.b * 0.2))
	view.light_mask = 2
	px = await _look()
	if px[0].r < 0.55:
		failures += 1
	print("canvas_inherit: %s light mask 2 is lit: %s" % ["ok  " if px[0].r >= 0.55 else "FAIL", px[0]])
	view.light_mask = 1
	px = await _look()
	_check("light mask 1 again", px[0], Color(red.r * 0.2, red.g * 0.2, red.b * 0.2))
	view.light_mask = 2
	# The reference: a ColorRect of the same colour does what the page should.
	var rect := ColorRect.new()
	rect.color = red
	rect.size = Vector2(200, 200)
	view.visible = false
	root.add_child(rect)
	px = await _look()
	print("canvas_inherit: reference ColorRect light mask 1: %s" % [px[0]])
	rect.light_mask = 2
	px = await _look()
	print("canvas_inherit: reference ColorRect light mask 2: %s" % [px[0]])
	rect.free()
	view.free()
	dark.free()
	light.free()

	# 4. The visibility layer: the camera (the viewport) draws layer 1 only.
	view = _make_view()
	root.add_child(view)
	root.canvas_cull_mask = 1
	view.visibility_layer = 2
	px = await _look()
	_check("visibility layer 2 under a cull mask of 1: not drawn", px[0], Color.BLACK)
	view.visibility_layer = 1
	px = await _look()
	_check("visibility layer 1: drawn", px[0], red)
	view.free()

	print("canvas_inherit: " + ("PASS" if failures == 0 else "FAIL (%d)" % failures))
	quit(0 if failures == 0 else 1)
