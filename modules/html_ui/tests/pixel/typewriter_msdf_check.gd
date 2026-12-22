# Typing text draws bitmap glyphs whatever was drawn before it (task 587). Text with a typewriter or an effect goes down the painter's glyph
# loop whether or not it is MSDF text, and that loop took the MSDF twin of a font as soon as anything had made one (a button with
# `scale: 0.96` is enough). Run:
#
#   xvfb-run -a -s "-screen 0 800x600x24" godot --path modules/html_ui/tests/pixel --rendering-driver vulkan -s res://typewriter_msdf_check.gd
#
# The same typing line is read before and after another element has been drawn from MSDF glyphs once: the pictures must be identical.
extends SceneTree

func _initialize() -> void:
	_run.call_deferred()

func _grab() -> Image:
	await RenderingServer.frame_post_draw
	return root.get_texture().get_image().get_region(Rect2i(0, 0, 800, 100))

func _run() -> void:
	root.size = Vector2i(800, 300)
	var v := HtmlView.new()
	root.add_child(v)
	v.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	v.load_html_string("<style>body{margin:20px;background:#000;color:#fff;font:22px sans-serif} p{-godot-typewriter:1cps} b{font-weight:400;display:none;position:absolute;top:200px;scale:0.96}b.on{display:block}</style><p>been far, but dangerous</p><b>x</b>")
	await create_timer(4.2).timeout
	var a := await _grab()
	v.query_selector("b").set_attribute("class", "on")
	await create_timer(0.2).timeout
	v.query_selector("b").set_attribute("class", "")
	await create_timer(3.0).timeout
	var b := await _grab()
	var diff := 0
	for y in 100:
		for x in 52: # the first letters, shown in both
			if a.get_pixel(x, y) != b.get_pixel(x, y):
				diff += 1
	print("%s: typing text differs in %d pixels after MSDF text was drawn (want 0)" % ["ok  " if diff == 0 else "FAIL", diff])
	print("typewriter_msdf_check: %s" % ("PASS" if diff == 0 else "FAIL"))
	quit(0 if diff == 0 else 1)
