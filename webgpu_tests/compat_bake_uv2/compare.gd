extends SceneTree

# Compares the images render.gd baked in Compatibility with the Forward+ ones: <script> -- <compat dir> <forward+ dir>.

const CASES := ["standard", "shader_override", "box"]
const NAMES := ["albedo", "normal", "orm", "emission"]
# Largest difference of a channel that still counts as the same: a few steps of an 8-bit image.
const LIMIT := 0.03
# Share of the pixels inside the UV2 charts that may differ more.
const UNLIKE_SHARE := 0.02
# The two APIs rasterise the edges of the charts a pixel apart, so values are compared inside them only (pixels with
# the pixels two around it drawn by both), and coverage may differ by this share of the image.
const COVERAGE_SHARE := 0.05


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	var failed := false
	for case: String in CASES:
		for name: String in NAMES:
			var file := "%s_%s.bin" % [case, name]
			var ours := _load(args[0].path_join(file))
			var theirs := _load(args[1].path_join(file))
			if ours.is_empty() or theirs.is_empty() or ours.size() != theirs.size():
				print("FAIL %s %s: missing, or of another size" % [case, name])
				failed = true
				continue
			var unlike := 0
			var total := 0.0
			var both := 0
			var one_only := 0
			var inside := _inside(ours, theirs, _width(args[0].path_join(file)))
			for i in range(0, ours.size(), 4):
				var a := Color(ours[i], ours[i + 1], ours[i + 2], ours[i + 3])
				var b := Color(theirs[i], theirs[i + 1], theirs[i + 2], theirs[i + 3])
				var drawn_a := a != Color(0, 0, 0, 0)
				var drawn_b := b != Color(0, 0, 0, 0)
				if drawn_a != drawn_b:
					one_only += 1
				if inside[i / 4] == 0:
					continue
				both += 1
				if name == "normal":
					# Forward+ stores a best-fit normal, shorter than 1: compare the directions.
					a = _unit(a)
					b = _unit(b)
				var difference := maxf(maxf(absf(a.r - b.r), absf(a.g - b.g)), maxf(absf(a.b - b.b), absf(a.a - b.a)))
				total += difference
				if difference > LIMIT:
					unlike += 1
			var pixels := ours.size() / 4
			# An image that is all zeros in both would pass while proving nothing.
			var ok := both > pixels / 4 and unlike <= UNLIKE_SHARE * both and one_only <= COVERAGE_SHARE * pixels
			failed = failed or not ok
			print("%s %s %s: %.4f of pixels unlike, mean difference %.4f, %.4f drawn by one renderer only" % [
					"ok  " if ok else "FAIL", case, name, float(unlike) / maxi(both, 1), total / maxi(both, 1),
					float(one_only) / pixels])
	print("FAIL" if failed else "OK: Compatibility bakes what Forward+ bakes")
	quit(1 if failed else 0)


func _load(path: String) -> PackedFloat32Array:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		return PackedFloat32Array()
	file.get_32()
	file.get_32()
	return file.get_buffer(file.get_length() - 8).to_float32_array()


func _unit(encoded: Color) -> Color:
	var normal := Vector3(encoded.r * 2.0 - 1.0, encoded.g * 2.0 - 1.0, encoded.b * 2.0 - 1.0).normalized()
	return Color(normal.x * 0.5 + 0.5, normal.y * 0.5 + 0.5, normal.z * 0.5 + 0.5, encoded.a)


func _width(path: String) -> int:
	return FileAccess.open(path, FileAccess.READ).get_32()


func _inside(a: PackedFloat32Array, b: PackedFloat32Array, width: int) -> PackedByteArray:
	var drawn := PackedByteArray()
	for i in range(0, a.size(), 4):
		var ours := a[i] != 0.0 or a[i + 1] != 0.0 or a[i + 2] != 0.0 or a[i + 3] != 0.0
		var theirs := b[i] != 0.0 or b[i + 1] != 0.0 or b[i + 2] != 0.0 or b[i + 3] != 0.0
		drawn.push_back(int(ours and theirs))
	var height := drawn.size() / width
	var inside := PackedByteArray()
	inside.resize(drawn.size())
	for y in height:
		for x in width:
			var all := 1
			for dy in range(-2, 3):
				for dx in range(-2, 3):
					var nx := clampi(x + dx, 0, width - 1)
					var ny := clampi(y + dy, 0, height - 1)
					all &= drawn[ny * width + nx]
			inside[y * width + x] = all
	return inside
