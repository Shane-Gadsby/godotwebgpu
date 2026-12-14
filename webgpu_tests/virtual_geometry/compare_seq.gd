extends SceneTree
# Compares two folders of numbered PNGs (the frames of two runs of the same flight), frame by frame: compare_seq.gd -- dir_a dir_b
# Prints each frame's RMSE and worst block (see compare.gd) and, last, the worst of each: VGSEQ frames=N rmse_max=.. block_max=..

func _init() -> void:
	var paths := OS.get_cmdline_user_args()
	var names := DirAccess.get_files_at(paths[0])
	names.sort()
	var rmse_max := 0.0
	var block_max := 0.0
	var frames := 0
	for n in names:
		if not n.ends_with(".png"):
			continue
		var a := Image.load_from_file(paths[0] + "/" + n)
		var b := Image.load_from_file(paths[1] + "/" + n)
		if a == null or b == null or a.get_size() != b.get_size():
			print("VGSEQ error ", n)
			quit(1)
			return
		a.convert(Image.FORMAT_RGB8)
		b.convert(Image.FORMAT_RGB8)
		var da := a.get_data()
		var db := b.get_data()
		var w := a.get_width()
		var bw := maxi(w / 16, 1)
		var bh := maxi(a.get_height() / 16, 1)
		var blocks := {}
		var sum := 0.0
		for i in da.size():
			var d := float(da[i]) - float(db[i])
			sum += d * d
			var key := (((i / 3) / w) / bh) * 64 + (((i / 3) % w) / bw)
			blocks[key] = blocks.get(key, 0.0) + d * d
		var rmse := sqrt(sum / da.size()) / 255.0
		var worst := 0.0
		for key in blocks:
			worst = maxf(worst, sqrt(blocks[key] / (bw * bh * 3)) / 255.0)
		print("VGSEQ %s rmse=%.5f block=%.5f" % [n, rmse, worst])
		rmse_max = maxf(rmse_max, rmse)
		block_max = maxf(block_max, worst)
		frames += 1
	print("VGSEQ frames=%d rmse_max=%.5f block_max=%.5f" % [frames, rmse_max, block_max])
	quit()
