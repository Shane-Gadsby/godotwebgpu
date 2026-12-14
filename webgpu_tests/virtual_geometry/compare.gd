extends SceneTree
# Root mean square difference of two PNGs, as a fraction of full scale, and the worst 80 x 45 pixel block of it (a hole in
# a mesh is one block that is wrong, which the whole picture's figure can hide): compare.gd -- a.png b.png

func _init() -> void:
	var paths := OS.get_cmdline_user_args()
	var a := Image.load_from_file(paths[0])
	var b := Image.load_from_file(paths[1])
	if a == null or b == null or a.get_size() != b.get_size():
		print("VGCOMPARE error")
		quit(1)
		return
	a.convert(Image.FORMAT_RGB8)
	b.convert(Image.FORMAT_RGB8)
	var da := a.get_data()
	var db := b.get_data()
	var sum := 0.0
	var w := a.get_width()
	var h := a.get_height()
	var bw := maxi(w / 16, 1)
	var bh := maxi(h / 16, 1)
	var blocks := {}
	for i in da.size():
		var d := float(da[i]) - float(db[i])
		sum += d * d
		var px := (i / 3) % w
		var py := (i / 3) / w
		var key := (py / bh) * 64 + (px / bw)
		blocks[key] = blocks.get(key, 0.0) + d * d
	var worst := 0.0
	for key in blocks:
		worst = maxf(worst, sqrt(blocks[key] / (bw * bh * 3)) / 255.0)
	print("VGCOMPARE rmse=%.5f blockmax=%.5f" % [sqrt(sum / da.size()) / 255.0, worst])
	quit()
