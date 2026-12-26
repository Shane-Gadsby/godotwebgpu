# A blur of exactly 8 px must draw as one of 7.99 px does. The mip level a blur reads on Mobile and Compatibility steps at 8 px, and the
# shader's scale is 1 only to within rounding, so some columns took one level and some the other (stripes). See run.sh.
extends SceneTree

const SIZE := Vector2i(400, 300)

func _init() -> void:
	var worst := 0.0
	for box: String in ["left:296px;top:40px;width:50px;height:40px", "left:256px;top:174px;width:41px;height:40px", "left:225px;top:154px;width:40px;height:40px"]:
		var exact: Image = await _shot(box, "8px")
		var below: Image = await _shot(box, "7.99px")
		var here := 0.0
		for y in SIZE.y:
			for x in SIZE.x:
				var a := exact.get_pixel(x, y)
				var b := below.get_pixel(x, y)
				here = maxf(here, maxf(absf(a.r - b.r), maxf(absf(a.g - b.g), absf(a.b - b.b))))
		print("blur_steps: %s: largest difference %d" % [box, roundi(here * 255.0)])
		worst = maxf(worst, here)
	quit(0 if worst * 255.0 <= 3.0 else 1)

func _shot(box: String, radius: String) -> Image:
	root.size = SIZE
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("fit_content", false)
	root.add_child(view)
	view.size = Vector2(SIZE)
	view.call("load_html_string", "<style>body{margin:0;background:#fff}div{position:absolute;%s;background:#3949ab;border-radius:6px;"
			% box + "filter:drop-shadow(0 0 3px #f0f) drop-shadow(0 0 %s #0ff) drop-shadow(0 0 16px #ff0)}</style><div></div>" % radius, "res://page.html")
	view.call("update_now")
	for i in 6:
		await process_frame
	await RenderingServer.frame_post_draw
	var image := root.get_texture().get_image()
	view.queue_free()
	await process_frame
	return image
