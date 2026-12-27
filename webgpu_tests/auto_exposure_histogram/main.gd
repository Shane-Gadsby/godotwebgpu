extends Node3D
## Histogram auto exposure (CameraAttributes.METERING_MODE_HISTOGRAM) and the adaptation speeds in stops
## (auto_exposure_speed_up / _down), board task 1100. Each frame is vertical strips of unshaded colors, the settled
## exposure is read back from a strip with the Linear tonemapper, and compared in stops with the trimmed mean worked out
## here from the strips: the mean Rec. 709 luminance of the pixels between the 10th and 90th percentile is exposed to
## 18% gray, plus auto_exposure_compensation.
##
##   godot --path . --fixed-fps 60 [--rendering-method mobile|gl_compatibility] -- [--mode=average]
##
## --mode=average meters the whole frame instead, where the checks against the histogram rule must FAIL (run.sh asserts
## that). Prints "AEH <PASS|FAIL> ..." lines and ends with "AEH DONE failures=<n>".

# [fraction of the frame's width, linear color]
const EXTERIOR := [[0.40, Color(0.35, 0.5, 0.9)], [0.40, Color(0.30, 0.27, 0.20)], [0.15, Color(0.8, 0.8, 0.8)], [0.05, Color(0.02, 0.02, 0.02)]]
const INTERIOR := [[0.50, Color(0.02, 0.02, 0.02)], [0.30, Color(0.08, 0.05, 0.03)], [0.15, Color(0.15, 0.14, 0.12)], [0.05, Color(0.002, 0.002, 0.002)]]
const LAMP := [[0.03, Color(200.0, 150.0, 90.0)], [0.57, Color(0.06, 0.06, 0.06)], [0.40, Color(0.12, 0.10, 0.09)]]
const COMPENSATION := 1.0
const FPS := 60.0

var env: Environment
var camera: Camera3D
var strips: Array[MeshInstance3D] = []
var forward_plus := false
var average_control := false
var failures := 0


func _ready() -> void:
	average_control = "--mode=average" in OS.get_cmdline_user_args()
	forward_plus = RenderingServer.get_current_rendering_method() == "forward_plus"
	get_viewport().use_hdr_2d = true
	env = Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0, 0, 0)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	camera = Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 10.0
	camera.position = Vector3(0, 0, 5)
	camera.current = true
	add_child(camera)
	_run()


func _show(frame: Array) -> void:
	for s in strips:
		s.free()
	strips.clear()
	var x := -5.0
	for part: Array in frame:
		var width: float = part[0] * 10.0
		var mesh := QuadMesh.new()
		mesh.size = Vector2(width, 10.0)
		var mat := StandardMaterial3D.new()
		mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		mat.albedo_color = (part[1] as Color).linear_to_srgb()
		mesh.material = mat
		var mi := MeshInstance3D.new()
		mi.mesh = mesh
		mi.position = Vector3(x + width * 0.5, 0, 0)
		add_child(mi)
		strips.append(mi)
		x += width


func _luminance(c: Color) -> float:
	return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b


func _trimmed_mean(frame: Array) -> float:
	var parts := frame.duplicate()
	parts.sort_custom(func(a: Array, b: Array) -> bool: return _luminance(a[1]) < _luminance(b[1]))
	var below := 0.0
	var total := 0.0
	var counted := 0.0
	for part: Array in parts:
		var share := maxf(minf(below + part[0], 0.9) - maxf(below, 0.1), 0.0)
		below += part[0]
		total += share * _luminance(part[1])
		counted += share
	return total / counted


func _expected_exposure(frame: Array) -> float:
	return 0.18 / _trimmed_mean(frame) * pow(2.0, COMPENSATION)


func _wait(frames: int) -> void:
	for i in frames:
		await RenderingServer.frame_post_draw


# The exposure the frame was tonemapped with, from the widest strip that neither clips nor sinks.
func _exposure(frame: Array) -> float:
	var img := get_viewport().get_texture().get_image()
	var x := 0.0
	var best := 0.0
	var result := -1.0
	for part: Array in frame:
		var p := img.get_pixel(int((x + part[0] * 0.5) * img.get_width()), img.get_height() / 2)
		x += part[0]
		var c: Color = part[1]
		if part[0] > best and p.g > 0.002 and p.g < 0.95 and c.g > 0.005:
			best = part[0]
			result = p.g / c.g
	return result


func _attributes(mode: CameraAttributes.MeteringMode) -> CameraAttributesPractical:
	var a := CameraAttributesPractical.new()
	a.auto_exposure_enabled = true
	a.auto_exposure_metering_mode = mode
	a.auto_exposure_compensation = COMPENSATION
	a.auto_exposure_speed = 64.0
	return a


func _check(ok: bool, what: String, detail: String) -> void:
	if not ok:
		failures += 1
	print("AEH %s %s %s" % ["PASS" if ok else "FAIL", what, detail])


func _stops(got: float, want: float) -> float:
	return log(maxf(got, 1e-9) / want) / log(2.0)


func _run() -> void:
	var mode := CameraAttributes.METERING_MODE_AVERAGE if average_control else CameraAttributes.METERING_MODE_HISTOGRAM
	if forward_plus:
		# Settled exposure against the histogram rule.
		for case: Array in [["exterior", EXTERIOR], ["interior", INTERIOR], ["lamp", LAMP]]:
			_show(case[1])
			camera.attributes = _attributes(mode)
			await _wait(30)
			var error := _stops(_exposure(case[1]), _expected_exposure(case[1]))
			_check(absf(error) < 0.1, case[0], "settled %.3f stops from the histogram rule" % error)
		# A small very bright lamp darkens Average metering and not the histogram.
		_show(LAMP)
		camera.attributes = _attributes(CameraAttributes.METERING_MODE_AVERAGE)
		await _wait(30)
		var average := _exposure(LAMP)
		camera.attributes = _attributes(mode)
		await _wait(30)
		var histogram := _exposure(LAMP)
		_check(_stops(histogram, average) > 1.0, "lamp_vs_average", "histogram is %.2f stops brighter than Average" % _stops(histogram, average))
		if not average_control:
			await _speeds("histogram", CameraAttributes.METERING_MODE_HISTOGRAM)
	await _speeds("average", CameraAttributes.METERING_MODE_AVERAGE)
	print("AEH DONE failures=%d" % failures)
	get_tree().quit()


# Exposure moves by speed_up stops a second toward a brighter scene and speed_down toward a darker one, then settles.
func _speeds(what: String, mode: CameraAttributes.MeteringMode) -> void:
	var dim := [[1.0, Color(0.05, 0.05, 0.05)]]
	var bright := [[1.0, Color(0.8, 0.8, 0.8)]] # 4 stops above dim.
	var a := _attributes(mode)
	a.auto_exposure_compensation = -2.0 # Keeps both scenes readable at either exposure (under 0.95, over 0.002).
	a.auto_exposure_speed_up = 3.0
	a.auto_exposure_speed_down = 1.0
	_show(dim)
	camera.attributes = a
	await _wait(30)
	var start := _exposure(dim)
	_show(bright)
	await _wait(30)
	# The first frames of the new scene may still be in flight; the rate is measured between two later ones.
	var early := _exposure(bright)
	await _wait(30)
	var late := _exposure(bright)
	var up := _stops(early, late)
	_check(absf(up - 1.5) < 0.15, "%s_speed_up" % what, "exposure fell %.2f stops in half a second (3 stops/s)" % up)
	await _wait(120)
	var settled := _exposure(bright)
	var span := _stops(start, settled)
	_check(absf(span - 4.0) < 0.15, "%s_settles" % what, "%.2f stops from the dim scene's exposure (4 apart)" % span)
	_show(dim)
	await _wait(30)
	early = _exposure(dim)
	await _wait(60)
	late = _exposure(dim)
	var down := _stops(late, early)
	_check(absf(down - 1.0) < 0.15, "%s_speed_down" % what, "exposure rose %.2f stops in a second (1 stop/s)" % down)
