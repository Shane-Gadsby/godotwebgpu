extends Node

# Runs in the exported game: loads every fixture texture and checks it loaded with the right size and colours.
# Prints one RESULT line per texture and quits with 0 only when all of them pass.

const TOLERANCE := 0.04

var failed := false


func _report(name: String, ok: bool, detail: String) -> void:
	print("RESULT %s %s %s" % ["PASS" if ok else "FAIL", name, detail])
	if not ok:
		failed = true


func _close(a: Color, b: Color, tolerance := TOLERANCE) -> bool:
	return absf(a.r - b.r) <= tolerance and absf(a.g - b.g) <= tolerance and absf(a.b - b.b) <= tolerance


func _check_image(name: String, img: Image, at: Vector2i, want: Color, tolerance := TOLERANCE) -> void:
	if img == null or img.is_empty():
		_report(name, false, "no image data")
		return
	if img.is_compressed():
		img.decompress()
	var got := img.get_pixelv(at)
	_report(name, _close(got, want, tolerance), "pixel %s = %s, want %s (format %s)" % [at, got, want, img.get_format()])


func _ready() -> void:
	var tex: Texture2D = load("res://tex2d.png")
	if tex == null:
		_report("tex2d", false, "did not load")
	else:
		_report("tex2d_size", tex.get_size() == Vector2(64, 64), "size %s" % tex.get_size())
		_check_image("tex2d", tex.get_image(), Vector2i(10, 10), Color(1, 0, 0))

	var nrm: Texture2D = load("res://normal.png")
	if nrm == null:
		_report("normal", false, "did not load")
	else:
		# A normal map keeps only X and Y (RG); the shader rebuilds Z.
		var img := nrm.get_image()
		if img != null and img.is_compressed():
			img.decompress()
		var got := img.get_pixel(5, 5) if img != null else Color()
		_report("normal", img != null and absf(got.r - 0.5) <= TOLERANCE and absf(got.g - 0.75) <= TOLERANCE, "pixel = %s, want r 0.5 g 0.75" % got)

	var hdr: Texture2D = load("res://hdr.exr")
	if hdr == null:
		_report("hdr", false, "did not load")
	else:
		# BC6H keeps about 3 significant bits less than half floats: compare relative to the value.
		var img := hdr.get_image()
		if img != null and img.is_compressed():
			img.decompress()
		var got := img.get_pixel(5, 5) if img != null else Color()
		_report("hdr", img != null and absf(got.r - 4.0) < 0.2 and absf(got.g - 2.0) < 0.1 and absf(got.b - 0.5) < 0.05, "pixel = %s, want (4, 2, 0.5)" % got)

	var arr: Texture2DArray = load("res://array.png")
	if arr == null:
		_report("array", false, "did not load")
	else:
		_report("array_layers", arr.get_layers() == 2, "layers %d" % arr.get_layers())
		if arr.get_layers() == 2:
			_check_image("array_layer0", arr.get_layer_data(0), Vector2i(5, 5), Color(0, 1, 0))
			_check_image("array_layer1", arr.get_layer_data(1), Vector2i(5, 5), Color(0, 0, 1))

	var cube: Cubemap = load("res://cube.png")
	if cube == null:
		_report("cube", false, "did not load")
	else:
		_report("cube_layers", cube.get_layers() == 6, "layers %d" % cube.get_layers())
		if cube.get_layers() == 6:
			_check_image("cube_face0", cube.get_layer_data(0), Vector2i(5, 5), Color(1, 1, 1))
			_check_image("cube_face5", cube.get_layer_data(5), Vector2i(5, 5), Color(1, 0, 0))

	var t3d: Texture3D = load("res://tex3d.png")
	if t3d == null:
		_report("tex3d", false, "did not load")
	else:
		_report("tex3d_depth", t3d.get_depth() == 2, "depth %d" % t3d.get_depth())
		var data := t3d.get_data()
		if data.size() >= 2:
			_check_image("tex3d_slice0", data[0], Vector2i(5, 5), Color(0, 0, 1))
			_check_image("tex3d_slice1", data[1], Vector2i(5, 5), Color(0, 1, 0))
		else:
			_report("tex3d_data", false, "%d slices of data" % data.size())

	print("RESULT DONE %s" % ("FAIL" if failed else "PASS"))
	get_tree().quit(1 if failed else 0)
