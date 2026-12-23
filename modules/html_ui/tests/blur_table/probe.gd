# The variance (px^2) of each mip level of the back buffer, as the painter's filter shader reads it (task 619). A hard edge (white left of
# x = 1024, black right of it) is drawn, a full-window rectangle then shows a mip level of the screen texture through textureLod() with the
# sampler the filter shader uses (filter_linear_mipmap), and the edge's slope is read from the picture: for a Gaussian edge the slope
# is the Gaussian, so its variance is the variance the level adds. This is the way the tables in paint/canvas_painter.cpp
# (_filter_lod_variances) were measured; run.sh compares them with what this prints, for each renderer.
#
#   godot --path tests/blur_table --rendering-method <forward_plus|mobile|gl_compatibility> -s res://probe.gd [-- --out <folder>]
#
# With --out the 256 px around the edge of every level is saved there as level_<n>.png.
#
# Prints one line per level: `blur_table: <level> <variance>`, then `blur_table: done`.
extends SceneTree

const EDGE := 1024
const LEVELS := 8

func _initialize() -> void:
	_run()

func _run() -> void:
	var out_dir := ""
	var args := OS.get_cmdline_user_args()
	if args.size() >= 2 and args[0] == "--out":
		out_dir = args[1]
		DirAccess.make_dir_recursive_absolute(out_dir)
	var black := ColorRect.new()
	black.color = Color.BLACK
	black.size = Vector2(2048, 64)
	root.add_child(black)
	var white := ColorRect.new()
	white.color = Color.WHITE
	white.size = Vector2(EDGE, 64)
	root.add_child(white)
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\nuniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_linear_mipmap;\nuniform float lod = 0.0;\nvoid fragment() { COLOR = vec4(textureLod(screen_texture, SCREEN_UV, lod).rgb, 1.0); }\n"
	var mat := ShaderMaterial.new()
	mat.shader = shader
	var view := ColorRect.new()
	view.size = Vector2(2048, 64)
	view.material = mat
	root.add_child(view)
	for level in LEVELS:
		mat.set_shader_parameter("lod", float(level))
		for k in 4:
			await process_frame
		var img := root.get_texture().get_image()
		print("blur_table: ", level, " ", _variance(img))
		if not out_dir.is_empty():
			img.get_region(Rect2i(EDGE - 128, 0, 256, 64)).save_png("%s/level_%d.png" % [out_dir, level])
	print("blur_table: done")
	quit()

# The variance of the edge's slope along the middle row: the white-to-black drop between neighbouring pixels is the weight at that x.
func _variance(img: Image) -> float:
	var y := img.get_height() / 2
	var total := 0.0
	var mean := 0.0
	var drops := PackedFloat32Array()
	drops.resize(img.get_width())
	for x in range(1, img.get_width()):
		var d: float = img.get_pixel(x - 1, y).r - img.get_pixel(x, y).r
		drops[x] = d
		total += d
		mean += d * x
	if total <= 0.0:
		return 0.0
	mean /= total
	var v := 0.0
	for x in range(1, img.get_width()):
		v += drops[x] * (x - mean) * (x - mean)
	return v / total
