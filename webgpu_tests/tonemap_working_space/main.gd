extends Node3D
## The Custom tonemapper's ACEScg working space (Environment.tonemap_custom_working_space, board task 1097): reads the
## tonemapped frame of a flat background back from an HDR viewport, for a ramp of saturated and neutral scene colours from
## 0.01 to 1000, and compares each with a model of the chain written from the same public sources as the shader (the ACES
## reference implementation's matrices, glow module, red modifier and saturation factors). Differences are CIE76 dE of the linear sRGB output.
##
##   godot --path . [--rendering-method mobile|gl_compatibility] -- [--out=<file>] [--working-space=rec709]
##
## --working-space=rec709 leaves the Environment at its default against the same ACEScg model: the checks must FAIL
## (run.sh asserts that, so a pass means something). Prints "TWS <PASS|FAIL> ..." lines and ends with
## "TWS DONE failures=<n>"; <file> gets one "r g b  out_r out_g out_b" line per colour.

const LEVELS := [0.01, 0.03, 0.1, 0.18, 0.3, 0.6, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0, 128.0, 256.0, 1000.0]
const COLOURS := [
	Vector3(1, 1, 1), Vector3(1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, 1), Vector3(1, 1, 0), Vector3(0, 1, 1),
	Vector3(1, 0, 1), Vector3(1, 0.5, 0.1), Vector3(1, 0.05, 0.02), Vector3(0.05, 0.25, 1), Vector3(0.1, 1, 0.15),
	Vector3(1, 0.55, 0.1), Vector3(1, 1, 1) * 0.5, Vector3(0.6, 0.35, 0.25), Vector3(0.2, 0.3, 0.1), Vector3(0.3, 0.5, 0.9),
]
# The Custom curve's defaults.
const SLOPE := 0.88
const TOE := 0.55
const SHOULDER := 0.26
const BLACK_CLIP := 0.0
const WHITE_CLIP := 0.04
const HDR_KNEE := 0.5

# Row-major: each Vector3 is a row.
const SRGB_AP1 := [Vector3(0.6130974024, 0.3395231462, 0.0473794514), Vector3(0.0701937225, 0.9163538791, 0.0134523985), Vector3(0.0206155929, 0.1095697729, 0.8698146342)]
const AP1_SRGB := [Vector3(1.7050509927, -0.6217921207, -0.0832588720), Vector3(-0.1302564175, 1.1408047366, -0.0105483191), Vector3(-0.0240033568, -0.1289689761, 1.1529723329)]
const AP1_AP0 := [Vector3(0.6954522414, 0.1406786965, 0.1638690622), Vector3(0.0447945634, 0.8596711185, 0.0955343182), Vector3(-0.0055258826, 0.0040252103, 1.0015006723)]
const AP0_AP1 := [Vector3(1.4514393161, -0.2365107469, -0.2149285693), Vector3(-0.0765537734, 1.1762296998, -0.0996759264), Vector3(0.0083161484, -0.0060324498, 0.9977163014)]
const BLUE := [Vector3(0.9386393778, 0.0, 0.0613606221), Vector3(0.0, 0.8307941329, 0.1692058671), Vector3(0.0, 0.0, 1.0)]
const BLUE_INV := [Vector3(1.0653718815, 0.0, -0.0653718814), Vector3(0.0, 1.2036676240, -0.2036676240), Vector3(0.0, 0.0, 1.0)]
const AP1_Y := Vector3(0.2722287168, 0.6740817658, 0.0536895174)

var env: Environment
var max_value := 1.0
var out_file := ""
var failures := 0
var dump := PackedStringArray()


func _ready() -> void:
	var space := "acescg"
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_file = a.substr(6)
		elif a.begins_with("--working-space="):
			space = a.substr(16)
	var forced := OS.get_environment("GODOT_FORCE_OUTPUT_MAX_VALUE")
	max_value = maxf(1.0, forced.to_float()) if not forced.is_empty() else 1.0
	get_viewport().use_hdr_2d = true
	env = Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.tonemap_mode = Environment.TONE_MAPPER_CUSTOM
	if space != "rec709":
		env.tonemap_custom_working_space = Environment.TONEMAP_WORKING_SPACE_ACESCG
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var cam := Camera3D.new()
	cam.current = true
	add_child(cam)
	_run(space)


func _sample(c: Vector3) -> Vector3:
	# The background colour is sRGB; c is the scene-linear value.
	env.background_color = Color(c.x, c.y, c.z).linear_to_srgb()
	for i in 3:
		await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	var p := img.get_pixel(img.get_width() / 2, img.get_height() / 2)
	return Vector3(p.r, p.g, p.b)


func _mul(m: Array, v: Vector3) -> Vector3:
	return Vector3(m[0].dot(v), m[1].dot(v), m[2].dot(v))


func _tanh(v: float) -> float:
	var e := exp(2.0 * clampf(v, -10.0, 10.0))
	return (e - 1.0) / (e + 1.0)


func _log10(v: float) -> float:
	return log(v) / log(10.0)


func _curve(x: float) -> float:
	var ts := maxf(1.0 + BLACK_CLIP - TOE, 1e-4)
	var ss := maxf(1.0 + WHITE_CLIP - SHOULDER, 1e-4)
	var b := (0.18 - (1.0 - TOE)) / ts
	var l_toe := _log10(0.18) - ts / SLOPE * 0.5 * log((1.0 + b) / (1.0 - b))
	var a := (1.0 - TOE) / SLOPE - l_toe
	var l_shoulder := SHOULDER / SLOPE - a
	var lo := minf(l_toe, l_shoulder)
	var hi := maxf(l_toe, l_shoulder)
	var l := _log10(maxf(x, 1e-10))
	var line := SLOPE * (l + a)
	var toe_v := line if l >= l_toe else (1.0 - TOE) + ts * _tanh(SLOPE / ts * (l - l_toe))
	var sh_v := SHOULDER + ss * _tanh(SLOPE / ss * (l - l_shoulder)) if l > l_shoulder else line
	var t := clampf((l - lo) / maxf(hi - lo, 1e-6), 0.0, 1.0)
	var y := clampf(lerpf(toe_v, sh_v, t * t * (3.0 - 2.0 * t)), 0.0, 1.0)
	if max_value > 1.0 and y > HDR_KNEE:
		var u := (y - HDR_KNEE) / (1.0 - HDR_KNEE)
		var p0 := (1.0 - HDR_KNEE) / (max_value - HDR_KNEE)
		y = HDR_KNEE + (max_value - HDR_KNEE) * (3.0 * u * u - 2.0 * u * u * u + p0 * u * (1.0 - u) * (1.0 - 2.0 * u) - 3.0 * u * u * (1.0 - u))
	return y


func _saturation(c: Vector3) -> float:
	var hi := maxf(c.x, maxf(c.y, c.z))
	var lo := minf(c.x, minf(c.y, c.z))
	return (maxf(hi, 1e-10) - maxf(lo, 1e-10)) / maxf(hi, 1e-2)


func _glow(c: Vector3) -> Vector3:
	var chroma := sqrt(maxf(c.z * (c.z - c.y) + c.y * (c.y - c.x) + c.x * (c.x - c.z), 0.0))
	var yc := (c.x + c.y + c.z + 1.75 * chroma) / 3.0
	var x := (_saturation(c) - 0.4) / 0.2
	var t := maxf(1.0 - absf(x / 2.0), 0.0)
	var gain := 0.05 * (1.0 + signf(x) * (1.0 - t * t)) / 2.0
	if yc >= 2.0 * 0.08:
		gain = 0.0
	elif yc > 2.0 / 3.0 * 0.08:
		gain *= 0.08 / yc - 0.5
	return c * (1.0 + gain)


func _red_modifier(c: Vector3) -> Vector3:
	var x := 2.0 * c.x - c.y - c.z
	var y := sqrt(3.0) * (c.y - c.z)
	var hue := 0.0 if x == 0.0 and y == 0.0 else rad_to_deg(atan2(y, x))
	var k := (hue + 67.5) * 4.0 / 135.0
	if k <= 0.0 or k >= 4.0:
		return c
	var u := k - floorf(k)
	var basis := [u * u * u, -3.0 * u * u * u + 3.0 * u * u + 3.0 * u + 1.0, 3.0 * u * u * u - 6.0 * u * u + 4.0, pow(1.0 - u, 3.0)]
	c.x += basis[int(k)] / 6.0 * 1.5 * _saturation(c) * (0.03 - c.x) * (1.0 - 0.82)
	return c


func _model(c: Vector3, grade: Dictionary) -> Vector3:
	var ap1 := _mul(SRGB_AP1, c)
	ap1 = ap1.lerp(_mul(BLUE, ap1), grade.blue)
	var ap0 := _mul(AP1_AP0, ap1).maxf(0.0)
	if grade.glow:
		ap0 = _glow(ap0)
	if grade.red:
		ap0 = _red_modifier(ap0)
	ap1 = _mul(AP0_AP1, ap0).maxf(0.0)
	ap1 = (Vector3.ONE * ap1.dot(AP1_Y)).lerp(ap1, grade.pre).maxf(0.0)
	var y := Vector3(_curve(ap1.x), _curve(ap1.y), _curve(ap1.z))
	y = (Vector3.ONE * y.dot(AP1_Y)).lerp(y, grade.post).maxf(0.0)
	y = y.lerp(_mul(BLUE_INV, y), grade.blue)
	return _mul(AP1_SRGB, y).clamp(Vector3.ZERO, Vector3.ONE * max_value)


func _lab(c: Vector3) -> Vector3:
	var xyz := Vector3(c.dot(Vector3(0.4124, 0.3576, 0.1805)) / 0.95047, c.dot(Vector3(0.2126, 0.7152, 0.0722)), c.dot(Vector3(0.0193, 0.1192, 0.9505)) / 1.08883)
	var f := func(t: float) -> float: return pow(t, 1.0 / 3.0) if t > 0.008856 else 7.787 * t + 16.0 / 116.0
	var fx: float = f.call(maxf(xyz.x, 0.0))
	var fy: float = f.call(maxf(xyz.y, 0.0))
	var fz: float = f.call(maxf(xyz.z, 0.0))
	return Vector3(116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz))


func _check(ok: bool, what: String, detail: String) -> void:
	if not ok:
		failures += 1
	print("TWS %s %s %s" % ["PASS" if ok else "FAIL", what, detail])


func _compare(what: String, grade: Dictionary, colours: Array) -> void:
	var total := 0.0
	var worst := 0.0
	var worst_at := Vector3.ZERO
	for c: Vector3 in colours:
		var got: Vector3 = await _sample(c)
		dump.append("%s %f %f %f %.6f %.6f %.6f" % [what, c.x, c.y, c.z, got.x, got.y, got.z])
		var de := _lab(got).distance_to(_lab(_model(c, grade)))
		total += de
		if de > worst:
			worst = de
			worst_at = c
	var mean := total / colours.size()
	_check(mean < 0.3 and worst < 1.0, what, "mean dE %.3f, worst %.3f at %s (%d colours)" % [mean, worst, worst_at, colours.size()])


func _run(space: String) -> void:
	var ramp: Array = []
	for level: float in LEVELS:
		for colour: Vector3 in COLOURS:
			ramp.append(colour * level)
	var grade := { "pre": 0.96, "post": 0.93, "blue": 0.6, "glow": true, "red": true }
	await _compare("defaults", grade, ramp)

	# The point of the change: a red lamp far over white rolls to a pale tint, it does not stay a flat saturated red.
	var lamp: Vector3 = await _sample(Vector3(32.0, 0.0, 0.0))
	_check(lamp.y > 0.5, "lamp rolls toward white", "green %.3f of a red lamp (> 0.50)" % lamp.y)

	# Every grade property reaches the shader: a few colours with each changed, against the model with the same change.
	var few: Array = []
	for level: float in [0.05, 0.5, 2.0, 16.0]:
		for colour: Vector3 in [Vector3(1, 0, 0), Vector3(0.1, 1, 0.15), Vector3(0.05, 0.25, 1), Vector3(1, 0.6, 0.5)]:
			few.append(colour * level)
	var changes := [
		["tonemap_custom_pre_saturation", "pre", 0.5], ["tonemap_custom_post_saturation", "post", 1.2],
		["tonemap_custom_blue_correction", "blue", 0.0],
		["tonemap_custom_reference_glow", "glow", false], ["tonemap_custom_red_modifier", "red", false],
	]
	for change: Array in changes:
		var was: Variant = env.get(change[0])
		if space != "rec709":
			env.set(change[0], change[2])
		var changed: Dictionary = grade.duplicate()
		changed[change[1]] = change[2]
		await _compare(change[0], changed, few)
		env.set(change[0], was)

	if not out_file.is_empty():
		var f := FileAccess.open(out_file, FileAccess.WRITE)
		f.store_string("\n".join(dump) + "\n")
	print("TWS DONE failures=%d" % failures)
	get_tree().quit()
