extends Node3D

# A scene for looking at the water module (see run.sh). Arguments after "--":
#   --state=calm|choppy|storm   --quality=0..3   --off   --shots=a,b,c (named camera poses)   --frames=N
#   --out=dir   --video=N (capture N frames at 30 fps of the first pose)   --bench=N (print frame stats)
#   --seed=N  --atmos (nothing)  --time=T (start wave time)

var water: WaterSurface3D
var cam: Camera3D
var buoy: MeshInstance3D
var args := {}
var frame := 0
var shot_list: PackedStringArray = []
var shot_index := 0
var out_dir := "/tmp"
var video_frames := 0
var bench_frames := 0
var frame_times: Array = []
var wall_times: Array = []
var settle := 90

const POSES := {
	"horizon": [Vector3(0, 5, 0), Vector3(40, 0, -300)],
	"close": [Vector3(-25, 3.5, 30), Vector3(20, 0, -10)],
	"shore": [Vector3(60, 7, 50), Vector3(150, 0, 0)],
	"low": [Vector3(0, 1.8, 0), Vector3(60, 1, -100)],
	"top": [Vector3(0, 60, 0), Vector3(30, 0, -20)],
	"flyby": [Vector3(0, 6, 0), Vector3(250, 0, 0)],
	"sand1": [Vector3(125, 2.5, 20), Vector3(165, -0.5, 0)],
	"sand2": [Vector3(145, 0.9, 6), Vector3(175, 0.0, -4)],
	"sand3": [Vector3(100, 5, 30), Vector3(170, -1.0, -10)],
	"sun": [Vector3(0, 4, 0), Vector3.ZERO],
	"sunlow": [Vector3(0, 2.5, 0), Vector3.ZERO],
	"sunclose": [Vector3(0, 6, 0), Vector3.ZERO],
	"under": [Vector3(60, 1.5, 20), Vector3(100, -1.0, 20)],
	"seabed": [Vector3(70, 3.0, 0), Vector3(95, -2.5, 0)],
}
var sun_node: DirectionalLight3D

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	out_dir = args.get("out", "/tmp")
	DirAccess.make_dir_recursive_absolute(out_dir)
	if args.has("quality"):
		RenderingServer.water_set_quality(int(args["quality"]))
	if args.has("off"):
		RenderingServer.water_set_enabled(false)
	if args.has("settle"):
		settle = int(args["settle"])
	video_frames = int(args.get("video", "0"))
	bench_frames = int(args.get("bench", "0"))
	shot_list = String(args.get("shots", "horizon")).split(",")
	_build_scene()
	if args.has("wire"):
		RenderingServer.set_debug_generate_wireframes(true)
		get_viewport().debug_draw = Viewport.DEBUG_DRAW_WIREFRAME
	print("water supported=", RenderingServer.is_water_supported(), " quality=", RenderingServer.water_get_quality(), " enabled=", RenderingServer.water_is_enabled())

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
	sun.rotation_degrees = Vector3(-float(args.get("sun_elev", "32")), float(args.get("sun_az", "62")), 0)
	sun_node = sun
	sun.light_energy = 1.6
	sun.shadow_enabled = true
	add_child(sun)

	water = WaterSurface3D.new()
	water.position.y = 0.0
	var state: String = args.get("state", "choppy")
	match state:
		"calm": water.sea_state = WaterSurface3D.SEA_STATE_CALM
		"storm": water.sea_state = WaterSurface3D.SEA_STATE_STORM
		_: water.sea_state = WaterSurface3D.SEA_STATE_CHOPPY
	if args.has("seed"):
		water.random_seed = int(args["seed"])
	if args.has("time"):
		water.set_wave_time(float(args["time"]))
	add_child(water)
	for i in range(int(args.get("copies", "0"))):
		var extra := WaterSurface3D.new()
		extra.sea_state = water.sea_state
		extra.position.y = 0.02 * (i + 1)
		add_child(extra)
	for kv in String(args.get("set", "")).split(",", false):
		var parts := kv.split(":", true, 1)
		var v: String = parts[1]
		if v == "true" or v == "false":
			water.set(parts[0], v == "true")
		elif v.begins_with("#"):
			water.set(parts[0], Color(v))
		else:
			water.set(parts[0], float(v))

	# A sloping beach, rising out of the sea towards +x, some rocks and a pier.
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
	if args.has("sand"):
		var sh := Shader.new()
		sh.code = FileAccess.get_file_as_string(String(args["sand"]))
		var sm2 := ShaderMaterial.new()
		sm2.shader = sh
		for kv in String(args.get("sandset", "")).split(",", false):
			var parts := kv.split(":", true, 1)
			sm2.set_shader_parameter(parts[0], float(parts[1]))
		beach.material_override = sm2
		plane.subdivide_width = 64
		plane.subdivide_depth = 64
	beach.rotation_degrees = Vector3(0, 0, 4.0)
	beach.position = Vector3(110, -3.0, 0)
	add_child(beach)
	var rock_mat := StandardMaterial3D.new()
	rock_mat.albedo_color = Color(0.3, 0.3, 0.32)
	rock_mat.roughness = 0.8
	for i in range(6):
		var r := MeshInstance3D.new()
		var s := SphereMesh.new()
		s.radius = 2.0 + i * 0.5
		s.height = s.radius * 2.0
		r.mesh = s
		r.material_override = rock_mat
		r.position = Vector3(70 + i * 9, 0.0, -30 + i * 14)
		add_child(r)
	var pier := MeshInstance3D.new()
	var pb := BoxMesh.new()
	pb.size = Vector3(60, 0.6, 3)
	pier.mesh = pb
	pier.material_override = bm
	pier.position = Vector3(30, 2.0, 40)
	add_child(pier)
	for i in range(8):
		var post := MeshInstance3D.new()
		var cm := CylinderMesh.new()
		cm.top_radius = 0.3
		cm.bottom_radius = 0.3
		cm.height = 8
		post.mesh = cm
		post.material_override = rock_mat
		post.position = Vector3(2 + i * 8, -1.5, 38.5)
		add_child(post)
	var red := StandardMaterial3D.new()
	red.albedo_color = Color(0.9, 0.1, 0.05)
	var tower := MeshInstance3D.new()
	var tb := BoxMesh.new()
	tb.size = Vector3(6, 22, 6)
	tower.mesh = tb
	tower.material_override = red
	tower.position = Vector3(-30, 11, -120)
	add_child(tower)

	buoy = MeshInstance3D.new()
	var bs := SphereMesh.new()
	bs.radius = 0.6
	bs.height = 1.2
	buoy.mesh = bs
	buoy.material_override = red
	add_child(buoy)

	cam = Camera3D.new()
	cam.fov = 75
	cam.far = 30000
	add_child(cam)
	cam.current = true
	# A fixed GPU load of overdraw in front of the camera, so the card holds its clocks whatever else is running and
	# the difference between two runs is the water.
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

var verify_data := {}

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

func _verify(_delta: float) -> void:
	# Compares the CPU height query with what the GPU wrote, with the time held still. Choppiness 0 so the height is
	# a plain sum over the cascades (the displaced position inversion is a separate matter).
	if frame == 1:
		water.choppiness = float(args.get("choppy", "0"))
		water.time_scale = 0.0
		water.set_wave_time(float(args.get("time", "37.5")))
	if frame == 30:
		var tex = water.get_displacement_texture()
		var holder := verify_data
		RenderingServer.call_on_render_thread(func():
			var rd := RenderingServer.get_rendering_device()
			holder["l0"] = rd.texture_get_data(tex.texture_rd_rid, 0)
			holder["l1"] = rd.texture_get_data(tex.texture_rd_rid, 1))
	if frame == 34:
		var l0: PackedByteArray = verify_data["l0"]
		var l1: PackedByteArray = verify_data["l1"]
		var res := 256
		var tile: float = water.tile_size
		var rng := RandomNumberGenerator.new()
		rng.seed = 7
		var sum_sq := 0.0
		var err_sq := 0.0
		var max_err := 0.0
		var n := 400
		var lambda: float = water.choppiness
		for i in range(n):
			var p := Vector2(rng.randf_range(-500, 500), rng.randf_range(-500, 500))
			var g0 := _bilerp(l0, res, p / tile + Vector2(0, 0))
			var g1 := _bilerp(l1, res, p / (tile / 4.0) + Vector2(0.37, 0.61))
			var gpu_h := g0.y + g1.y
			var cpu_h := water.get_height_at(Vector3(p.x, 0, p.y))
			if lambda > 0.0:
				# Compare as a surface point: the GPU surface point that starts at p sits at p + lambda D, where the CPU
				# is asked for the height.
				var d := Vector3(g0.x + g1.x, 0, g0.z + g1.z)
				cpu_h = water.get_height_at(Vector3(p.x + d.x, 0, p.y + d.z))
			var e := cpu_h - gpu_h
			sum_sq += gpu_h * gpu_h
			err_sq += e * e
			max_err = maxf(max_err, absf(e))
		print("VERIFY lambda=", lambda, " samples=", n, " gpu_rms=", sqrt(sum_sq / n), " err_rms=", sqrt(err_sq / n), " err_max=", max_err, " energy_fraction=", water.get_query_accuracy())
		get_tree().quit()

func _set_pose(name: String) -> void:
	var p: Array = POSES[name]
	cam.position = p[0]
	var target: Vector3 = p[1]
	if name.begins_with("sun"):
		var d := -sun_node.global_transform.basis.z
		target = cam.position + Vector3(-d.x, 0.0, -d.z).normalized() * 300.0 + Vector3(0, float(args.get("pitch", "0")), 0)
	cam.look_at(target)

var dump_data := {}

func _dump_shore() -> void:
	if frame == 150:
		var tg = water.get_shore_ground_texture()
		var tw = water.get_shore_wave_texture()
		var ts = water.get_shore_swash_texture()
		var holder := dump_data
		RenderingServer.call_on_render_thread(func():
			var rd := RenderingServer.get_rendering_device()
			holder["g"] = rd.texture_get_data(tg.texture_rd_rid, 0)
			holder["w"] = rd.texture_get_data(tw.texture_rd_rid, 0)
			holder["s"] = rd.texture_get_data(ts.texture_rd_rid, 0))
	if frame == 154:
		var n := 512
		var g: PackedByteArray = dump_data["g"]
		var w: PackedByteArray = dump_data["w"]
		var sw: PackedByteArray = dump_data["s"]
		n = int(sqrt(g.size() / 16.0))
		print("DUMP size ", n)
		# crop around the beach: x from 0.25..0.95 of the window, central rows
		var out := Image.create(n, n, false, Image.FORMAT_RGB8)
		var out2 := Image.create(n, n, false, Image.FORMAT_RGB8)
		var out3 := Image.create(n, n, false, Image.FORMAT_RGB8)
		var gmin := 1e9
		var gmax := -1e9
		for i in range(n * n):
			var h := g.decode_float(i * 16)
			if h > -9000.0:
				gmin = minf(gmin, h)
				gmax = maxf(gmax, h)
		print("DUMP ground range ", gmin, " ", gmax)
		for y in range(n):
			for x in range(n):
				var i := y * n + x
				var h := g.decode_float(i * 16)
				var v := clampf((h - gmin) / maxf(gmax - gmin, 0.001), 0, 1)
				out.set_pixel(x, y, Color(v, v, v) if h > -9000.0 else Color(0, 0, 0.5))
				var eta := w.decode_half(i * 8)
				var foam := w.decode_half(i * 8 + 6)
				out2.set_pixel(x, y, Color(clampf(0.5 + eta, 0, 1), clampf(0.5 + eta, 0, 1), clampf(foam, 0, 1)))
				var peak := sw.decode_half(i * 8)
				var now := sw.decode_half(i * 8 + 2)
				var left := sw.decode_half(i * 8 + 4)
				out3.set_pixel(x, y, Color(clampf(peak * 2.0 + 0.5, 0, 1), clampf(now * 2.0 + 0.5, 0, 1), left))
		out.save_png("%s/dump_ground.png" % out_dir)
		out2.save_png("%s/dump_wave.png" % out_dir)
		out3.save_png("%s/dump_swash.png" % out_dir)
		get_tree().quit()

var slope_data := {}

func _slopes() -> void:
	if frame == 1:
		water.time_scale = 0.0
		water.set_wave_time(41.0)
	if frame == 30:
		var tex = water.get_normal_texture()
		var holder := slope_data
		var layers := 4 if int(args.get("quality", "3")) >= 2 else 3
		RenderingServer.call_on_render_thread(func():
			var rd := RenderingServer.get_rendering_device()
			for l in range(layers):
				holder[l] = rd.texture_get_data(tex.texture_rd_rid, l))
	if frame == 34:
		var res := 512 if int(args.get("quality", "3")) == 3 else 256
		var tot := Vector3.ZERO
		for l in slope_data.keys():
			var d: PackedByteArray = slope_data[l]
			var xx := 0.0
			var zz := 0.0
			var xz := 0.0
			for i in range(res * res):
				var sx := d.decode_half(i * 8)
				var sz := d.decode_half(i * 8 + 2)
				xx += sx * sx
				zz += sz * sz
				xz += sx * sz
			print("SLOPES cascade ", l, " gpu mean(sx2,sz2,sxsz)=", xx / (res * res), " ", zz / (res * res), " ", xz / (res * res))
			tot += Vector3(xx, zz, xz) / (res * res)
		print("SLOPES gpu total ", tot, " spectrum ", water.get_slope_variance())
		get_tree().quit()

var chk := {}

func _shorecheck() -> void:
	_set_pose("shore")
	if frame == 1:
		water.sea_state = WaterSurface3D.SEA_STATE_CUSTOM
		water.wind_speed = 0.3
		water.swell = 0.0
		water.choppiness = 0.0
		water.time_scale = 0.0
		water.set_wave_time(12.3)
	if frame == 120:
		var tw = water.get_shore_wave_texture()
		var holder := chk
		RenderingServer.call_on_render_thread(func():
			var rd := RenderingServer.get_rendering_device()
			holder["w"] = rd.texture_get_data(tw.texture_rd_rid, 0))
	if frame == 125:
		var w: PackedByteArray = chk["w"]
		var n := int(sqrt(w.size() / 8.0))
		var texel := 1024.0 / n
		var origin := Vector2(round(60.0 / texel) * texel, round(50.0 / texel) * texel) - Vector2(512, 512)
		var rng := RandomNumberGenerator.new()
		rng.seed = 5
		var se := 0.0
		var sg := 0.0
		var mx := 0.0
		var cnt := 0
		for i in range(4000):
			var p := Vector2(rng.randf_range(120, 200), rng.randf_range(-60, 60))
			var uv := (p - origin) / texel - Vector2(0.5, 0.5)
			var x0 := int(floor(uv.x))
			var y0 := int(floor(uv.y))
			var tx := uv.x - x0
			var ty := uv.y - y0
			var g := 0.0
			for j in range(2):
				for k in range(2):
					var wgt := (tx if k == 1 else 1.0 - tx) * (ty if j == 1 else 1.0 - ty)
					g += w.decode_half(((y0 + j) * n + (x0 + k)) * 8) * wgt
			if absf(g) < 0.002:
				continue
			var c := water.get_height_at(Vector3(p.x, 0, p.y))
			se += (c - g) * (c - g)
			sg += g * g
			mx = maxf(mx, absf(c - g))
			cnt += 1
		print("SHORECHECK points=", cnt, " gpu_rms=", sqrt(sg / maxf(cnt, 1)), " err_rms=", sqrt(se / maxf(cnt, 1)), " err_max=", mx)
		get_tree().quit()

func _process(delta: float) -> void:
	frame += 1
	if args.has("shorecheck"):
		_shorecheck()
		return
	if args.has("slopes"):
		_slopes()
		return
	if args.has("dumpshore"):
		_set_pose("shore")
		_dump_shore()
		return
	var bp := Vector3(8.0, 0.0, -18.0)
	buoy.position = Vector3(bp.x, water.get_height_at(bp), bp.z)
	if args.has("switch"):
		_set_pose("close")
		var plan := {60: 3, 120: 0, 180: -1, 240: -2, 300: 1}
		if plan.has(frame):
			var v: int = plan[frame]
			if v >= 0:
				RenderingServer.water_set_quality(v)
			else:
				RenderingServer.water_set_enabled(v == -2)
		if frame % 30 == 0:
			print("SWITCH frame=", frame, " quality=", RenderingServer.water_get_quality(), " enabled=", RenderingServer.water_is_enabled(), " sim_active=", water.is_simulation_active(), " h=", water.get_height_at(Vector3(5, 0, 5)))
		if frame == 330:
			get_viewport().get_texture().get_image().save_png("%s/switch_end.png" % out_dir)
			get_tree().quit()
		return
	if args.has("qbench"):
		if frame == 5:
			var t0 := Time.get_ticks_usec()
			var acc := 0.0
			for i in range(20000):
				acc += water.get_height_at(Vector3(i * 0.37, 0, i * 0.11))
			var t1 := Time.get_ticks_usec()
			var pts := PackedVector3Array()
			for i in range(1000):
				pts.append(Vector3(i * 0.37, 0, i * 0.11))
			var t2 := Time.get_ticks_usec()
			var hs := water.get_heights_at(pts)
			var t3 := Time.get_ticks_usec()
			print("QBENCH get_height_at: ", (t1 - t0) / 20000.0, " us each (incl. script call); get_heights_at 1000 points: ", (t3 - t2) / 1000.0, " us each; checksum ", acc + hs[0])
			get_tree().quit()
		return
	if args.has("verify"):
		_verify(delta)
		return
	if bench_frames > 0:
		_set_pose(shot_list[0])
		if args.has("recapture") and frame % int(args["recapture"]) == 0:
			water.request_shore_capture()
		var rid := get_viewport().get_viewport_rid()
		if frame == 2:
			RenderingServer.viewport_set_measure_render_time(rid, true)
		if frame > settle:
			frame_times.append(RenderingServer.viewport_get_measured_render_time_gpu(rid))
			wall_times.append(delta * 1000.0)
		if frame > settle + bench_frames:
			frame_times.sort()
			var n := frame_times.size()
			wall_times.sort()
			print("WALL frame_ms median=", wall_times[n / 2], " p10=", wall_times[int(n * 0.1)], " min=", wall_times[0], " p99=", wall_times[int(n * 0.99)], " max=", wall_times[n - 1])
			print("BENCH gpu_ms median=", frame_times[n / 2], " p10=", frame_times[int(n * 0.1)], " min=", frame_times[0], " frames=", n)
			get_tree().quit()
		return
	if video_frames > 0:
		_set_pose(shot_list[0])
		var f := frame - settle
		if args.has("fly") and f > 0:
			# drift along the coast at fly m/s (30 fps fixed), looking slightly out to sea
			cam.position = Vector3(-20.0 + float(args["fly"]) * f / 30.0, cam.position.y, 10.0)
			cam.look_at(cam.position + Vector3(0.3, -0.12, -1.0))
		if f > 0 and f <= video_frames:
			get_viewport().get_texture().get_image().save_png("%s/v_%04d.png" % [out_dir, f])
		if f > video_frames:
			get_tree().quit()
		return
	_set_pose(shot_list[shot_index])
	if frame == settle + shot_index * 8 + 6:
		var img := get_viewport().get_texture().get_image()
		var path := "%s/%s_%s.png" % [out_dir, args.get("name", "shot"), shot_list[shot_index]]
		img.save_png(path)
		print("saved ", path)
		shot_index += 1
		if shot_index >= shot_list.size():
			print("sim_active=", water.is_simulation_active(), " query_accuracy=", water.get_query_accuracy())
			get_tree().quit()
