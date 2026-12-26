extends SceneTree
# Compares Compatibility's pictures with Forward+'s, strip by strip; see run.sh. Arguments: the two folders.

# Not "linear": it reads level 0 between texels, where the two filter in different colour spaces.
const MODES := ["none", "nearest", "linear_mipmap", "nearest_mipmap", "default", "mixed", "repeat", "glow", "msaa"]
const STRIPS := 8
# Mean difference of a strip, in 8-bit steps.
const TOLERANCE := 3.0


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	var failures := 0
	for mode: String in MODES:
		var a := Image.load_from_file(args[0].path_join(mode + ".png"))
		var b := Image.load_from_file(args[1].path_join(mode + ".png"))
		var line := "%-15s" % mode
		var worst := 0.0
		for strip in STRIPS:
			var total := 0.0
			var count := 0
			var from := strip * a.get_width() / STRIPS
			for x in range(from + 2, from + a.get_width() / STRIPS - 2, 3):
				for y in range(1, a.get_height(), 3):
					var p := a.get_pixel(x, y)
					var q := b.get_pixel(x, y)
					total += (absf(p.r - q.r) + absf(p.g - q.g) + absf(p.b - q.b)) / 3.0
					count += 1
			var mean := 255.0 * total / count
			worst = maxf(worst, mean)
			line += " %6.2f" % mean
		var ok := worst <= TOLERANCE
		failures += 0 if ok else 1
		print(line, "  ", "ok" if ok else "FAIL")

	# Half way between two texels, filter_linear blends them and filter_nearest does not.
	var linear := Image.load_from_file(args[0].path_join("linear_between.png"))
	var nearest := Image.load_from_file(args[0].path_join("nearest_between.png"))
	var blended := 0
	for x in range(0, linear.get_width() / STRIPS, 3):
		for y in range(1, linear.get_height(), 3):
			blended += 1 if absf(linear.get_pixel(x, y).r - nearest.get_pixel(x, y).r) > 0.2 else 0
	print("texels filter_linear blends and filter_nearest does not: ", blended, "  ", "ok" if blended > 500 else "FAIL")
	failures += 0 if blended > 500 else 1

	# A mipmapped copy is a third larger; readers that take no level must not pay for one.
	var memory: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(args[0].path_join("memory.json")))
	var plain: float = memory["nearest"]
	var extra: float = memory["linear_mipmap"] - plain
	var level_zero := 960 * 540 * 4
	var checks := {
		"a filter_linear reader allocates no levels": memory["linear"] == plain,
		"a reader of levels allocates them (%.0f bytes, level 0 is %d)" % [extra, level_zero]: extra > level_zero * 0.3 and extra < level_zero * 0.4,
	}
	for check: String in checks:
		print(check, "  ", "ok" if checks[check] else "FAIL")
		failures += 0 if checks[check] else 1
	print("gl_screen_texture: ", "passed" if failures == 0 else "%d FAILED" % failures)
	quit(1 if failures else 0)
