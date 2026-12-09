extends Node3D
# Flies a long track of streamed sections. Args after --:
#   mode=sync|threaded  speed=250  secs=40  ahead=3  out=/path.csv  nsec=24  hold=1
const SECTION_LEN := 250.0

var mode := "threaded"
var speed := 250.0
var secs := 40.0
var ahead := 3
var out := "/tmp/fly.csv"
var nsec := 24
var sdir := "sections"
var attach_ms := -1.0
var hud_on := false
var hud: Control
var bars: Array = []
var recent: Array = []
var bar_max := 0.0
var label_text := ""
var streamer: SectionStreamer
var sids := {}
var ready_count := 0
var cam: Camera3D
var holder: Node
var loaded := {}      # idx -> Node
var requested := {}   # idx -> true
var rows: PackedStringArray = []
var t := 0.0
var last_us := 0
var ops_us := 0
var ops_desc := ""
var frame := 0
var vp: RID
var startup_sections := 2
var subvp := OS.get_environment("SUBVP") != ""
var sub_threads := true

func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		var q = JavaScriptBridge.eval("location.search.substring(1)")
		if q is String and q != "":
			args = PackedStringArray(Array(q.split("&")))
	for a in args:
		var kv := a.split("=")
		match kv[0]:
			"mode": mode = kv[1]
			"speed": speed = float(kv[1])
			"secs": secs = float(kv[1])
			"ahead": ahead = int(kv[1])
			"out": out = kv[1]
			"nsec": nsec = int(kv[1])
			"dir": sdir = kv[1]
			"quality": RenderingServer.streaming_set_quality(int(kv[1]))
			"attach": attach_ms = float(kv[1])
			"hud": hud_on = kv[1] == "1"
			"label": label_text = kv[1]
			"subvp": subvp = kv[1] == "1"
			"subthreads": sub_threads = kv[1] == "1"
	holder = self
	if subvp:
		var c := SubViewportContainer.new()
		add_child(c)
		var sv := SubViewport.new()
		sv.size = Vector2i(1920, 1080)
		sv.render_target_update_mode = SubViewport.UPDATE_ALWAYS
		c.add_child(sv)
		holder = sv
	cam = Camera3D.new()
	cam.fov = 90
	cam.far = 3000
	cam.position = Vector3(0, 70, 0)
	holder.add_child(cam)
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.directional_shadow_max_distance = 600
	holder.add_child(sun)
	var we := WorldEnvironment.new()
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	we.environment = env
	holder.add_child(we)
	var vpn: Viewport = holder.get_viewport() if holder != self else get_viewport()
	vp = vpn.get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	for i in startup_sections:
		_instance(i, load("res://" + sdir + "/section_%d.scn" % i))
	if mode == "streamer":
		streamer = SectionStreamer.new()
		streamer.attach_budget_ms = attach_ms
		add_child(streamer)
		streamer.section_ready.connect(func(_id, _n): ready_count += 1)
	if hud_on:
		var layer := CanvasLayer.new()
		add_child(layer)
		hud = Control.new()
		hud.set_script(load("res://hud.gd"))
		hud.fly = self
		layer.add_child(hud)
	rows.append("frame,t,wall_ms,ops_ms,cpu_ms,gpu_ms,phys_ms,vram_mb,loaded,ops")
	last_us = Time.get_ticks_usec()

var staged: Array = []   # [root, children[]]

func _stage_step() -> void:
	if staged.is_empty():
		return
	var st = staged[0]
	var root: Node = st[0]
	var kids: Array = st[1]
	if kids.is_empty():
		staged.pop_front()
		return
	var c: Node = kids.pop_front()
	var t0 := Time.get_ticks_usec()
	root.add_child(c)
	var d := Time.get_ticks_usec() - t0
	_op("add " + str(c.name), t0)

func _instance_staged(i: int, ps: PackedScene) -> void:
	var n: Node3D = ps.instantiate()
	n.position = Vector3(0, 0, -i * SECTION_LEN)
	var kids: Array = []
	while n.get_child_count() > 0:
		var c := n.get_child(n.get_child_count() - 1)
		n.remove_child(c)
		kids.push_front(c)
	holder.add_child(n)
	loaded[i] = n
	staged.append([n, kids])

func _instance(i: int, ps: PackedScene) -> void:
	if OS.has_feature("web"):
		JavaScriptBridge.eval("(window.flyMarks = window.flyMarks || []).push(['instance', %d, performance.now()])" % i)
	var t0 := Time.get_ticks_usec()
	var n: Node3D = ps.instantiate()
	_op("instantiate", t0)
	n.position = Vector3(0, 0, -i * SECTION_LEN)
	t0 = Time.get_ticks_usec()
	holder.add_child(n)
	_op("add_child", t0)
	loaded[i] = n

func _op(name: String, t0: int) -> void:
	var d := Time.get_ticks_usec() - t0
	ops_us += d
	if d > 1000:
		ops_desc += "%s:%.1f " % [name, d / 1000.0]

func _process(delta: float) -> void:
	var now := Time.get_ticks_usec()
	var wall := (now - last_us) / 1000.0
	last_us = now
	if frame > 0:
		rows.append("%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.1f,%d,%s" % [frame, t, wall, ops_us / 1000.0,
			RenderingServer.viewport_get_measured_render_time_cpu(vp) + RenderingServer.get_frame_setup_time_cpu(),
			RenderingServer.viewport_get_measured_render_time_gpu(vp),
			Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS) * 1000.0,
			Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576.0, loaded.size(), ops_desc])
	if hud_on and frame > 3:
		recent.append(wall)
		if recent.size() > 90:
			recent.pop_front()
		var srt := recent.duplicate()
		srt.sort()
		var work := maxf(0.0, wall - srt[srt.size() / 2])
		bars.append(work)
		if bars.size() > 300:
			bars.pop_front()
		hud.queue_redraw()
	ops_us = 0
	ops_desc = ""
	frame += 1
	t += delta
	cam.position.z -= speed * delta
	cam.position.y = 70 + sin(t * 0.5) * 15
	if t > 1.0 or true:
		_stream()
	if t > secs:
		var f := FileAccess.open(out, FileAccess.WRITE)
		f.store_string("\n".join(rows))
		f.close()
		print("STATS ", RenderingServer.streaming_get_stats(), " supported=", RenderingServer.streaming_is_supported(), " quality=", RenderingServer.streaming_get_quality())
		if OS.has_feature("web"):
			JavaScriptBridge.eval("window.flyDone = true")
			set_process(false)
			return
		get_tree().quit()

func _stream() -> void:
	var cur := int(-cam.position.z / SECTION_LEN)
	if mode == "stage":
		_stage_step()
	if mode == "streamer":
		for i in range(cur, cur + ahead + 1):
			if not sids.has(i):
				var xf := Transform3D(Basis(), Vector3(0, 0, -i * SECTION_LEN))
				var t0 := Time.get_ticks_usec()
				sids[i] = streamer.load_section("res://" + sdir + "/section_%d.scn" % (i % nsec), holder, xf)
				_op("req", t0)
		for i in sids.keys():
			if i < cur - 1:
				var t0 := Time.get_ticks_usec()
				streamer.unload_section(sids[i])
				sids.erase(i)
				_op("unload", t0)
		loaded = {}
		for i in sids:
			if streamer.is_section_ready(sids[i]):
				loaded[i] = true
		return
	for i in range(cur, cur + ahead + 1):
		var idx := i % nsec  # wrap the data, not the position
		if loaded.has(i) or i < 0:
			continue
		var path := "res://" + sdir + "/section_%d.scn" % idx
		if mode == "sync":
			if i <= cur + 1:
				var t0 := Time.get_ticks_usec()
				var ps: PackedScene = load(path)
				_op("load", t0)
				t0 = Time.get_ticks_usec()
				_instance(i, ps)
		else:
			if not requested.has(i):
				requested[i] = true
				var t0 := Time.get_ticks_usec()
				ResourceLoader.load_threaded_request(path, "", sub_threads)
				_op("req", t0)
			else:
				if ResourceLoader.load_threaded_get_status(path) == ResourceLoader.THREAD_LOAD_LOADED:
					var t0 := Time.get_ticks_usec()
					var ps: PackedScene = ResourceLoader.load_threaded_get(path)
					_op("get", t0)
					t0 = Time.get_ticks_usec()
					if mode == "stage":
						_instance_staged(i, ps)
					else:
						_instance(i, ps)
	for i in loaded.keys():
		if i < cur - 1:
			var t0 := Time.get_ticks_usec()
			loaded[i].queue_free()
			loaded.erase(i)
			requested.erase(i)
			_op("free", t0)
