extends Node
# Custom mouse cursors from every kind of texture a game hands Input.set_custom_mouse_cursor, then what the page's canvas
# says its cursor is for each shape (the harness, run.mjs, checks the cursor's pixels). On the web an ImageTexture's pixels
# are a GPU read-back that has not arrived at start-up (board task 515), which is where this used to fail.

const SHEET := preload("res://cursor.png")
const VRAM := preload("res://cursor_vram.png")

var frames := 0

func _ready() -> void:
	# 1. A texture made in code (nothing on disk to read it from).
	var red := Image.create(24, 24, false, Image.FORMAT_RGBA8)
	red.fill(Color(1, 0, 0, 1))
	Input.set_custom_mouse_cursor(ImageTexture.create_from_image(red), Input.CURSOR_ARROW, Vector2(3, 3))
	# 2. Tuckr's way: an imported texture's image, resized, into a new ImageTexture.
	var picture: Image = SHEET.get_image()
	picture.resize(picture.get_width() * 2, picture.get_height() * 2, Image.INTERPOLATE_NEAREST)
	Input.set_custom_mouse_cursor(ImageTexture.create_from_image(picture), Input.CURSOR_POINTING_HAND, Vector2(6, 6))
	# 3. The imported texture itself.
	Input.set_custom_mouse_cursor(SHEET, Input.CURSOR_CROSS, Vector2(3, 3))
	# 4. A region of an imported sheet (Tuckr's cursors are AtlasTextures), the green half.
	var atlas := AtlasTexture.new()
	atlas.atlas = SHEET
	atlas.region = Rect2(12, 0, 12, 24)
	Input.set_custom_mouse_cursor(atlas, Input.CURSOR_MOVE, Vector2(2, 2))
	# 5. A VRAM-compressed import.
	Input.set_custom_mouse_cursor(VRAM, Input.CURSOR_WAIT, Vector2(3, 3))
	# 6. Set twice before the first read-back arrives: the second one must win.
	var first := Image.create(16, 16, false, Image.FORMAT_RGBA8)
	first.fill(Color(1, 0, 0, 1))
	var second := Image.create(20, 20, false, Image.FORMAT_RGBA8)
	second.fill(Color(0, 1, 0, 1))
	Input.set_custom_mouse_cursor(ImageTexture.create_from_image(first), Input.CURSOR_HELP, Vector2(1, 1))
	Input.set_custom_mouse_cursor(ImageTexture.create_from_image(second), Input.CURSOR_HELP, Vector2(1, 1))
	# 7. Set, then cleared before the read-back arrives: no cursor for the shape.
	Input.set_custom_mouse_cursor(ImageTexture.create_from_image(red), Input.CURSOR_BUSY, Vector2(1, 1))
	Input.set_custom_mouse_cursor(null, Input.CURSOR_BUSY)
	print("CURSOR started")

func _process(_delta: float) -> void:
	frames += 1
	# Long enough for a read-back on a loaded machine; the shapes are then read through the canvas.
	if frames == 300:
		var names := {
			"arrow": DisplayServer.CURSOR_ARROW, "pointing_hand": DisplayServer.CURSOR_POINTING_HAND, "cross": DisplayServer.CURSOR_CROSS,
			"move": DisplayServer.CURSOR_MOVE, "wait": DisplayServer.CURSOR_WAIT, "help": DisplayServer.CURSOR_HELP, "busy": DisplayServer.CURSOR_BUSY,
		}
		JavaScriptBridge.eval("window.__cursorCss = {}")
		for shape_name: String in names:
			DisplayServer.cursor_set_shape(names[shape_name])
			JavaScriptBridge.eval("window.__cursorCss['%s'] = document.getElementById('canvas').style.cursor" % shape_name)
		JavaScriptBridge.eval("window.__cursorDone = true")
		print("CURSOR done")
