extends SceneTree
# Root mean square difference of two PNGs, as a fraction of full scale: compare.gd -- a.png b.png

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
	for i in da.size():
		var d := float(da[i]) - float(db[i])
		sum += d * d
	print("VGCOMPARE rmse=%.5f" % (sqrt(sum / da.size()) / 255.0))
	quit()
