extends SceneTree

# Writes height.exr (RF, 0..1) and the four layer textures.
func _init():
	var n := 2049
	var noise := FastNoiseLite.new()
	noise.noise_type = FastNoiseLite.TYPE_SIMPLEX_SMOOTH
	noise.fractal_type = FastNoiseLite.FRACTAL_FBM
	noise.fractal_octaves = 7
	noise.frequency = 0.0009
	noise.seed = 7
	var ridge := FastNoiseLite.new()
	ridge.noise_type = FastNoiseLite.TYPE_SIMPLEX_SMOOTH
	ridge.fractal_type = FastNoiseLite.FRACTAL_RIDGED
	ridge.fractal_octaves = 5
	ridge.frequency = 0.0014
	ridge.seed = 3
	var data := PackedFloat32Array()
	data.resize(n * n)
	var t0 := Time.get_ticks_msec()
	for y in n:
		for x in n:
			var a := noise.get_noise_2d(x, y) * 0.5 + 0.5
			var r := ridge.get_noise_2d(x, y) * 0.5 + 0.5
			var h := a * 0.55 + r * r * 0.55
			h = pow(clampf(h, 0.0, 1.0), 1.35)
			data[y * n + x] = h
	print("height generated in ", Time.get_ticks_msec() - t0, " ms")
	var img := Image.create_from_data(n, n, false, Image.FORMAT_RF, data.to_byte_array())
	img.save_exr("res://height.exr", true)

	_layer("grass", Color(0.10, 0.24, 0.05), Color(0.42, 0.55, 0.16), 0.11)
	_layer("rock", Color(0.20, 0.18, 0.17), Color(0.62, 0.58, 0.52), 0.05)
	_layer("sand", Color(0.55, 0.44, 0.27), Color(0.85, 0.74, 0.52), 0.14)
	_layer("snow", Color(0.85, 0.88, 0.92), Color(0.97, 0.98, 1.0), 0.06)
	quit()

func _layer(name: String, c0: Color, c1: Color, freq: float):
	var s := 512
	var nz := FastNoiseLite.new()
	nz.frequency = freq
	nz.fractal_octaves = 5
	nz.noise_type = FastNoiseLite.TYPE_SIMPLEX_SMOOTH
	var nz2 := FastNoiseLite.new()
	nz2.frequency = freq * 6.0
	nz2.seed = 11
	var img := Image.create(s, s, false, Image.FORMAT_RGBA8)
	var hmap := Image.create(s, s, false, Image.FORMAT_L8)
	for y in s:
		for x in s:
			# Wrap by blending the opposite edges so the tile repeats.
			var v := _tile(nz, x, y, s) * 0.7 + _tile(nz2, x, y, s) * 0.3
			var k := clampf(v * 1.6 * 0.5 + 0.5, 0.0, 1.0)
			img.set_pixel(x, y, c0.lerp(c1, k))
			hmap.set_pixel(x, y, Color(k, k, k))
	img.save_png("res://%s_albedo.png" % name)
	hmap.save_png("res://%s_height.png" % name)
	var nm := hmap.duplicate()
	nm.bump_map_to_normal_map(14.0)
	nm.save_png("res://%s_normal.png" % name)

func _tile(n: FastNoiseLite, x: int, y: int, s: int) -> float:
	var fx := float(x) / s
	var fy := float(y) / s
	var a := n.get_noise_2d(x, y)
	var b := n.get_noise_2d(x - s, y)
	var c := n.get_noise_2d(x, y - s)
	var d := n.get_noise_2d(x - s, y - s)
	return lerpf(lerpf(a, b, fx), lerpf(c, d, fx), fy)
