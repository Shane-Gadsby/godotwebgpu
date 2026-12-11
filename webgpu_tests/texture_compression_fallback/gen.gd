extends SceneTree

# Writes the fixture's source images. Each one is a few flat colours, so block compression keeps them almost exactly
# and check.gd can compare pixels with a small tolerance.


func _flat(w: int, h: int, fmt: Image.Format, colors: Array) -> Image:
	# Splits the image into len(colors) horizontal bands, one colour each (the slices of a layered texture).
	var img := Image.create_empty(w, h, false, fmt)
	var band := h / colors.size()
	for i in colors.size():
		img.fill_rect(Rect2i(0, i * band, w, band), colors[i])
	return img


func _init() -> void:
	var red := Color(1, 0, 0)
	var green := Color(0, 1, 0)
	var blue := Color(0, 0, 1)
	var white := Color(1, 1, 1)
	var normal := Color(0.5, 0.75, 1)

	_flat(64, 64, Image.FORMAT_RGBA8, [red]).save_png("res://tex2d.png")
	_flat(64, 64, Image.FORMAT_RGBA8, [normal]).save_png("res://normal.png")
	_flat(64, 64, Image.FORMAT_RGBAH, [Color(4, 2, 0.5)]).save_exr("res://hdr.exr")
	_flat(64, 128, Image.FORMAT_RGBA8, [green, blue]).save_png("res://array.png")
	# Cubemap, 3x2 arrangement: one 64 px face per cell, a colour per row.
	_flat(192, 128, Image.FORMAT_RGBA8, [white, red]).save_png("res://cube.png")
	_flat(64, 128, Image.FORMAT_RGBA8, [blue, green]).save_png("res://tex3d.png")
	quit(0)
