extends SceneTree
# Is the sea the bodies feel the sea that is drawn (TASKS section 2.85)? Needs a window (native Vulkan, Xvfb is fine).
#
# An orthographic camera looks along +x from 15 m away at a slab of the scene 12 cm thick (the near and far planes), so
# the picture is the profile of the drawn sea across one x: black background, nothing else in the slab, and the top
# of the lit part of each pixel column is the height the drawn surface has there. WaterSurface3D.get_height_at() is
# asked for the same points, which are the heights the buoyancy bodies feel, and the two are compared column by column.
# The stills (red dots: what the bodies feel, drawn on the picture) are written to $OUT_DIR when it is set.
#   SEA=choppy|storm|calm   the sea (default choppy, the demo's, wave_height 0.9)
#   WAVE_HEIGHT=<m>         overrides the demo's wave_height
#   TOL_RMS=<m>             the largest rms difference the check accepts (default 0.08)
const C = preload("res://common.gd")

const SIZE := 8.0 # Meters of height in the picture.
const DIST := 15.0 # Camera distance from the slab: the demo's camera is about this far from its boat.
const WARMUP := 20

var sea: WaterSurface3D
var cam: Camera3D
var frame := 0
var case_index := 0
var cases: Array = []
var pending_wait := 0
var diffs_all: Array = []
var worst_rms := 0.0
var out_dir := OS.get_environment("OUT_DIR")
# BUOY_MUTATE=surface asks the waves half a texel of the 400 m tile (0.78 m) away: the old shader's offset, so the check must fail.
var shift := 0.78 if C.mutation() == "surface" else 0.0
var tol_rms := float(OS.get_environment("TOL_RMS")) if OS.has_environment("TOL_RMS") else 0.08


func _initialize() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var we := WorldEnvironment.new()
	we.environment = env
	root.add_child(we)
	sea = WaterSurface3D.new()
	sea.name = "Sea"
	match OS.get_environment("SEA"):
		"storm":
			sea.sea_state = WaterSurface3D.SEA_STATE_STORM
		"calm":
			sea.sea_state = WaterSurface3D.SEA_STATE_CALM
		_:
			sea.sea_state = WaterSurface3D.SEA_STATE_CHOPPY
			sea.wave_height = 0.9
	if OS.has_environment("WAVE_HEIGHT"):
		sea.wave_height = float(OS.get_environment("WAVE_HEIGHT"))
	if OS.has_environment("CHOP"):
		sea.choppiness = float(OS.get_environment("CHOP"))
	sea.time_scale = 0.0
	root.add_child(sea)
	cam = Camera3D.new()
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.keep_aspect = Camera3D.KEEP_HEIGHT
	cam.size = SIZE
	root.add_child(cam)
	# Several wave times, slabs at different x and stretches of z, none of them at the origin only.
	for t in [12.0, 37.5, 81.3, 150.9]:
		for x0 in [0.0, 23.0]:
			for zc in [-30.0, 18.0]:
				cases.append([t, x0, zc])


func _place(x0: float, zc: float) -> void:
	cam.global_transform = Transform3D(Basis.looking_at(Vector3.RIGHT, Vector3.UP), Vector3(x0 - DIST, 0.0, zc))
	cam.near = DIST - 0.06
	cam.far = DIST + 0.06


func _process(_delta: float) -> bool:
	frame += 1
	if frame < WARMUP:
		return false
	if pending_wait == 0:
		var cs: Array = cases[case_index]
		sea.wave_time = cs[0]
		_place(cs[1], cs[2])
		pending_wait = 6
		return false
	pending_wait -= 1
	if pending_wait > 0:
		return false
	_measure(cases[case_index])
	case_index += 1
	if case_index >= cases.size():
		_finish()
		return true
	return false


func _measure(cs: Array) -> void:
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGB8)
	var w := img.get_width()
	var h := img.get_height()
	var half_w := SIZE * float(w) / float(h) * 0.5
	var mpp := SIZE / float(h)
	var diffs: Array = []
	var cols: Array = []
	var shot := img.duplicate() if out_dir != "" else null
	for col in range(8, w - 8):
		var z: float = cs[2] + ((float(col) + 0.5) / float(w) * 2.0 - 1.0) * half_w
		var top := -1
		for row in h:
			var c := img.get_pixel(col, row)
			if maxf(c.r, maxf(c.g, c.b)) > 0.004:
				top = row
				break
		if top <= 1 or top >= h - 2:
			continue
		var drawn := (float(h) * 0.5 - float(top)) * mpp
		var felt := sea.get_height_at(Vector3(cs[1] + shift, 0.0, z + shift))
		diffs.append(felt - drawn)
		cols.append([z, drawn])
		if shot and col % 24 == 0:
			var r := int(float(h) * 0.5 - felt / mpp)
			for dy in range(-3, 4):
				for dx in range(-3, 4):
					if r + dy >= 0 and r + dy < h:
						shot.set_pixel(col + dx, r + dy, Color.RED)
	if OS.has_environment("EXPLORE"):
		_explore(cs, cols)
	if shot:
		shot.save_png("%s/match_t%d_x%d_z%d.png" % [out_dir, int(cs[0]), int(cs[1]), int(cs[2])])
	if diffs.size() < 100:
		C.check("surface_match", false, "t=%.1f x=%.0f z=%.0f only %d columns found the surface" % [cs[0], cs[1], cs[2], diffs.size()])
		worst_rms = 99.0
		return
	var mean := C.mean(diffs)
	var rms := 0.0
	var worst := 0.0
	for d in diffs:
		rms += d * d
		worst = maxf(worst, absf(d))
	rms = sqrt(rms / diffs.size())
	worst_rms = maxf(worst_rms, rms)
	diffs_all.append_array(diffs)
	C.result("surface_match", "t=%.1f x=%.0f z=%.0f columns=%d bias=%.3f rms=%.3f max=%.3f" % [cs[0], cs[1], cs[2], diffs.size(), mean, rms, worst])


func _finish() -> void:
	var rms := 0.0
	for d in diffs_all:
		rms += d * d
	rms = sqrt(rms / maxf(1.0, diffs_all.size()))
	C.result("surface_match", "overall rms=%.3f bias=%.3f worst_case_rms=%.3f" % [rms, C.mean(diffs_all), worst_rms])
	var ok := C.check("surface_match", diffs_all.size() > 1000 and worst_rms < tol_rms, "the drawn sea and the sea the bodies feel differ by rms %.3f m at worst (limit %.2f m)" % [worst_rms, tol_rms])
	quit(0 if ok else 1)


func _rms_for(cs: Array, cols: Array, dx: float, dz: float, dt: float) -> float:
	var t0: float = sea.wave_time
	sea.wave_time = t0 + dt
	var acc := 0.0
	for c in cols:
		var d: float = sea.get_height_at(Vector3(cs[1] + dx, 0.0, c[0] + dz)) - c[1]
		acc += d * d
	sea.wave_time = t0
	return sqrt(acc / cols.size())


func _explore(cs: Array, cols: Array) -> void:
	var best := [1e9, 0.0, 0.0, 0.0]
	for dx in [-2.0, -1.0, -0.5, 0.0, 0.5, 1.0, 2.0]:
		for dz in [-2.0, -1.0, -0.5, 0.0, 0.5, 1.0, 2.0]:
			var r := _rms_for(cs, cols, dx, dz, 0.0)
			if r < best[0]:
				best = [r, dx, dz, 0.0]
	var bt := [1e9, 0.0]
	for dt in [-1.0, -0.6, -0.4, -0.2, -0.1, 0.0, 0.1, 0.2, 0.4, 0.6, 1.0]:
		var r2 := _rms_for(cs, cols, 0.0, 0.0, dt)
		if r2 < bt[0]:
			bt = [r2, dt]
	print("EXPLORE t=%.1f x=%.0f z=%.0f base=%.3f best_shift=(dx %.1f, dz %.1f) rms %.3f; best_dt=%.1f rms %.3f" % [cs[0], cs[1], cs[2], _rms_for(cs, cols, 0, 0, 0), best[1], best[2], best[0], bt[1], bt[0]])
