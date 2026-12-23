# A transparent HtmlView3D over a plain sky (task 770). Two panels at one pixel to the texel, an orthographic camera and nothing else in
# the scene: A has `mipmaps` off (the surface shows the viewport's own texture, the picture the page really is), B has them on (the surface shows
# the copy the engine makes for it, on Forward+ and Mobile; Compatibility has no copy and the two are the same panel). Three checks:
#
#   sky    the empty part of a transparent panel is the sky, to the pixel: no faint lighter rectangle (the surface's specular term was added
#          where the page was empty)
#   same   (where there is a copy) B is A, to a small tolerance, over a page of translucent boxes, a soft shadow and text: the copy must not multiply the page's
#          premultiplied edges by their alpha a second time
#   stale  what an earlier blit or a new texture's memory left in B's copy is gone after the next redraw, so a panel never keeps scrambled
#          glyphs where the page is empty (the copy is written over, not blended with what was there)
#
#   godot --path modules/html_ui/tests/view3d_pixels --rendering-method forward_plus|mobile|gl_compatibility -s res://view3d.gd
# OUT=<folder> keeps the pictures. Prints `view3d: <check> PASS|FAIL ...` lines and `view3d: PASS` or `view3d: FAIL`; exit 1 on a failure.
extends SceneTree

const W := 400
const H := 300
const SKY := Color(0.55, 0.68, 0.8)
const TOLERANCE_SAME := 6 # of 255, in any channel (the copy is filtered once more; two 8 bit roundings)
const TOLERANCE_SKY := 1

const PAGE := """<!DOCTYPE html><html><head><style>
html, body { margin: 0; background: transparent; }
.a { position: absolute; left: 20px; top: 20px; width: 160px; height: 100px; background: rgba(255, 255, 255, 0.5); border-radius: 12px; }
.b { position: absolute; left: 200px; top: 20px; width: 160px; height: 100px; background: rgba(0, 0, 0, 0.5); }
.c { position: absolute; left: 20px; top: 150px; width: 120px; height: 60px; background: #d33; box-shadow: 8px 8px 16px rgba(0, 0, 0, 0.7); }
.t { position: absolute; left: 170px; top: 150px; font: 700 36px sans-serif; color: #fff; text-shadow: 2px 2px 4px #000; }
.u { position: absolute; left: 170px; top: 210px; font: 20px sans-serif; color: #fe0; }
</style></head><body><div class="a"></div><div class="b"></div><div class="c"></div><div class="t">Hello 0123</div><div class="u">small text 4567</div></body></html>"""

var failures := 0

func _initialize() -> void:
	_run()

func _frames(n: int) -> void:
	for i in n:
		await process_frame
	await RenderingServer.frame_post_draw

func _panel(x: float, mipmaps: bool) -> HtmlView3D:
	var v := HtmlView3D.new()
	v.size = Vector2(4, 3)
	v.resolution = Vector2i(W, H)
	v.transparent = true
	v.mipmaps = mipmaps
	v.mouse_input = false
	v.position = Vector3(x, 0, 0)
	root.add_child(v)
	v.load_html_string(PAGE)
	return v

func _check(name: String, ok: bool, detail: String) -> void:
	failures += 0 if ok else 1
	print("view3d: %s %s %s" % [name, "PASS" if ok else "FAIL", detail])

# The biggest channel difference between the left half (A) and the right half (B) of a picture, the pixels that differ by more than `tol`, and the
# pixel where the biggest one is.
func _compare(img: Image, tol: int) -> Dictionary:
	var worst := 0
	var over := 0
	var at := Vector2i()
	for y in range(4, H - 4):
		for x in range(4, W - 4):
			var a := img.get_pixel(x, y)
			var b := img.get_pixel(x + W, y)
			var d := maxi(maxi(absi(roundi(a.r * 255) - roundi(b.r * 255)), absi(roundi(a.g * 255) - roundi(b.g * 255))), absi(roundi(a.b * 255) - roundi(b.b * 255)))
			if d > worst:
				worst = d
				at = Vector2i(x, y)
			if d > tol:
				over += 1
	return {"worst": worst, "over": over, "at": at}

func _run() -> void:
	root.size = Vector2i(W * 2, H)
	var env := WorldEnvironment.new()
	var e := Environment.new()
	e.background_mode = Environment.BG_COLOR
	e.background_color = SKY
	env.environment = e
	root.add_child(env)
	var cam := Camera3D.new()
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.size = 3.0
	cam.position = Vector3(0, 0, 5)
	root.add_child(cam)
	var a := _panel(-2, false)
	var b := _panel(2, true)
	await _frames(30)
	var img := root.get_texture().get_image()
	var out := OS.get_environment("OUT")
	if out != "":
		img.save_png(out.path_join("view3d_1.png"))
	var has_copy: bool = b.get_texture() is DrawableTexture2D
	print("view3d: renderer ", RenderingServer.get_current_rendering_method(), ", mipmapped copy ", has_copy)

	# sky: a spot of each panel that the page leaves empty
	var worst := 0
	for p in [Vector2i(380, 100), Vector2i(10, 130), Vector2i(60, 270), Vector2i(380, 280), Vector2i(200, 270)]:
		for off in [0, W]:
			var c := img.get_pixel(p.x + off, p.y)
			worst = maxi(worst, maxi(maxi(absi(roundi(c.r * 255) - roundi(SKY.r * 255)), absi(roundi(c.g * 255) - roundi(SKY.g * 255))), absi(roundi(c.b * 255) - roundi(SKY.b * 255))))
	_check("sky", worst <= TOLERANCE_SKY, "empty part of the panel is %d off the sky (at most %d)" % [worst, TOLERANCE_SKY])

	var r := _compare(img, TOLERANCE_SAME)
	if has_copy:
		_check("same", r.worst <= TOLERANCE_SAME, "mipmapped copy against the viewport's own texture: biggest difference %d at %s, %d pixels over %d" % [r.worst, r.at, r.over, TOLERANCE_SAME])
	else:
		print("view3d: same SKIP (this renderer has no mipmapped copy, so the two panels are one: the glyphs of two views differ by a few levels there)")
	# the panel must really show something (a black or an empty picture would pass the two above)
	var seen := {}
	for y in range(0, H, 3):
		for x in range(0, W, 3):
			seen[img.get_pixel(x, y).to_rgba32()] = true
	_check("content", seen.size() > 40, "%d colours on panel A" % seen.size())

	# stale: write opaque noise into the copy, have the page drawn again, and the noise must be gone
	if has_copy:
		var dt: DrawableTexture2D = b.get_texture()
		var rng := RandomNumberGenerator.new()
		rng.seed = 3
		var d := PackedByteArray()
		d.resize(W * H * 4)
		for i in range(0, d.size(), 4):
			d[i] = rng.randi() & 255
			d[i + 1] = rng.randi() & 255
			d[i + 2] = rng.randi() & 255
			d[i + 3] = 255
		dt.blit_rect(Rect2i(0, 0, W, H), ImageTexture.create_from_image(Image.create_from_data(W, H, false, Image.FORMAT_RGBA8, d)), Color(1, 1, 1, 1))
		dt.generate_mipmaps()
		await _frames(4)
		var noisy := root.get_texture().get_image()
		var dirt := _compare(noisy, TOLERANCE_SAME)
		var before := b.get_blit_count()
		b.request_redraw()
		await _frames(8)
		img = root.get_texture().get_image()
		if out != "":
			noisy.save_png(out.path_join("view3d_noise.png"))
			img.save_png(out.path_join("view3d_2.png"))
		r = _compare(img, TOLERANCE_SAME)
		_check("stale", dirt.over > 1000 and b.get_blit_count() > before and r.worst <= TOLERANCE_SAME, "noise made %d pixels differ, after the redraw (%d blits more) the biggest difference is %d, %d pixels over %d" % [dirt.over, b.get_blit_count() - before, r.worst, r.over, TOLERANCE_SAME])
	else:
		print("view3d: stale SKIP (this renderer has no mipmapped copy)")
	print("view3d: ", "FAIL" if failures else "PASS")
	quit(1 if failures else 0)
