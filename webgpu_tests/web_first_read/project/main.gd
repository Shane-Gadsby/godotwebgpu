extends Node
## ?mode=ready|idle|post|sync: how the root viewport's texture is read for the first time, with every project setting at
## its default (so a web export draws straight to the window until the read). Sets window.firstRead to "ok" or to what
## was read instead. See ../run.mjs.

const FRAMES := 30


func _ready() -> void:
	_rect(Rect2(40, 40, 240, 280), Color(1, 0, 0))
	_rect(Rect2(360, 40, 240, 280), Color(0, 1, 0))
	# Top left only, so an upside-down picture does not pass.
	_rect(Rect2(0, 0, 30, 30), Color(0, 0, 1))
	var mode := "ready"
	if OS.has_feature("web"):
		var q = JavaScriptBridge.eval("new URLSearchParams(window.location.search).get('mode')")
		if q != null:
			mode = String(q)
	var texture := get_viewport().get_texture()
	var image: Image
	if mode == "ready":
		# Before the first frame is drawn.
		image = await texture.get_image_awaitable()
	else:
		for i in FRAMES:
			await get_tree().process_frame
		match mode:
			"idle":
				# Nothing has changed for a while, so no frames are being drawn.
				await get_tree().create_timer(1.0).timeout
				image = await texture.get_image_awaitable()
			"post":
				await RenderingServer.frame_post_draw
				image = await texture.get_image_awaitable()
			"sync":
				await RenderingServer.frame_post_draw
				image = texture.get_image()
	var result := _check(image)
	print("first read (%s): %s" % [mode, result])
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.firstRead = %s" % JSON.stringify(result))


func _check(image: Image) -> String:
	if image == null or image.is_empty():
		return "no image"
	var wrong := PackedStringArray()
	for probe in [[160, 180, Color(1, 0, 0)], [480, 180, Color(0, 1, 0)], [15, 15, Color(0, 0, 1)], [320, 20, Color(0.1, 0.1, 0.1)]]:
		var got := image.get_pixel(probe[0], probe[1])
		var want: Color = probe[2]
		if absf(got.r - want.r) > 0.05 or absf(got.g - want.g) > 0.05 or absf(got.b - want.b) > 0.05:
			wrong.append("%d,%d is %s" % [probe[0], probe[1], got.to_html(false)])
	return "ok" if wrong.is_empty() else ", ".join(wrong)


func _rect(rect: Rect2, color: Color) -> void:
	var r := ColorRect.new()
	r.position = rect.position
	r.size = rect.size
	r.color = color
	add_child(r)
