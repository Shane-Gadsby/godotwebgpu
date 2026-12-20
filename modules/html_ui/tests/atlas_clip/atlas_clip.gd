# An AtlasTexture with filter_clip shows nothing of the sprites packed beside its region, wherever the picture lands: an <img>, backgrounds,
# a mask and the drag image, at whole and half pixels. The region is green and everything around it in the sheet is red; in the mask's sheet
# the region is clear and everything around it opaque, so that the red box it masks never shows (a mask keeps to its region with filter_clip off too). Run by run.sh.
extends SceneTree

const OFFSETS: Array[Vector2] = [Vector2(0, 0), Vector2(0.5, 0.5), Vector2(0.5, 0), Vector2(0, 0.5), Vector2(0.47, 0.97)]
const PAGE := """<style>
body { margin: 0; background: #000; }
div, img { position: absolute; width: 35px; height: 35px; }
.p { image-rendering: pixelated; }
</style>
<img class="p" style="left:20px;top:20px" src="%s"><img style="left:80px;top:20px" src="%s">
<div class="p" style="left:140px;top:20px;background:url(%s) 0 0 / 35px 35px no-repeat"></div>
<div style="left:200px;top:20px;width:70px;height:70px;background:url(%s) 0 0 / 35px 35px"></div>
<div style="left:300px;top:20px;background:#f00;mask:url(%s) 0 0 / 35px 35px no-repeat"></div>
<div id="src" draggable="true" style="left:20px;top:200px;background:#00f"></div>
<img id="ghost" class="p" style="left:80px;top:200px" src="%s">"""

func _initialize() -> void:
	_run()

func _atlas(clip: bool, inside: Color, name: String) -> String:
	var image := Image.create(48, 48, false, Image.FORMAT_RGBA8)
	image.fill(Color.RED)
	image.fill_rect(Rect2i(16, 16, 16, 16), inside)
	var atlas := AtlasTexture.new()
	atlas.atlas = ImageTexture.create_from_image(image)
	atlas.region = Rect2(16, 16, 16, 16)
	atlas.filter_clip = clip
	var path := "user://%s_%s.tres" % [name, clip]
	ResourceSaver.save(atlas, path)
	return path

func _mouse(at: Vector2, pressed: Variant = null) -> void:
	var event: InputEventMouse
	if pressed == null:
		event = InputEventMouseMotion.new()
	else:
		event = InputEventMouseButton.new()
		event.button_index = MOUSE_BUTTON_LEFT
		event.pressed = pressed
	if pressed != false:
		event.button_mask = MOUSE_BUTTON_MASK_LEFT
	event.position = at
	event.global_position = at
	root.push_input(event)

# How many pixels have more red than blue in them (the window behind the page is grey), and how many are green.
func _count(area: Rect2i) -> Vector2i:
	for i in 8:
		await process_frame
	await RenderingServer.frame_post_draw
	var picture := root.get_texture().get_image()
	var n := Vector2i()
	for y in range(area.position.y, area.end.y):
		for x in range(area.position.x, area.end.x):
			var c := picture.get_pixel(x, y)
			n.x += int(c.r - c.b > 0.02)
			n.y += int(c.g > 0.5)
	return n

func _run() -> void:
	var bad := 0
	var control := Vector2i()
	for clip: bool in [false, true]:
		var url := _atlas(clip, Color.GREEN, "atlas")
		var mask := _atlas(clip, Color.TRANSPARENT, "mask")
		for offset: Vector2 in OFFSETS:
			var holder := Node2D.new()
			root.add_child(holder)
			holder.position = offset
			var view: Control = ClassDB.instantiate("HtmlView")
			view.size = Vector2(400, 300)
			holder.add_child(view)
			view.load_html_string(PAGE % [url, url, url, url, mask, url])
			var page := await _count(Rect2i(0, 0, 290, 150))
			var masked := await _count(Rect2i(290, 0, 110, 150))
			view.get_element_by_id("src").add_event_listener("dragstart", func(event: Object) -> void:
				event.data_transfer.set_drag_image(view.get_element_by_id("ghost"), Vector2(10, 10) + offset))
			holder.position = Vector2()
			_mouse(Vector2(35, 215), true)
			_mouse(Vector2(60, 230))
			_mouse(Vector2(250, 230))
			var ghost := await _count(Rect2i(200, 180, 150, 100))
			view.cancel_drag()
			_mouse(Vector2(250, 230), false)
			holder.free()
			if page.y < 4 * 1000 or ghost.y < 1000:
				print("atlas_clip: not drawn, %s: page %s ghost %s" % [offset, page, ghost])
				bad += 1
			if clip:
				print("atlas_clip: %s red pixels: page %d, mask %d, drag image %d" % [offset, page.x, masked.x, ghost.x])
				bad += int(page.x > 0) + int(masked.x > 0) + int(ghost.x > 0)
			else:
				control += Vector2i(page.x, ghost.x)
	print("atlas_clip: without filter_clip, red pixels: page %d, drag image %d" % [control.x, control.y])
	if control.x == 0 or control.y == 0:
		print("atlas_clip: the control shows no bleeding, so this proves nothing")
		bad += 1
	print("atlas_clip: %s" % ("PASS" if bad == 0 else "FAIL"))
	quit(0 if bad == 0 else 1)
