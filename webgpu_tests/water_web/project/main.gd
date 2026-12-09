extends Node3D

# Ocean parity scene, native Vulkan and web. Arguments: native "-- --q=2 --mode=shot --pose=close --out=dir",
# web "?q=2&mode=shot&pose=close". Modes: shot (wave time set from the frame number, frozen at FREEZE_FRAME, then prints
# FROZEN and, natively, saves a PNG), video (free running), verify (GPU displacement against get_height_at), bench, and
# dive (the underwater view, TASKS.md 2.85): the camera goes down through the sea and back up along DIVE_FRAMES frames of
# a path that depends on the frame number alone, with the wave time set from the frame too, so native and web see the
# same thing. "dive" plays the path and prints SUBMERGED/DIVE_DONE lines; "dive&at=<path frame>" holds one pose and
# prints UW (the signal state, the pass drawn) then FROZEN and, natively, saves a PNG; "&lockstep=1" (web) advances one
# frame each time the page sets window.__go, for frame exact screenshots; "&uw_off=1" turns underwater_effect off.

const FREEZE_FRAME := 300
const POSES := {
	"close": [Vector3(-25, 3.5, 30), Vector3(20, 0, -10)],
	"horizon": [Vector3(0, 5, 0), Vector3(40, 0, -300)],
	"shore": [Vector3(60, 7, 50), Vector3(150, 0, 0)],
}
const DIVE_FRAMES := 480
var args := {}
var dive_events: Array[String] = []
var dive_active_frames := 0
var dive_signals := 0
var water: WaterSurface3D
var cam: Camera3D
var buoys: Array[MeshInstance3D] = []
var frame := 0
var mode := "shot"
var verify_data := {}

func _parse() -> void:
	if OS.has_feature("web"):
		var raw: String = str(JavaScriptBridge.eval("location.search.substring(1)"))
		for kv in raw.split("&", false):
			var p := kv.split("=", true, 1)
			args[p[0]] = p[1] if p.size() > 1 else "1"
	else:
		for a in OS.get_cmdline_user_args():
			var p := a.trim_prefix("--").split("=", true, 1)
			args[p[0]] = p[1] if p.size() > 1 else "1"

func _ready() -> void:
	_parse()
	mode = args.get("mode", "shot")
	RenderingServer.water_set_quality(int(args.get("q", "2")))
	if args.has("off"):
		RenderingServer.water_set_enabled(false)
	_build_scene()
	print("OCEAN supported=", RenderingServer.is_water_supported(), " quality=", RenderingServer.water_get_quality(), " mode=", mode)

func _build_scene() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	var sky := Sky.new()
	var sm := ProceduralSkyMaterial.new()
	sm.sky_top_color = Color(0.25, 0.45, 0.8)
	sm.sky_horizon_color = Color(0.65, 0.78, 0.9)
	sm.ground_horizon_color = Color(0.65, 0.78, 0.9)
	sm.ground_bottom_color = Color(0.2, 0.3, 0.4)
	sky.sky_material = sm
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_ACES
	env.fog_enabled = true
	env.fog_light_color = Color(0.65, 0.78, 0.9)
	env.fog_density = 0.0002
	env.fog_sky_affect = 0.0
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-32, 62, 0)
	sun.light_energy = 1.6
	sun.shadow_enabled = true
	add_child(sun)

	water = WaterSurface3D.new()
	water.sea_state = WaterSurface3D.SEA_STATE_CHOPPY
	add_child(water)

	if args.get("beach", "1") == "1":
		var beach := MeshInstance3D.new()
		var plane := PlaneMesh.new()
		plane.size = Vector2(400, 600)
		plane.subdivide_width = 8
		plane.subdivide_depth = 8
		beach.mesh = plane
		var bm := StandardMaterial3D.new()
		bm.albedo_color = Color(0.78, 0.7, 0.5)
		bm.roughness = 0.9
		beach.material_override = bm
		beach.rotation_degrees = Vector3(0, 0, 4.0)
		beach.position = Vector3(110, -3.0, 0)
		add_child(beach)
	if mode == "dive":
		_build_seabed()
	var rock_mat := StandardMaterial3D.new()
	rock_mat.albedo_color = Color(0.3, 0.3, 0.32)
	rock_mat.roughness = 0.8
	for i in range(4):
		var r := MeshInstance3D.new()
		var s := SphereMesh.new()
		s.radius = 2.0 + i * 0.5
		s.height = s.radius * 2.0
		r.mesh = s
		r.material_override = rock_mat
		r.position = Vector3(70 + i * 9, 0.0, -30 + i * 14)
		add_child(r)
	var red := StandardMaterial3D.new()
	red.albedo_color = Color(0.9, 0.1, 0.05)
	var tower := MeshInstance3D.new()
	var tb := BoxMesh.new()
	tb.size = Vector3(6, 22, 6)
	tower.mesh = tb
	tower.material_override = red
	tower.position = Vector3(-30, 11, -120)
	add_child(tower)
	# A row of buoys that sit on get_height_at(): a CPU/GPU mismatch shows as floating or sunken balls.
	for i in range(7):
		var b := MeshInstance3D.new()
		var bs := SphereMesh.new()
		bs.radius = 0.5
		bs.height = 1.0
		b.mesh = bs
		b.material_override = red
		b.position = Vector3(-10 + i * 5.0, 0, 5 - i * 4.0)
		add_child(b)
		buoys.append(b)

	cam = Camera3D.new()
	cam.fov = 75
	cam.far = 30000
	add_child(cam)
	cam.current = true
	var p: Array = POSES[args.get("pose", "close")]
	cam.position = p[0]
	cam.look_at(p[1])
	if mode == "dive":
		water.underwater_effect = not args.has("uw_off")
		water.camera_submerged_changed.connect(_on_submerged)
		water.time_scale = 0.0
		_dive_pose(int(args.get("at", "0")))
	var burn := int(args.get("burn", "0"))
	if burn > 0:
		var bmat := StandardMaterial3D.new()
		bmat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		bmat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		bmat.albedo_color = Color(1, 1, 1, 0.003)
		bmat.cull_mode = BaseMaterial3D.CULL_DISABLED
		bmat.no_depth_test = true
		var bq := QuadMesh.new()
		bq.size = Vector2(10, 10)
		for i in range(burn):
			var bnode := MeshInstance3D.new()
			bnode.mesh = bq
			bnode.material_override = bmat
			bnode.position = Vector3(0, 0, -1.0 - i * 0.001)
			bnode.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			cam.add_child(bnode)

func _build_seabed() -> void:
	var sand := StandardMaterial3D.new()
	sand.albedo_color = Color(0.78, 0.7, 0.5)
	sand.roughness = 0.9
	var floor_mesh := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(600, 600)
	floor_mesh.mesh = plane
	floor_mesh.material_override = sand
	floor_mesh.position = Vector3(0, -14, 0)
	add_child(floor_mesh)
	var stone := StandardMaterial3D.new()
	stone.albedo_color = Color(0.45, 0.45, 0.5)
	stone.roughness = 0.8
	for i in range(6):
		var r := MeshInstance3D.new()
		var b := BoxMesh.new()
		b.size = Vector3(2.5 + i * 0.4, 2.0 + (i % 3) * 1.5, 2.5)
		r.mesh = b
		r.material_override = stone
		r.position = Vector3(-14 + i * 6.0, -14 + b.size.y * 0.5, -6 - i * 7.0)
		r.rotation_degrees.y = 17.0 * i
		add_child(r)
	var pillar := MeshInstance3D.new()
	var pb := CylinderMesh.new()
	pb.top_radius = 1.0
	pb.bottom_radius = 1.0
	pb.height = 24.0
	pillar.mesh = pb
	pillar.material_override = stone
	pillar.position = Vector3(8, -14 + 12.0, -4)
	add_child(pillar)

# The dive's camera, from the frame number alone: 4 m above the mean sea at 0, 8 m below it at DIVE_FRAMES / 2, back at the end.
func _dive_pose(f: int) -> void:
	var t := float(clampi(f, 0, DIVE_FRAMES)) / DIVE_FRAMES
	var y := -2.0 + 6.0 * cos(TAU * t)
	cam.position = Vector3(0, y, 20)
	cam.look_at(Vector3(6, -1.5, -15))
	water.set_wave_time(20.0 + f / 60.0)

func _on_submerged(under: bool) -> void:
	dive_signals += 1
	print("SUBMERGED ", under, " path_frame=", frame)

var t_sim := -1
var max_delta := 0.0
var max_delta_frame := 0
var sum_big := 0.0

func _process(delta: float) -> void:
	if args.has("lockstep") and OS.has_feature("web"):
		# One frame per page request: the page sets window.__go to the frame it wants and waits for the STEP line.
		var go := int(JavaScriptBridge.eval("window.__go|0"))
		if go <= frame:
			return
	frame += 1
	if t_sim < 0 and water.is_simulation_active():
		t_sim = Time.get_ticks_msec()
		print("OCEAN first sim frame=", frame, " at ", t_sim, " ms")
	if delta > max_delta:
		max_delta = delta
		max_delta_frame = frame
	if delta > 0.1:
		sum_big += delta
	for b in buoys:
		b.position.y = water.get_height_at(b.position)
	if mode == "shot":
		if frame <= FREEZE_FRAME:
			water.time_scale = 0.0
			water.set_wave_time(20.0 + frame / 60.0)
		if frame == 5:
			print("OCEAN sim_active=", water.is_simulation_active())
		if frame == FREEZE_FRAME + 4:
			print("OCEAN max frame delta ", max_delta, " at frame ", max_delta_frame, "; sum of frames over 100 ms: ", sum_big)
		if frame == FREEZE_FRAME + 5:
			print("OCEAN sim_active=", water.is_simulation_active(), " h0=", water.get_height_at(Vector3(0, 0, 0)), " h1=", water.get_height_at(Vector3(-25, 0, 30)), " h2=", water.get_height_at(Vector3(20, 0, -10)))
		if frame == FREEZE_FRAME + 10:
			print("FROZEN")
			if not OS.has_feature("web"):
				var img := get_viewport().get_texture().get_image()
				var out: String = args.get("out", "/tmp") + "/native_q%s_%s.png" % [args.get("q", "2"), args.get("pose", "close")]
				img.save_png(out)
				print("saved ", out)
				get_tree().quit()
	elif mode == "video":
		if frame == 5 or frame == 200:
			print("OCEAN sim_active=", water.is_simulation_active())
		if not OS.has_feature("web") and frame >= int(args.get("frames", "180")):
			get_tree().quit()
	elif mode == "verify":
		_verify()
	elif mode == "dive":
		_dive()

func _dive() -> void:
	var at := int(args.get("at", "-1"))
	if at >= 0:
		# One held pose: settle, report, and (natively) save the frame.
		_dive_pose(at)
		if frame == 150:
			print("UW at=", at, " camera_underwater=", water.is_camera_underwater(), " active=", water.is_underwater_effect_active(), " supported=", WaterSurface3D.is_underwater_effect_supported(), " depth=", water.get_camera_depth(), " signals=", dive_signals, " cam_y=", cam.position.y)
			print("FROZEN")
		if frame == 155 and not OS.has_feature("web"):
			var img := get_viewport().get_texture().get_image()
			var out: String = args.get("out", "/tmp") + "/native_dive_%s.png" % [args.get("name", str(at))]
			img.save_png(out)
			print("saved ", out)
			get_tree().quit()
		return
	var f := frame - 1
	_dive_pose(f)
	if water.is_underwater_effect_active():
		dive_active_frames += 1
	if args.has("lockstep"):
		print("STEP ", frame)
	if f >= DIVE_FRAMES:
		print("DIVE_DONE signals=", dive_signals, " active_frames=", dive_active_frames, " supported=", WaterSurface3D.is_underwater_effect_supported())
		mode = "done"
		if not OS.has_feature("web"):
			get_tree().quit()

func _bilerp(data: PackedByteArray, res: int, uv: Vector2) -> Vector3:
	var fx := uv.x * res
	var fy := uv.y * res
	var x0 := int(floor(fx))
	var y0 := int(floor(fy))
	var tx := fx - x0
	var ty := fy - y0
	var out := Vector3.ZERO
	for j in range(2):
		for i in range(2):
			var x := posmod(x0 + i, res)
			var y := posmod(y0 + j, res)
			var w := (tx if i == 1 else 1.0 - tx) * (ty if j == 1 else 1.0 - ty)
			var o := (y * res + x) * 8
			out += Vector3(data.decode_half(o), data.decode_half(o + 2), data.decode_half(o + 4)) * w
	return out

func _verify() -> void:
	if frame == 1:
		water.choppiness = 0.0
		water.time_scale = 0.0
		water.set_wave_time(37.5)
	if frame == 60:
		var tex = water.get_displacement_texture()
		var holder := verify_data
		RenderingServer.call_on_render_thread(func():
			var rd := RenderingServer.get_rendering_device()
			rd.texture_get_data_async(tex.texture_rd_rid, 0, func(d): holder["l0"] = d)
			rd.texture_get_data_async(tex.texture_rd_rid, 1, func(d): holder["l1"] = d))
	if frame == 160:
		var l0: PackedByteArray = verify_data.get("l0", PackedByteArray())
		var l1: PackedByteArray = verify_data.get("l1", PackedByteArray())
		print("VERIFY bytes ", l0.size(), " ", l1.size())
		if l0.is_empty() or l1.is_empty():
			print("VERIFY no data")
			return
		var q := int(args.get("q", "2"))
		var res: int = [128, 256, 256, 512][q]
		var tile: float = water.tile_size
		var rng := RandomNumberGenerator.new()
		rng.seed = 7
		var sum_sq := 0.0
		var err_sq := 0.0
		var max_err := 0.0
		var n := 400
		for i in range(n):
			var p := Vector2(rng.randf_range(-500, 500), rng.randf_range(-500, 500))
			var g0 := _bilerp(l0, res, p / tile)
			var g1 := _bilerp(l1, res, p / (tile / 4.0) + Vector2(0.37, 0.61))
			var gpu_h := g0.y + g1.y
			var cpu_h := water.get_height_at(Vector3(p.x, 0, p.y))
			var e := cpu_h - gpu_h
			sum_sq += gpu_h * gpu_h
			err_sq += e * e
			max_err = maxf(max_err, absf(e))
		print("VERIFY q=", q, " res=", res, " samples=", n, " gpu_rms=", sqrt(sum_sq / n), " err_rms=", sqrt(err_sq / n), " err_max=", max_err, " energy_fraction=", water.get_query_accuracy())
		verify_data.clear()
		mode = "done"
		if not OS.has_feature("web"):
			get_tree().quit()
