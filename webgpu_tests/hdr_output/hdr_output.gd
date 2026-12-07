extends Node3D
## The Custom tonemapper with HDR output (webgpu_notes/TASKS.md §2.90): reads the tonemapped frame of a flat
## background back from an HDR viewport and compares it with a model of the curve.
##
## The display's peak comes from GODOT_FORCE_OUTPUT_MAX_VALUE (a DEBUG_ENABLED hook in renderer_viewport.cpp, since X11
## has no HDR display to ask); unset or 1 is SDR white. run.sh runs it at 1 and at 4 on Forward+ and Mobile.
##
##   godot --path . [--rendering-method mobile] -- --out=<file>
##
## Prints "HDROUT <PASS|FAIL> <case> ..." per check, writes every sample to <file> (so two builds can be diffed
## byte for byte) and ends with "HDROUT DONE failures=<n> max=<M>".

# The curve's defaults (Environment.tonemap_custom_*), and a model of RendererEnvironmentStorage::
# tonemap_custom_compute_curve() and the shaders' tonemap_custom_curve(), HDR extension included (KNEE is
# TONEMAP_CUSTOM_HDR_KNEE).
const SLOPE := 0.88
const TOE := 0.55
const SHOULDER := 0.26
const BLACK_CLIP := 0.0
const WHITE_CLIP := 0.04
const KNEE := 0.5

const CURVE_XS := [0.01, 0.05, 0.18, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 64.0, 256.0]
const LUT_XS := [0.25, 0.5, 1.0, 2.0, 3.5]

var env: Environment
var max_value := 1.0
var out_dir := ""
var failures := 0
var dump := PackedStringArray()


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.substr(6)
	var forced := OS.get_environment("GODOT_FORCE_OUTPUT_MAX_VALUE")
	max_value = maxf(1.0, forced.to_float()) if not forced.is_empty() else 1.0
	get_viewport().use_hdr_2d = true
	env = Environment.new()
	env.background_mode = Environment.BG_COLOR
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var cam := Camera3D.new()
	cam.current = true
	add_child(cam)
	_run()


func _sample(x: float) -> float:
	env.background_color = Color(x, x, x).linear_to_srgb() # the background color is sRGB; x is the scene-linear value
	for i in 3:
		await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	return img.get_pixel(img.get_width() / 2, img.get_height() / 2).g


func _log10(v: float) -> float:
	return log(v) / log(10.0)


func _tanh(v: float) -> float:
	var e := exp(2.0 * clampf(v, -10.0, 10.0))
	return (e - 1.0) / (e + 1.0)


func _model(x: float, p_max: float) -> float:
	var slope := maxf(SLOPE, 0.01)
	var toe := clampf(TOE, 0.0, 1.0)
	var shoulder := clampf(SHOULDER, 0.0, 1.0)
	var ts := maxf(1.0 + BLACK_CLIP - toe, 1e-4)
	var ss := maxf(1.0 + WHITE_CLIP - shoulder, 1e-4)
	var l_mid := _log10(0.18)
	var a := 0.0
	var l_toe := 0.0
	if toe < 1.0 - 0.18:
		var b := (0.18 - (1.0 - toe)) / ts
		l_toe = l_mid - ts / slope * 0.5 * log((1.0 + b) / (1.0 - b))
		a = (1.0 - toe) / slope - l_toe
	else:
		a = 0.18 / slope - l_mid
		l_toe = (1.0 - toe) / slope - a
	var l_shoulder := shoulder / slope - a
	var lo := minf(l_toe, l_shoulder)
	var hi := maxf(l_toe, l_shoulder)
	var l := _log10(maxf(x, 1e-10))
	var line := slope * (l + a)
	var toe_v := (1.0 - toe) + ts * _tanh(slope / ts * (l - l_toe))
	var sh_v := shoulder + ss * _tanh(slope / ss * (l - l_shoulder))
	if l >= l_toe:
		toe_v = line
	if not (l > l_shoulder):
		sh_v = line
	var t := clampf((l - lo) / maxf(hi - lo, 1e-6), 0.0, 1.0)
	var y := clampf(lerpf(toe_v, sh_v, t * t * (3.0 - 2.0 * t)), 0.0, 1.0)
	if p_max > 1.0 and y > KNEE:
		var u := (y - KNEE) / (1.0 - KNEE)
		var p0 := (1.0 - KNEE) / (p_max - KNEE)
		y = KNEE + (p_max - KNEE) * (3.0 * u * u - 2.0 * u * u * u + p0 * u * (1.0 - u) * (1.0 - 2.0 * u) - 3.0 * u * u * (1.0 - u))
	return y


func _check(ok: bool, what: String, detail: String) -> void:
	if not ok:
		failures += 1
	print("HDROUT %s %s %s" % ["PASS" if ok else "FAIL", what, detail])


func _run() -> void:
	# The Custom curve against the model: SDR white (what the 8-bit path shows today) or this run's peak.
	env.tonemap_mode = Environment.TONE_MAPPER_CUSTOM
	var outs := []
	for x in CURVE_XS:
		var y: float = await _sample(x)
		outs.append(y)
		dump.append("custom %.6f %.9f" % [x, y])
		var want := _model(x, max_value)
		_check(absf(y - want) <= 0.004 + 0.004 * want, "custom x=%s" % x, "out=%.5f model=%.5f" % [y, want])
	# What HDR must do: reach the peak, never go past it, never go down as the scene gets brighter, and leave the
	# SDR curve alone below the knee.
	var top: float = outs[outs.size() - 1]
	_check(top <= max_value + 1e-3, "custom ceiling", "out(256)=%.5f max=%.3f" % [top, max_value])
	_check(top >= max_value * 0.97, "custom reaches the peak", "out(256)=%.5f max=%.3f" % [top, max_value])
	var mono := true
	for i in range(1, outs.size()):
		mono = mono and outs[i] >= outs[i - 1] - 1e-4
	_check(mono, "custom monotonic", str(outs))
	for i in CURVE_XS.size():
		var sdr := _model(CURVE_XS[i], 1.0)
		if sdr <= KNEE - 0.01:
			_check(absf(outs[i] - sdr) <= 0.004 + 0.004 * outs[i], "custom below knee unchanged", "x=%s out=%.5f sdr=%.5f" % [CURVE_XS[i], outs[i], sdr])

	# A color correction LUT (an identity ramp) after the tonemapper: its domain is 0 to 1, and HDR output must keep
	# what is above 1.0 instead of clamping it.
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.adjustment_enabled = true
	var grad := Gradient.new()
	grad.set_color(0, Color.BLACK)
	grad.set_color(1, Color.WHITE)
	var ramp := GradientTexture1D.new()
	ramp.gradient = grad
	ramp.width = 256
	var with_lut := []
	var without_lut := []
	for x in LUT_XS:
		env.adjustment_color_correction = null
		var plain: float = await _sample(x)
		env.adjustment_color_correction = ramp
		var graded: float = await _sample(x)
		without_lut.append(plain)
		with_lut.append(graded)
		dump.append("lut %.6f %.9f %.9f" % [x, plain, graded])
	for i in LUT_XS.size():
		var x: float = LUT_XS[i]
		if max_value > 1.0 and x > 1.0:
			_check(with_lut[i] >= minf(x, max_value) * 0.9, "lut keeps the highlights", "x=%s plain=%.4f with_lut=%.4f" % [x, without_lut[i], with_lut[i]])
		else:
			print("HDROUT INFO lut x=%s plain=%.4f with_lut=%.4f" % [x, without_lut[i], with_lut[i]])

	if not out_dir.is_empty():
		DirAccess.make_dir_recursive_absolute(out_dir.get_base_dir())
		var f := FileAccess.open(out_dir, FileAccess.WRITE)
		f.store_string("\n".join(dump) + "\n")
	print("HDROUT DONE failures=%d max=%s" % [failures, max_value])
	get_tree().quit(1 if failures > 0 else 0)
