extends SceneTree

# compare.gd <compatibility folder> <forward+ folder>: each case must match Forward+, and must differ from its control, so
# that a renderer that draws no projector (or size, or row) at all fails. Differences are mean absolute, of 255.

# Per case: the most it may differ from Forward+, and the least it must differ from its control. Forward+ only projects
# with shadows on, so the unshadowed projector cases are held against its shadowed pictures (a block's shadow apart).
const LIMITS := {
	"spot": [2.0, 6.0],
	"spot_shadow": [3.0, 6.0],
	"omni": [6.0, 10.0],
	"omni_shadow": [4.0, 10.0],
	"spec": [2.0, 0.3],
	"rows": [3.0, 4.0],
	"decal": [2.0, 0.5],
}


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	var failed := false
	for case_name: String in LIMITS:
		var mine := Image.load_from_file(args[0].path_join(case_name + ".png"))
		var reference_name := case_name + ("_shadow" if case_name in ["spot", "omni"] else "")
		var reference := Image.load_from_file(args[1].path_join(reference_name + ".png"))
		var control := Image.load_from_file(args[0].path_join(case_name + "_off.png"))
		var control_reference := Image.load_from_file(args[1].path_join(case_name + "_off.png"))
		var parity := _difference(mine, reference)
		var effect := _difference(mine, control)
		var ok: bool = parity <= LIMITS[case_name][0] and effect >= LIMITS[case_name][1]
		failed = failed or not ok
		print("%s %-12s from forward_plus %6.2f (at most %.1f; its control %6.2f, forward_plus changes by %6.2f), from its control %6.2f (at least %.1f)" % [
				"ok  " if ok else "FAIL", case_name, parity, LIMITS[case_name][0], _difference(control, control_reference),
				_difference(reference, control_reference), effect, LIMITS[case_name][1]])
	quit(1 if failed else 0)


func _difference(a: Image, b: Image) -> float:
	var total := 0.0
	for y in a.get_height():
		for x in a.get_width():
			var p := a.get_pixel(x, y)
			var q := b.get_pixel(x, y)
			total += absf(p.r - q.r) + absf(p.g - q.g) + absf(p.b - q.b)
	return total * 255.0 / (3.0 * a.get_width() * a.get_height())
