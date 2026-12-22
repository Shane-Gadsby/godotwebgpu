# The texture filter of an HtmlView (task 580), on a real window: the page samples its glyph, image and gradient textures with the view's
# effective `texture_filter` (its own, else the one it inherits from the nodes above, else the project's), and only
# `image-rendering: pixelated` stays Nearest. The canvas renderer does not inherit a filter from item to item, so the painter gives every
# item the view's filter. Run:
#
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan -s res://texture_filter_check.gd [-- <out dir>]
#
# The viewport's default filter is Nearest (what a pixel art project sets), so a page that ignores its view's filter comes out as Nearest.
# Big text (104 px) is drawn as MSDF, whose edge comes from sampling a distance field: with Nearest it is a staircase.
extends SceneTree

const SIZE := Vector2i(400, 300)
const TEXT_HTML := "<style>@font-face{font-family:T;src:url(../fonts/Inter_Bold.woff2)}body{margin:0;background:#fff}h1{margin:0;color:#000;font:400 104px/1.2 T}</style><h1>Escape</h1>"
var failures := 0
var out_dir := ""

func _initialize() -> void:
	_run()

func _check(ok: bool, what: String) -> void:
	print("%s: %s" % ["ok  " if ok else "FAIL", what])
	if not ok:
		failures += 1

# One page, drawn in a view whose own filter is p_own and whose parent control has p_parent_filter (Inherit = 0).
func _shot(name: String, html: String, p_own: int, p_parent_filter: int = 0, p_later_own: int = -1) -> Image:
	var parent := Control.new()
	parent.texture_filter = p_parent_filter
	parent.size = Vector2(SIZE)
	root.add_child(parent)
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	view.texture_filter = p_own
	parent.add_child(view)
	view.size = Vector2(SIZE)
	view.call("load_html_string", html, "res://fixtures/filter_check.html")
	view.call("update_now")
	for k in 4:
		await process_frame
	if p_later_own >= 0:
		# The filter changed after the page was painted: the items that exist already take it.
		await RenderingServer.frame_post_draw
		view.texture_filter = p_later_own
		for k in 4:
			await process_frame
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	if out_dir != "":
		img.save_png("%s/%s.png" % [out_dir, name])
	parent.queue_free()
	await process_frame
	return img

func _diff(a: Image, b: Image) -> int:
	var n := 0
	var da := a.get_data()
	var db := b.get_data()
	for i in range(0, da.size(), 4):
		if da[i] != db[i] or da[i + 1] != db[i + 1] or da[i + 2] != db[i + 2]:
			n += 1
	return n

# Pixels of the page that are neither near white nor near black: the width of the anti-aliased band along the edges.
# (A staircase and a smooth edge of the same shape differ in where these pixels are, so the tests compare pictures, not this.)
func _run() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() > 0:
		out_dir = args[0]
		DirAccess.make_dir_recursive_absolute(out_dir)
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	root.canvas_item_default_texture_filter = Viewport.DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_NEAREST
	RenderingServer.set_default_clear_color(Color.WHITE)
	for k in 12:
		await process_frame
	var NEAREST := 1
	var LINEAR := 2
	await _shot("warm_up", TEXT_HTML, 0) # the first page builds the glyph atlas
	var inherit_ := await _shot("text_inherit", TEXT_HTML, 0)
	var nearest := await _shot("text_nearest", TEXT_HTML, NEAREST)
	var linear := await _shot("text_linear", TEXT_HTML, LINEAR)
	var parent_linear := await _shot("text_parent_linear", TEXT_HTML, 0, LINEAR)
	var changed := await _shot("text_changed", TEXT_HTML, NEAREST, 0, LINEAR)
	# The control: with Nearest everywhere the page is the staircase, so Linear must differ from it, or the checks below say nothing.
	_check(_diff(linear, nearest) > 400, "linear text differs from nearest text (%d pixels)" % _diff(linear, nearest))
	_check(_diff(inherit_, nearest) == 0, "a view that inherits under a Nearest default draws as Nearest (%d pixels differ)" % _diff(inherit_, nearest))
	_check(_diff(parent_linear, linear) == 0, "a view takes the Linear filter of its parent control (%d pixels differ from its own Linear)" % _diff(parent_linear, linear))
	_check(_diff(changed, linear) == 0, "a view whose filter changes after the paint draws as Linear (%d pixels differ)" % _diff(changed, linear))
	# image-rendering: pixelated stays Nearest under a Linear view; a plain image follows the view's filter.
	var tex := Image.create(2, 2, false, Image.FORMAT_RGBA8)
	tex.set_pixel(0, 0, Color.BLACK)
	tex.set_pixel(1, 1, Color.BLACK)
	tex.set_pixel(1, 0, Color.WHITE)
	tex.set_pixel(0, 1, Color.WHITE)
	tex.save_png("user://filter_check_2x2.png")
	var img_html := "<style>body{margin:0;background:#fff}img{display:block;width:200px;height:200px;image-rendering:%s}</style><img src=\"user://filter_check_2x2.png\">"
	var pix_lin := await _shot("img_pixelated_linear", img_html % "pixelated", LINEAR)
	var smooth_lin := await _shot("img_smooth_linear", img_html % "auto", LINEAR)
	var smooth_near := await _shot("img_smooth_nearest", img_html % "auto", NEAREST)
	var pix_near := await _shot("img_pixelated_nearest", img_html % "pixelated", NEAREST)
	_check(_diff(pix_lin, pix_near) == 0, "pixelated stays Nearest under a Linear view (%d pixels differ from Nearest)" % _diff(pix_lin, pix_near))
	_check(_diff(smooth_lin, pix_near) > 1000, "a plain image under a Linear view is smooth (%d pixels differ from pixelated)" % _diff(smooth_lin, pix_near))
	_check(_diff(smooth_near, pix_near) == 0, "a plain image under a Nearest view is Nearest (%d pixels differ)" % _diff(smooth_near, pix_near))
	print("texture_filter_check: %s" % ("PASS" if failures == 0 else "FAIL (%d)" % failures))
	quit(1 if failures else 0)
