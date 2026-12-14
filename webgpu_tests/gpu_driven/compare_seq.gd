extends SceneTree
# Frame by frame difference of two sequences of PNGs (main.gd's seq=dir): compare_seq.gd -- dir_a dir_b [count]
# Prints one line, "GDSEQ frames=N differing=D max=R mean=R worst=F", the root mean square differences being fractions of
# full scale, and with "diff=dir" writes each frame's difference, amplified 8 times, as dir/dNNNN.png.

func _init() -> void:
	var args := OS.get_cmdline_user_args()
	var dir_a: String = args[0]
	var dir_b: String = args[1]
	var count := int(args[2]) if args.size() > 2 and not args[2].begins_with("diff=") else 1000000
	var diff_dir := ""
	for a in args:
		if a.begins_with("diff="):
			diff_dir = a.substr(5)
	var differing := 0
	var frames := 0
	var worst := 0.0
	var worst_frame := 0
	var total := 0.0
	var list := PackedStringArray()
	for f in range(1, count + 1):
		var name := "f%04d.png" % f
		if not FileAccess.file_exists(dir_a.path_join(name)) or not FileAccess.file_exists(dir_b.path_join(name)):
			break
		var a := Image.load_from_file(dir_a.path_join(name))
		var b := Image.load_from_file(dir_b.path_join(name))
		a.convert(Image.FORMAT_RGB8)
		b.convert(Image.FORMAT_RGB8)
		var da := a.get_data()
		var db := b.get_data()
		var sum := 0.0
		var amplified := PackedByteArray()
		if diff_dir != "":
			amplified.resize(da.size())
		for i in da.size():
			var d := float(da[i]) - float(db[i])
			sum += d * d
			if diff_dir != "":
				amplified[i] = clampi(int(absf(d) * 8.0), 0, 255)
		var rmse := sqrt(sum / da.size()) / 255.0
		frames += 1
		total += rmse
		if rmse > 0.0:
			differing += 1
		if rmse > worst:
			worst = rmse
			worst_frame = f
		list.append("%.5f" % rmse)
		if diff_dir != "":
			DirAccess.make_dir_recursive_absolute(diff_dir)
			Image.create_from_data(a.get_width(), a.get_height(), false, Image.FORMAT_RGB8, amplified).save_png(diff_dir.path_join(name.replace("f", "d")))
	print("GDSEQ frames=%d differing=%d max=%.5f mean=%.6f worst=%d" % [frames, differing, worst, total / maxf(frames, 1), worst_frame])
	print("GDSEQLIST ", ",".join(list))
	quit()
