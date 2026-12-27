extends Node2D
# Light bench (webgpu_tests/lighting_2d/bench, board tasks 538 and 537): N PointLight2D over a field of 510 sprites.
# Args after "--": n_lights shadow(0/1) occluders normal(0/1) [texture_scale [selection(0 importance, 1 list) [order_independent(0/1) [environment]]]]
# environment (phase 6, board task 543): none (no node), off (a LightingEnvironment2D with both effects off), offv (off, lights with a volumetric intensity: the beams are culled), ao, beam, dust (beams with a
# scrolling dust texture), both (ao and beams). Lights get a volumetric intensity of 1 for beam, dust and both.
# A texture_scale of 6 makes every light reach every sprite, so with more than 15 lights every item is over the per-item limit.
# Emission (phase 5, board task 542): the environment word emit_none, emit_map or emit_shader makes every sprite a CanvasTexture
# (emit_none: no map, the control), a CanvasTexture with an emission map, or a sprite with a shader that writes EMISSION. An engine
# without phase 5 runs emit_none only (run_emission_media.sh).
# Two more, for the shadow filter's cost (board task 541): filter (0 None, 1 PCF5 (the default), 2 PCF13, 3 Contact) and the source
# size of Contact lights (px).
# Three words anywhere in the arguments, for the SDF's cost (board task 1036): "vp4k" renders a 3840x2160 viewport whatever the
# window is, with a camera zoom of 2 so the scene covers it; "sdfp" adds 100,000 GPUParticles2D colliding with the 2D SDF and
# measures 600 frames after the first 120; "forever" never quits (a web page timed from outside). A web export takes the
# arguments from the page's query, comma separated: ?a=4,0,60,0,1,1,0,ao,vp4k,sdfp,forever
var n := 0
var shadow := false
var n_occ := 0
var use_normal := false
var light_scale := 1.0
var selection := 1
var oi := false
var env := "none"
var emit := ""
var tiled := false
var filter := 1
var source_size := 12.0
var frames := 0
var cpu: Array = []
var gpu: Array = []
var t0 := 0
var particles_sdf := false
var forever := false

func _ready() -> void:
	var a := OS.get_cmdline_user_args()
	if a.is_empty() and OS.has_feature("web"):
		a = str(JavaScriptBridge.eval("new URLSearchParams(location.search).get('a') || ''")).split(",", false)
	var vp4k := a.has("vp4k")
	particles_sdf = a.has("sdfp")
	forever = a.has("forever")
	for word in ["vp4k", "sdfp", "forever"]:
		if a.has(word):
			a.remove_at(a.find(word))
	# "tiled" anywhere in the arguments turns rendering/2d/lighting/tiled_lights on (phase 11, board task 546; an engine without it ignores it).
	var at := a.find("tiled")
	if at >= 0:
		tiled = true
		a.remove_at(at)
	n = int(a[0]); shadow = a[1] == "1"; n_occ = int(a[2]); use_normal = a[3] == "1"
	if a.size() > 4: light_scale = float(a[4])
	if a.size() > 5: selection = int(a[5])
	if a.size() > 6: oi = a[6] == "1"
	# Args 8 on: the shadow filter and source size (task 541) and/or the environment (task 543). An environment is a word, a
	# filter a number, so run_media_env.sh (environment in 8th place) and run_filters_media.sh (filter, size) both work.
	var rest := a.slice(7)
	if rest.size() > 0 and rest[0].is_valid_int():
		filter = int(rest[0])
		if rest.size() > 1: source_size = float(rest[1])
		rest = rest.slice(2)
	if rest.size() > 0: env = rest[0]
	if env.begins_with("emit_"):
		emit = env
		env = "none"
	# Settings of the fork's 2D lighting work; an engine without it ignores them (and behaves as selection 1, oi 0).
	ProjectSettings.set_setting("rendering/2d/lighting/light_selection", selection)
	ProjectSettings.set_setting("rendering/2d/lighting/order_independent_blend", oi)
	tiled = tiled or bool(ProjectSettings.get_setting("rendering/2d/lighting/tiled_lights", false)) # or the project's own (run_tiled_media.sh)
	ProjectSettings.set_setting("rendering/2d/lighting/tiled_lights", tiled)
	var img := Image.create(64, 64, false, Image.FORMAT_RGBA8)
	for y in 64:
		for x in 64:
			var c := Color.from_hsv(float((x / 8 + y / 8) % 7) / 7.0, 0.3, 0.7)
			img.set_pixel(x, y, c)
	var tex := ImageTexture.create_from_image(img)
	var ct: Texture2D = tex
	if use_normal:
		var nimg := Image.create(64, 64, false, Image.FORMAT_RGBA8)
		for y in 64:
			for x in 64:
				var dx := (x % 16) - 8.0
				var dy := (y % 16) - 8.0
				var v := Vector3(dx, dy, 6.0).normalized()
				nimg.set_pixel(x, y, Color(v.x * 0.5 + 0.5, v.y * 0.5 + 0.5, v.z * 0.5 + 0.5))
		var c := CanvasTexture.new()
		c.diffuse_texture = tex
		c.normal_texture = ImageTexture.create_from_image(nimg)
		ct = c
	var emission_material: ShaderMaterial = null
	if emit != "":
		var ec := CanvasTexture.new()
		ec.diffuse_texture = tex
		if use_normal:
			ec.normal_texture = (ct as CanvasTexture).normal_texture
		if emit == "emit_map":
			ec.set("emission_texture", tex)
		ct = ec
		if emit == "emit_shader":
			var sh := Shader.new()
			sh.code = "shader_type canvas_item;\nvoid fragment() { EMISSION = COLOR.rgb * 0.5; }\n"
			emission_material = ShaderMaterial.new()
			emission_material.shader = sh
	for ty in 17:
		for tx in 30:
			var s := Sprite2D.new()
			s.texture = ct
			if emission_material != null:
				s.material = emission_material
			s.centered = false
			s.position = Vector2(tx * 64, ty * 64)
			add_child(s)
	var lt := GradientTexture2D.new()
	lt.fill = GradientTexture2D.FILL_RADIAL
	lt.fill_from = Vector2(0.5, 0.5)
	lt.fill_to = Vector2(1.0, 0.5)
	lt.width = 256
	lt.height = 256
	var g := Gradient.new()
	g.set_color(0, Color(1, 1, 1, 1))
	g.set_color(1, Color(0, 0, 0, 1))
	lt.gradient = g
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for i in n:
		var l := PointLight2D.new()
		l.texture = lt
		l.texture_scale = light_scale
		l.energy = 0.6
		l.color = Color.from_hsv(rng.randf(), 0.5, 1.0)
		l.position = Vector2(rng.randf_range(0, 1920), rng.randf_range(0, 1080))
		l.shadow_enabled = shadow
		l.shadow_filter = filter as Light2D.ShadowFilter
		if filter == 3:
			l.set("shadow_source_size", source_size)
		l.height = 40.0
		if env in ["beam", "dust", "both", "offv"]:
			l.set("volumetric_intensity", 1.0) # An engine without phase 6 has no such property and ignores it.
		add_child(l)
	for i in n_occ:
		var o := LightOccluder2D.new()
		var p := OccluderPolygon2D.new()
		p.polygon = PackedVector2Array([Vector2(-20, -20), Vector2(20, -20), Vector2(20, 20), Vector2(-20, 20)])
		o.occluder = p
		o.position = Vector2(rng.randf_range(0, 1920), rng.randf_range(0, 1080))
		add_child(o)
	if env != "none" and ClassDB.class_exists("LightingEnvironment2D"):
		var e: Node = ClassDB.instantiate("LightingEnvironment2D")
		e.set("ambient_occlusion_enabled", env in ["ao", "both"])
		e.set("ambient_occlusion_radius", 48.0)
		e.set("volumetric_enabled", env in ["beam", "dust", "both"])
		if env == "dust":
			var noise := NoiseTexture2D.new()
			noise.noise = FastNoiseLite.new()
			noise.seamless = true
			noise.width = 256
			noise.height = 256
			e.set("volumetric_dust_texture", noise)
		add_child(e)
	if env != "none" or a.size() > 7:
		# Ambient only matters to AO: a CanvasModulate so there is an ambient term to darken (also in the "none" rows, for a fair compare).
		var cm := CanvasModulate.new()
		cm.color = Color(0.6, 0.6, 0.6)
		add_child(cm)
	if vp4k:
		get_window().content_scale_mode = Window.CONTENT_SCALE_MODE_VIEWPORT
		get_window().content_scale_size = Vector2i(3840, 2160)
		var camera := Camera2D.new()
		camera.anchor_mode = Camera2D.ANCHOR_MODE_FIXED_TOP_LEFT
		camera.zoom = Vector2(2, 2)
		add_child(camera)
	if particles_sdf:
		add_particles()
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	t0 = Time.get_ticks_usec()

# Falling over the whole scene and landing on the occluders, one step of the particle shader a frame.
func add_particles() -> void:
	var material := ParticleProcessMaterial.new()
	material.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
	material.emission_box_extents = Vector3(960, 540, 0)
	material.gravity = Vector3(0, 200, 0)
	material.collision_mode = ParticleProcessMaterial.COLLISION_RIGID
	material.collision_friction = 0.2
	var particles := GPUParticles2D.new()
	particles.process_material = material
	particles.amount = 100000
	particles.lifetime = 2.0
	particles.preprocess = 2.0
	particles.fixed_fps = 0
	particles.use_fixed_seed = true
	particles.seed = 7
	particles.collision_base_size = 2.0
	particles.visibility_rect = Rect2(-1920, -1080, 3840, 2160)
	particles.position = Vector2(960, 540)
	add_child(particles)

func _process(_d: float) -> void:
	frames += 1
	var first := 120 if particles_sdf else 60
	var last := 720 if particles_sdf else 360
	if particles_sdf and frames == first:
		t0 = Time.get_ticks_usec()
	if forever:
		return
	if frames > first:
		var vp := get_viewport().get_viewport_rid()
		cpu.append(RenderingServer.viewport_get_measured_render_time_cpu(vp) + RenderingServer.get_frame_setup_time_cpu())
		gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(vp))
	if frames == last:
		var dt := (Time.get_ticks_usec() - t0) / 1000.0
		cpu.sort(); gpu.sort()
		print("RESULT lights=%d shadow=%s occ=%d normal=%s scale=%.1f sel=%d oi=%s env=%s filter=%d tiled=%s frame_ms=%.2f cpu_med=%.2f gpu_med=%.2f dropped=%d" % [n, shadow, n_occ, use_normal, light_scale, selection, oi, env if emit == "" else emit, filter, tiled, dt / (last - first if particles_sdf else last), cpu[cpu.size() / 2], gpu[gpu.size() / 2], int(RenderingServer.get_rendering_info(12 as RenderingServer.RenderingInfo))])
		get_tree().quit()
