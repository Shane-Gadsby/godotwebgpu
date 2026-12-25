extends SceneTree

# Compares how much of each object shows: <compat dir> <forward+ dir>. Forward+ blends in linear light and
# Compatibility on the sRGB target, so a white object on black covering a fraction f reads as srgb(f) there and as f
# here: the fraction is what must match.


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	var failures := 0
	var faded := 0
	for shot in ["fade", "fade_again"]:
		var probes: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(args[1].path_join(shot + ".json")))
		var compat := Image.load_from_file(args[0].path_join(shot + ".png"))
		var forward := Image.load_from_file(args[1].path_join(shot + ".png"))
		for name: String in probes:
			var x := int(probes[name][0])
			var y := int(probes[name][1])
			var here := compat.get_pixel(x, y).r
			var there := forward.get_pixel(x, y).srgb_to_linear().r
			if there > 0.05 and there < 0.95:
				faded += 1
			if absf(here - there) > 0.02:
				failures += 1
				print("FAIL %s %s: Compatibility shows %.3f, Forward+ %.3f" % [shot, name, here, there])
	var points: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(args[1].path_join("shadow.json")))
	var shadowed := {}
	for i in 2:
		var picture := Image.load_from_file(args[i].path_join("shadow.png"))
		var lit := picture.get_pixel(int(points.lit[0]), int(points.lit[1])).r
		for name in ["shadow_opaque", "shadow_scissor"]:
			shadowed[[i, name]] = picture.get_pixel(int(points[name][0]), int(points[name][1])).r < lit * 0.6
	for name in ["shadow_opaque", "shadow_scissor"]:
		if shadowed[[0, name]] != shadowed[[1, name]]:
			failures += 1
			print("FAIL %s: shadowed here %s, in Forward+ %s" % [name, shadowed[[0, name]], shadowed[[1, name]]])
	if not (shadowed[[1, "shadow_opaque"]] and not shadowed[[1, "shadow_scissor"]]) or faded < 30:
		failures += 1
		print("FAIL the Forward+ reference is not what the fixture expects (%d partly shown)" % faded)
	print("%s: %d failures, %d partly shown" % ["FAIL" if failures else "OK", failures, faded])
	quit(1 if failures else 0)
