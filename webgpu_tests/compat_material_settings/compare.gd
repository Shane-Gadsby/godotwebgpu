extends SceneTree

# Compares the Compatibility pictures of render.gd with the Forward+ ones: <script> -- <compat dir> <forward+ dir>.

var compat: String
var reference: String
var failed := false


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	compat = args[0]
	reference = args[1]

	# Alpha hash: a stipple of the same pixels, not a solid quad.
	for case: String in ["hash", "hash_instances"]:
		var ours := _values(compat, case)
		var theirs := _values(reference, case)
		_check(case + " coverage", _mean(ours), _mean(theirs), 0.02)
		# Not the very same pixels: OpenGL and Vulkan compilers round the hash's large sine arguments differently. The
		# cells are the same, so far fewer differ than between two unrelated stipples (half) or a stipple and a solid.
		_check(case + " pixels unlike Forward+", _unlike(ours, theirs, 0.1), 0.0, 0.3)
	# Two instances of one mesh, 128 pixels apart: the hash is taken in object space, so their stipples are alike.
	var pair := Image.load_from_file(compat.path_join("hash_instances.png"))
	var left := pair.get_region(Rect2i(0, 0, 128, 256))
	var right := pair.get_region(Rect2i(128, 0, 128, 256))
	var unlike := 0
	for y in 256:
		for x in 128:
			if absf(left.get_pixel(x, y).r - right.get_pixel(x, y).r) > 0.1:
				unlike += 1
	_check("hash stipple unlike between two instances", unlike / 32768.0, 0.0, 0.02)
	# Alpha antialiasing. Compatibility blends in sRGB space, so Forward+ is made linear first.
	for case: String in ["scissor_a2c", "scissor_a2one", "hash_a2c"]:
		for suffix: String in ["", "_msaa"]:
			var ours := _values(compat, case + suffix)
			var theirs := _values(reference, case + suffix, not (case == "hash_a2c" and suffix == ""))
			_check(case + suffix + " mean", _mean(ours), _mean(theirs), 0.02)
			# The hashed one has the rounding differences above as well.
			_check(case + suffix + " pixels unlike Forward+", _unlike(ours, theirs, 0.15), 0.0, 0.15 if case == "hash_a2c" else 0.04)
	_check("a2c_depth centre", _values(compat, "a2c_depth")[256 * 128 + 128], _values(reference, "a2c_depth", true)[256 * 128 + 128], 0.02)
	# Shadows: the floor pixels a shadow darkens.
	for case: String in ["shadow_hash", "shadow_a2c"]:
		_check(case + " shadowed share", _dark(_values(compat, case)), _dark(_values(reference, case)), 0.04)
	# Roughness limiter: what it changes, and how far the result is from Forward+.
	var on := _values(compat, "rough_on")
	var off := _values(compat, "rough_off")
	var change := _difference(on, off)
	var reference_change := _difference(_values(reference, "rough_on"), _values(reference, "rough_off"))
	_check("roughness limiter change", change, reference_change, maxf(reference_change * 0.5, 0.001))

	print("FAIL" if failed else "OK: Compatibility draws the material settings as Forward+ does")
	quit(1 if failed else 0)


func _check(what: String, value: float, expected: float, tolerance: float) -> void:
	var ok := absf(value - expected) <= tolerance
	failed = failed or not ok
	print("%s %s: %.4f, Forward+ %.4f (within %.4f)" % ["ok  " if ok else "FAIL", what, value, expected, tolerance])


func _values(dir: String, case: String, linearize := false) -> PackedFloat32Array:
	var image := Image.load_from_file(dir.path_join(case + ".png"))
	var values := PackedFloat32Array()
	for y in image.get_height():
		for x in image.get_width():
			var colour := image.get_pixel(x, y)
			values.push_back(colour.srgb_to_linear().r if linearize else colour.get_luminance())
	return values


func _mean(values: PackedFloat32Array) -> float:
	var total := 0.0
	for value in values:
		total += value
	return total / values.size()


func _difference(a: PackedFloat32Array, b: PackedFloat32Array) -> float:
	var total := 0.0
	for i in a.size():
		total += absf(a[i] - b[i])
	return total / a.size()


func _unlike(a: PackedFloat32Array, b: PackedFloat32Array, limit: float) -> float:
	var count := 0
	for i in a.size():
		if absf(a[i] - b[i]) > limit:
			count += 1
	return float(count) / a.size()


# Share of the lit floor's pixels below half its brightest value.
func _dark(values: PackedFloat32Array) -> float:
	var top := 0.0
	for value in values:
		top = maxf(top, value)
	var count := 0
	var floor_pixels := 0
	for value in values:
		if value > 0.02:
			floor_pixels += 1
			if value < top * 0.7:
				count += 1
	return float(count) / maxi(floor_pixels, 1)
