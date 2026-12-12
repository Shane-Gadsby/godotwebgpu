extends Node3D
## Auto exposure must not turn the sky's debanding noise into a grey, hatched field (webgpu_notes/TASKS.md §3).
##
## ProceduralSkyMaterial adds one 8-bit step of noise to the sky (render_mode use_debanding, on by default). The
## sky pass wrote it into the scene color, before the exposure, so auto exposure multiplied it by the gain it had
## chosen: on a black sky with one small bright moon that gain is in the hundreds, and the whole frame became a
## flat mid-grey with diagonal hatching (the Wild Jam #100 report, board task 226). While auto exposure is used the
## sky pass now adds no noise and the tonemapper adds it to the exposed picture, as the viewport's debanding does.
##
## Each case renders one scene and measures a window of the frame well away from the moon:
##   black_moon      black sky, bright moon, glow, lens flare, starburst, auto exposure: the window stays black
##                   (mean under MAX_MEAN) and shows no hatching (neighbouring pixels agree, MAX_HATCH).
##   dim_gradient    a dim sky gradient and the moon, auto exposure: smooth, no hatching.
##   no_debanding    a black sky with use_debanding off, auto exposure: the control, black and smooth either way.
##   manual_dither   auto exposure off, a mid-grey sky: the sky's own noise is still there (more distinct colours
##                   with debanding on than off; the change must leave manual exposure alone).
##
##   godot --path . --resolution 640x360 -- --out=<dir> [--only=a,b]
##
## Prints "SKYNOISE <PASS|FAIL> <case> mean=<m> hatch=<h> levels=<n>" per case and "SKYNOISE DONE failures=<n>".
## Needs a real renderer (not --headless). Forward+ only: Forward Mobile and Compatibility have no auto exposure.

# The window's mean brightness, 0..1. Noise made it 0.17; the dither on black rounds to black, so a clean frame
# is ~0, and the starburst/flare tails reaching the window stay under this.
const MAX_MEAN := 0.03
# Mean absolute difference between horizontally neighbouring pixels (0..1). The hatching differs by tens of 8-bit
# steps from pixel to pixel; a smooth window by well under one.
const MAX_HATCH := 0.01
const SETTLE_FRAMES := 90
# The window sampled: the top-left corner, as far from the centred moon as the frame allows.
const WINDOW := Rect2i(4, 4, 160, 90)

var out_dir := ""
var only := PackedStringArray()
var failures := 0
var cam: Camera3D
var world_env: WorldEnvironment
var moon: MeshInstance3D


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.substr(6)
		elif a.begins_with("--only="):
			only = a.substr(7).split(",")
	if not out_dir.is_empty():
		DirAccess.make_dir_recursive_absolute(out_dir)
	_build()
	_run()


func _build() -> void:
	cam = Camera3D.new()
	cam.position = Vector3(0, 0, 20)
	add_child(cam)
	world_env = WorldEnvironment.new()
	add_child(world_env)
	moon = MeshInstance3D.new()
	var sphere := SphereMesh.new()
	moon.mesh = sphere
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.albedo_color = Color(1.0, 0.97, 0.8)
	mat.emission_enabled = true
	mat.emission = Color(0.99, 0.97, 0.8)
	mat.emission_energy_multiplier = 4.0
	moon.material_override = mat
	add_child(moon)


func _sky(top: Color, horizon: Color, debanding: bool) -> Sky:
	var m := ProceduralSkyMaterial.new()
	m.sky_top_color = top
	m.sky_horizon_color = horizon
	m.ground_horizon_color = horizon
	m.ground_bottom_color = top
	m.use_debanding = debanding
	var sky := Sky.new()
	sky.sky_material = m
	return sky


func _setup(sky: Sky, auto_exposure: bool, effects: bool, show_moon: bool) -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = sky
	env.glow_enabled = effects
	env.lens_flare_enabled = effects
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	world_env.environment = env
	var attrs := CameraAttributesPractical.new()
	attrs.auto_exposure_enabled = auto_exposure
	if effects:
		attrs.cats_eye_strength = 1.18
		attrs.starburst_enabled = true
	cam.attributes = attrs
	moon.visible = show_moon


func _grab(case_name: String) -> Image:
	for i in SETTLE_FRAMES:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	img.convert(Image.FORMAT_RGB8)
	if not out_dir.is_empty():
		img.save_png("%s/%s.png" % [out_dir, case_name])
	return img


func _measure(img: Image) -> Dictionary:
	var sum := 0.0
	var hatch := 0.0
	var levels := {}
	var n := 0
	var nh := 0
	for y in range(WINDOW.position.y, WINDOW.end.y):
		for x in range(WINDOW.position.x, WINDOW.end.x):
			var c := img.get_pixel(x, y)
			sum += (c.r + c.g + c.b) / 3.0
			levels[img.get_pixel(x, y).to_rgba32()] = true
			n += 1
			if x + 1 < WINDOW.end.x:
				var d := img.get_pixel(x + 1, y)
				hatch += (absf(c.r - d.r) + absf(c.g - d.g) + absf(c.b - d.b)) / 3.0
				nh += 1
	return {"mean": sum / n, "hatch": hatch / nh, "levels": levels.size()}


func _report(case_name: String, ok: bool, m: Dictionary) -> void:
	if not ok:
		failures += 1
	print("SKYNOISE %s %s mean=%.5f hatch=%.5f levels=%d%s" % ["PASS" if ok else "FAIL", case_name, m.mean, m.hatch, m.levels, (" off_levels=%d" % m.off_levels) if m.has("off_levels") else ""])


func _wanted(case_name: String) -> bool:
	return only.is_empty() or only.has(case_name)


func _run() -> void:
	var black := Color(0, 0, 0)
	if _wanted("black_moon"):
		_setup(_sky(black, black, true), true, true, true)
		var m := _measure(await _grab("black_moon"))
		_report("black_moon", m.mean < MAX_MEAN and m.hatch < MAX_HATCH, m)
	if _wanted("dim_gradient"):
		_setup(_sky(Color(0.004, 0.006, 0.012), Color(0.02, 0.02, 0.03), true), true, false, true)
		var m := _measure(await _grab("dim_gradient"))
		_report("dim_gradient", m.hatch < MAX_HATCH, m)
	if _wanted("no_debanding"):
		_setup(_sky(black, black, false), true, true, true)
		var m := _measure(await _grab("no_debanding"))
		_report("no_debanding", m.mean < MAX_MEAN and m.hatch < MAX_HATCH, m)
	if _wanted("manual_dither"):
		# Auto exposure off, a mid-grey sky, no moon: the sky's own noise must still be there, so the frame has more
		# distinct colours with debanding on than with it off.
		var c := Color(0.2, 0.2, 0.2)
		_setup(_sky(c, c, false), false, false, false)
		var off := _measure(await _grab("manual_dither_off"))
		_setup(_sky(c, c, true), false, false, false)
		var on := _measure(await _grab("manual_dither_on"))
		on["off_levels"] = off.levels
		_report("manual_dither", on.levels > off.levels, on)
	print("SKYNOISE DONE failures=%d" % failures)
	get_tree().quit(failures)
