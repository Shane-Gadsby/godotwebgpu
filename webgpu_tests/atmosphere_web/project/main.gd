extends Node3D
# The atmosphere's sky on WebGPU (webgpu_notes/TASKS.md section 2.77, phase A) against native Vulkan: a sky-only scene
# (no geometry, so no aerial perspective, which the web does not have yet) at several times of day, and a sunset sweep.
#
# Native: godot --path <this> --rendering-driver vulkan -- --out=<dir> [--shots=a,b] [--sweep=N]
#   saves <dir>/<shot>.png for each shot, and with --sweep=N the frames sweep_0000.png ... (N frames).
# Web: the page calls window.atmoShot("noon"), window.atmoSweep(0.25) and window.atmoBench(quality, on), and reads
#   window.atmoDraws, the number of frames the engine has drawn, to know a change reached the screen.
#
# Both sides set the same state per shot, so a difference between two captures is the renderer's.

const SHOTS := {
	# name: [sun elevation, sun azimuth, camera elevation, camera azimuth, fov, moon and stars on]
	"noon": [62.0, 0.0, 28.0, 0.0, 75.0, false],
	"golden_hour": [7.0, 0.0, 10.0, 0.0, 75.0, false],
	"sunset": [0.4, 0.0, 6.0, 0.0, 75.0, false],
	"dusk": [-5.0, 0.0, 12.0, 0.0, 75.0, false],
	"night": [-40.0, 180.0, 32.0, 20.0, 14.0, true],
	"stars": [-40.0, 180.0, 62.0, 0.0, 90.0, true],
}
# The sweep: the sun from 24 degrees above the horizon to 12 below it, looking at it.
const SWEEP_FROM := 24.0
const SWEEP_TO := -12.0

var out_dir := ""
var env: Environment
var sun: DirectionalLight3D
var moon: DirectionalLight3D
var cam: Camera3D
var draws := 0
var anim := false # ?anim=1: the sun keeps moving, so the sky-view LUT is redone every frame (the worst case of the cost).
var _js_callbacks := []

func _ready() -> void:
	env = Environment.new()
	env.background_mode = Environment.BG_SKY # No Sky resource: the atmosphere draws it.
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	env.atmosphere_enabled = true
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	sun = DirectionalLight3D.new()
	sun.light_angular_distance = 0.0 # The real sun's size from the atmosphere.
	add_child(sun)
	moon = DirectionalLight3D.new()
	moon.light_color = Color(0.8, 0.88, 1.0)
	moon.light_angular_distance = 2.0 # Bigger than the real moon, so it reads in a capture.
	moon.visible = false
	add_child(moon)
	cam = Camera3D.new()
	cam.far = 200000.0
	add_child(cam)
	_apply("noon")

	if OS.has_feature("web"):
		var window := JavaScriptBridge.get_interface("window")
		var cb_shot := JavaScriptBridge.create_callback(func(a): _apply(String(a[0])))
		var cb_sweep := JavaScriptBridge.create_callback(func(a): _sweep(float(a[0])))
		var cb_bench := JavaScriptBridge.create_callback(func(a): _bench(int(a[0]), bool(a[1])))
		_js_callbacks = [cb_shot, cb_sweep, cb_bench]
		window.atmoShot = cb_shot
		window.atmoSweep = cb_sweep
		window.atmoBench = cb_bench
		window.atmoReady = true
		# A page query picks a frame-cost arm for perf_guard/gpu_time.mjs: ?bench=off|0|1|2|3 (quality) and &anim=1.
		var query := String(JavaScriptBridge.eval("location.search"))
		for kv in query.trim_prefix("?").split("&"):
			var parts := kv.split("=")
			if parts.size() == 2 and parts[0] == "bench":
				_bench(int(parts[1]) if parts[1] != "off" else 1, parts[1] != "off")
			elif parts.size() == 2 and parts[0] == "anim":
				anim = parts[1] == "1"
		return

	var shots: PackedStringArray = PackedStringArray(SHOTS.keys())
	var sweep_frames := 0
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.substr(6)
		elif a.begins_with("--shots="):
			shots = a.substr(8).split(",")
		elif a.begins_with("--sweep="):
			sweep_frames = int(a.substr(8))
	if out_dir.is_empty():
		return
	DirAccess.make_dir_recursive_absolute(out_dir)
	for s in shots:
		_apply(s)
		await _settle()
		get_viewport().get_texture().get_image().save_png("%s/%s.png" % [out_dir, s])
		print("SHOT ", s)
	for f in sweep_frames:
		_sweep(float(f) / float(maxi(sweep_frames - 1, 1)))
		await _settle()
		get_viewport().get_texture().get_image().save_png("%s/sweep_%04d.png" % [out_dir, f])
	print("ATMOWEB_DONE")
	get_tree().quit()

func _process(_delta: float) -> void:
	draws += 1
	if anim:
		_aim_light(sun, lerpf(SWEEP_FROM, SWEEP_TO, 0.5 + 0.5 * sin(float(Time.get_ticks_msec()) * 0.0015)), 0.0)
	if OS.has_feature("web"):
		JavaScriptBridge.get_interface("window").atmoDraws = draws

func _settle() -> void:
	# The LUT passes, then the radiance map the sky draws for ambient light and reflections, take a few frames to settle.
	for i in 12:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw

func _dir(elevation: float, azimuth: float) -> Vector3:
	var el := deg_to_rad(elevation)
	var az := deg_to_rad(azimuth)
	return Vector3(sin(az) * cos(el), sin(el), -cos(az) * cos(el))

func _aim_light(l: Light3D, elevation: float, azimuth: float) -> void:
	# +Z of the light's basis points toward the light.
	var d := _dir(elevation, azimuth)
	l.basis = Basis.looking_at(-d, Vector3.UP if absf(d.y) < 0.99 else Vector3.RIGHT)

func _look(elevation: float, azimuth: float, fov: float) -> void:
	cam.position = Vector3(0, 2, 0)
	cam.fov = fov
	var d := _dir(elevation, azimuth)
	cam.look_at(cam.position + d, Vector3.UP if absf(d.y) < 0.99 else Vector3.RIGHT)

func _night(on: bool) -> void:
	moon.visible = on
	moon.light_energy = 0.2 if on else 0.0
	env.atmosphere_moon_enabled = on
	env.atmosphere_stars_intensity = 1.0 if on else 0.0
	env.atmosphere_milky_way_intensity = 1.0 if on else 0.0
	if on:
		_aim_light(moon, 32.0, 20.0)

func _apply(shot: String) -> void:
	var p: Array = SHOTS[shot]
	_aim_light(sun, p[0], p[1])
	_look(p[2], p[3], p[4])
	_night(p[5])

func _sweep(t: float) -> void:
	_aim_light(sun, lerpf(SWEEP_FROM, SWEEP_TO, t), 0.0)
	_look(8.0, 0.0, 75.0)
	_night(false)
	env.atmosphere_stars_intensity = 1.0

# Frame cost: the atmosphere on at the given quality (0 low .. 3 ultra), or off.
func _bench(quality: int, on: bool) -> void:
	_apply("sunset")
	RenderingServer.environment_set_atmosphere_quality(quality)
	env.atmosphere_enabled = on
