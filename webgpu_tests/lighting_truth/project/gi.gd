extends Node
# The lighting truth tier's scene (webgpu_tests/lighting_truth): two rooms, a window, a doorway, props and head-sized
# spheres from scene.json, rendered with one bounce light method per variant and camera and saved linear.
#
# Native: args after --: <outdir> <variants,csv> <cams,csv> [walk]. With walk, each camera is reached on foot from room A,
# through the doorway, a step a frame, instead of jumping there (the scroll test). Saves <variant>_<cam>.f32 (raw RGB float32, top row first,
# the window's size) and the same picture as EXR.
# Bench: args after --: <outdir> bench. Ray traced GI at High (LIGHTING_TRUTH_BENCH=rtgi_low for another quality) at the
# window's starting size (run it at 1920x1080 with --gpu-profile), shown in a window a quarter of it, from the two room A
# cameras: prints BENCH {"gi_ms": the ray traced passes' GPU time, "frame_ms": the whole frame's}.
# GODOT_RT_SKIP=skyocclusion in the environment gives the arm without the off screen hits' sky rays.
# LIGHTING_TRUTH_MOVE=1 keeps the camera and the crate moving, for the cost in a moving scene (with the world radiance cache,
# new cells all the time).
# Web: the variants come from the page's query (?variants=a,b&cams=c,d&walk=1), and each picture is downloaded from the page as
# <variant>_<cam>.f32 (at half size) with window.lightingTruthDone set at the end.

var S: Dictionary
var env: Environment
var cam: Camera3D
var sun: DirectionalLight3D
var world: Node3D
var voxel: VoxelGI
var mirror: MeshInstance3D
var outdir := ""
var root: Window

func lin(c: Array) -> Color:
	return Color(c[0], c[1], c[2]).linear_to_srgb()

func mat(c: Array) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = lin(c)
	m.roughness = 1.0
	m.metallic_specular = 0.0
	m.diffuse_mode = BaseMaterial3D.DIFFUSE_LAMBERT
	return m

func v3(a: Array) -> Vector3:
	return Vector3(a[0], a[1], a[2])

func build() -> void:
	world = Node3D.new()
	add_child(world)
	env = Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = lin(S.sky.color)
	env.background_energy_multiplier = S.sky.energy
	env.ambient_light_source = Environment.AMBIENT_SOURCE_BG
	env.reflected_light_source = Environment.REFLECTION_SOURCE_BG
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var we := WorldEnvironment.new()
	we.environment = env
	world.add_child(we)
	sun = DirectionalLight3D.new()
	sun.light_color = lin(S.sun.color)
	sun.light_energy = S.sun.energy
	sun.shadow_enabled = true
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
	sun.directional_shadow_max_distance = 30.0
	sun.light_angular_distance = 0.0
	sun.shadow_bias = 0.03
	sun.shadow_normal_bias = 1.0
	world.add_child(sun)
	var d := v3(S.sun.dir_to_light).normalized()
	sun.look_at_from_position(d * 20.0, Vector3.ZERO, Vector3.UP)
	for b: Dictionary in S.boxes:
		var mi := MeshInstance3D.new()
		var bm := BoxMesh.new()
		bm.size = v3(b.size)
		bm.material = mat(b.color)
		mi.mesh = bm
		mi.position = v3(b.center)
		mi.rotation_degrees.y = b.rot_y
		mi.name = b.name
		mi.gi_mode = GeometryInstance3D.GI_MODE_STATIC
		world.add_child(mi)
	for s: Dictionary in S.spheres:
		var mi := MeshInstance3D.new()
		var sm := SphereMesh.new()
		sm.radius = s.radius
		sm.height = s.radius * 2.0
		sm.radial_segments = 64
		sm.rings = 32
		sm.material = mat(s.color)
		mi.mesh = sm
		mi.position = v3(s.center)
		mi.name = s.name
		mi.gi_mode = GeometryInstance3D.GI_MODE_STATIC
		world.add_child(mi)
	cam = Camera3D.new()
	cam.fov = S.vfov
	cam.near = 0.05
	cam.far = 100.0
	world.add_child(cam)
	cam.make_current()

# What the preset variants change that the other variants assume: put back before each variant.
const PRESET_PROJECT_SETTINGS := ["rendering/lights_and_shadows/contact_shadow/enabled"]

func reset() -> void:
	ProjectSettings.set_setting("rendering/raytracing/world_radiance_cache", false)
	ProjectSettings.set_setting("rendering/raytracing/global_illumination/environment_rays", 0)
	for setting: String in PRESET_PROJECT_SETTINGS:
		ProjectSettings.set_setting(setting, false)
	root.shadow_clipmap_quality = Viewport.SHADOW_CLIPMAP_QUALITY_OFF
	RenderingServer.gi_set_use_half_resolution(false)
	env.sdfgi_cascades = 4
	root.positional_shadow_atlas_size = 4096
	root.set_positional_shadow_atlas_quadrant_subdiv(0, Viewport.SHADOW_ATLAS_QUADRANT_SUBDIV_4)
	RenderingServer.environment_set_ssao_method(RenderingServer.ENV_SSAO_METHOD_ASSAO)
	RenderingServer.directional_shadow_atlas_set_size(4096, true)
	sun.directional_shadow_split_1 = 0.1
	sun.directional_shadow_split_2 = 0.2
	sun.directional_shadow_split_3 = 0.5
	sun.shadow_enabled = true
	env.sdfgi_read_sky_light = true
	env.sdfgi_min_cell_size = 0.2
	env.sdfgi_use_occlusion = false
	env.sdfgi_y_scale = Environment.SDFGI_Y_SCALE_75_PERCENT
	env.ssao_enabled = false
	env.ssil_enabled = false
	env.sdfgi_enabled = false
	env.ambient_light_source = Environment.AMBIENT_SOURCE_BG
	env.ambient_light_energy = 1.0
	env.ssao_radius = 1.0
	env.ssao_intensity = 2.0
	env.ssil_radius = 5.0
	env.ssil_intensity = 1.0
	sun.visible = true
	sun.light_indirect_energy = 1.0
	root.raytracing_global_illumination = Viewport.RAYTRACING_QUALITY_OFF
	root.raytracing_ambient_occlusion = Viewport.RAYTRACING_QUALITY_OFF
	root.raytracing_shadows = Viewport.RAYTRACING_QUALITY_OFF
	root.raytracing_reflections = Viewport.RAYTRACING_QUALITY_OFF
	env.ssr_enabled = false
	# The project setting's default (8 rays a probe a frame).
	RenderingServer.environment_set_sdfgi_ray_count(RenderingServer.ENV_SDFGI_RAY_COUNT_8)
	if mirror:
		world.remove_child(mirror)
		mirror.queue_free()
		mirror = null
	if voxel:
		voxel.visible = false

func rt(q: int, ao: bool) -> void:
	env.ssil_enabled = true
	root.raytracing_global_illumination = q
	if ao:
		env.ssao_enabled = true
		root.raytracing_ambient_occlusion = q

func variant(n: String) -> int:
	# Returns the number of frames to settle.
	reset()
	match n:
		"direct":  # calibration: sun only, no ambient
			env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
			return 20
		"skyonly":  # calibration: unoccluded sky ambient, no sun
			sun.visible = false
			return 20
		"preset", "preset_rt", "preset_lighter":
			# The lighting half of CinematicPreset alone (the truth is scene referred: no tone curve, bloom or exposure).
			var tier: CinematicPreset.LightingTier = {"preset": CinematicPreset.LIGHTING_TIER_RASTER, "preset_rt": CinematicPreset.LIGHTING_TIER_RAY_TRACING, "preset_lighter": CinematicPreset.LIGHTING_TIER_LIGHTER}[n]
			CinematicPreset.apply_lighting(root, env, sun, tier)
			return 600
		"base":
			return 20
		"ssao":
			env.ssao_enabled = true
			return 40
		"ssil":
			env.ssao_enabled = true
			env.ssil_enabled = true
			return 60
		"sdfgi", "sdfgi_fine", "sdfgi_occ":
			env.sdfgi_enabled = true
			env.sdfgi_cascades = 4
			env.sdfgi_min_cell_size = 0.2 if n == "sdfgi" else 0.1
			env.sdfgi_use_occlusion = n != "sdfgi"
			env.sdfgi_read_sky_light = true
			env.sdfgi_bounce_feedback = 0.5
			env.sdfgi_y_scale = Environment.SDFGI_Y_SCALE_100_PERCENT
			return 600
		"sdfgi_y75", "sdfgi_occ_r16":
			# sdfgi_occ with one thing changed: the engine's default Y scale (75%), whose probe layers fall better for the
			# far view of the windowless room, or twice the probe rays, which the head in that room needs (board task 1128).
			var frames := variant("sdfgi_occ")
			if n == "sdfgi_y75":
				env.sdfgi_y_scale = Environment.SDFGI_Y_SCALE_75_PERCENT
			else:
				RenderingServer.environment_set_sdfgi_ray_count(RenderingServer.ENV_SDFGI_RAY_COUNT_16)
			return frames
		"sdfgi_occ02", "sdfgi_fine_noocc":
			env.sdfgi_enabled = true
			env.sdfgi_cascades = 4
			env.sdfgi_min_cell_size = 0.2 if n == "sdfgi_occ02" else 0.1
			env.sdfgi_use_occlusion = n == "sdfgi_occ02"
			env.sdfgi_read_sky_light = true
			env.sdfgi_bounce_feedback = 0.5
			env.sdfgi_y_scale = Environment.SDFGI_Y_SCALE_100_PERCENT
			return 600
		"sdfgi_ssao":
			env.sdfgi_enabled = true
			env.sdfgi_min_cell_size = 0.1
			env.sdfgi_use_occlusion = true
			env.sdfgi_y_scale = Environment.SDFGI_Y_SCALE_100_PERCENT
			env.ssao_enabled = true
			return 600
		"voxelgi", "voxelgi_ssao", "voxelgi_interior":
			if voxel == null:
				voxel = VoxelGI.new()
				voxel.subdiv = VoxelGI.SUBDIV_256
				voxel.size = Vector3(11.2, 3.6, 4.8)
				voxel.position = Vector3(-2.1, 1.5, 0.0)
				world.add_child(voxel)
				voxel.bake(world)
				print("VOXEL baked")
			if voxel.data == null:
				return -1
			voxel.visible = true
			voxel.data.interior = n == "voxelgi_interior"
			env.ssao_enabled = n == "voxelgi_ssao"
			return 60
		"rtrefl":  # Ray traced reflections alone, in a mirror that shows what is behind the camera.
			var m := StandardMaterial3D.new()
			m.albedo_color = Color.WHITE
			m.metallic = 1.0
			m.roughness = 0.0
			var box := BoxMesh.new()
			box.size = Vector3(S.mirror.size[0], S.mirror.size[1], 0.01)
			box.material = m
			mirror = MeshInstance3D.new()
			mirror.mesh = box
			world.add_child(mirror)
			var normal := v3(S.mirror.normal)
			var center := v3(S.mirror.center) - normal * 0.005
			mirror.look_at_from_position(center, center + normal, Vector3.UP)
			env.ssr_enabled = true
			root.raytracing_reflections = Viewport.RAYTRACING_QUALITY_HIGH
			return 300
		"rtgi_low":
			rt(Viewport.RAYTRACING_QUALITY_LOW, false)
			return 300
		"rtgi_high_every_hit":
			ProjectSettings.set_setting("rendering/raytracing/global_illumination/environment_rays", 1)
			rt(Viewport.RAYTRACING_QUALITY_HIGH, false)
			return 300
		"rtgi_high_cache":
			ProjectSettings.set_setting("rendering/raytracing/world_radiance_cache", true)
			rt(Viewport.RAYTRACING_QUALITY_HIGH, false)
			return 300
		"rtgi_low_cache":
			ProjectSettings.set_setting("rendering/raytracing/world_radiance_cache", true)
			rt(Viewport.RAYTRACING_QUALITY_LOW, false)
			return 300
		"rtrefl_cache":
			var frames := variant("rtrefl")
			ProjectSettings.set_setting("rendering/raytracing/world_radiance_cache", true)
			return frames
		"rtgi_medium":
			rt(Viewport.RAYTRACING_QUALITY_MEDIUM, false)
			return 300
		"rtgi_high":
			rt(Viewport.RAYTRACING_QUALITY_HIGH, false)
			return 300
		"rtgi_ultra":
			rt(Viewport.RAYTRACING_QUALITY_ULTRA, false)
			return 300
		"rtgi_ultra_ao":
			rt(Viewport.RAYTRACING_QUALITY_ULTRA, true)
			return 300
		"rtgi_high_ao":
			rt(Viewport.RAYTRACING_QUALITY_HIGH, true)
			return 300
	push_error("unknown variant " + n)
	return 20

func settle(n: int) -> void:
	for i in n:
		await get_tree().process_frame

func _ready() -> void:
	run.call_deferred()

# From room A through the doorway to the camera, a step a frame, so that SDFGI scrolls there in thin slabs as it does in
# a game.
func walk_to(c: Dictionary, from: Dictionary, frames: int) -> void:
	var eyes := [v3(from.eye), Vector3(-1.4, 1.6, 0.0), v3(c.eye)]
	var ats := [v3(from.at), Vector3(-7.2, 1.2, -0.1), v3(c.at)]
	cam.look_at_from_position(eyes[0], ats[0], Vector3.UP)
	await settle(frames)
	for leg in 2:
		for i in 90:
			var t := (i + 1) / 90.0
			cam.look_at_from_position(eyes[leg].lerp(eyes[leg + 1], t), ats[leg].lerp(ats[leg + 1], t), Vector3.UP)
			await settle(1)

# The picture as the window holds it: scene-referred linear RGB float.
func capture() -> Image:
	await RenderingServer.frame_post_draw
	if OS.has_feature("web"):
		var image: Image = await RenderingServer.texture_2d_get_awaitable(root.get_texture().get_rid())
		return image
	return root.get_texture().get_image()

func query(p_name: String, p_default: String) -> String:
	var value: Variant = JavaScriptBridge.eval("new URLSearchParams(location.search).get('%s')" % p_name)
	return p_default if value == null or str(value).is_empty() else str(value)

func bench(cams: Dictionary) -> void:
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	# 1080p rendered into a small window: copying a 1080p picture to a hidden display takes about 70 ms, the card clocks
	# down while it waits, and pass times then come out several times too high.
	var size := root.size
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_VIEWPORT
	root.content_scale_size = size
	root.size = size / 4
	var viewport := root.get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(viewport, true)
	var rd := RenderingServer.get_rendering_device()
	var quality := OS.get_environment("LIGHTING_TRUTH_BENCH")
	variant(quality if quality else "rtgi_high")
	var pass_ms := 0.0
	var frame_ms := 0.0
	var frames := 0
	var move := OS.get_environment("LIGHTING_TRUTH_MOVE") == "1"
	var crate: Node3D = world.get_node("crate")
	var crate_start := crate.position
	for cn: String in ["a_patch", "a_away"]:
		cam.look_at_from_position(v3(cams[cn].eye), v3(cams[cn].at), Vector3.UP)
		await settle(120)
		for i in 600:
			if move:
				# Ten seconds at 60 frames: a walk across the room and back, turning, with the crate sliding.
				var swing := sin(i * TAU / 600.0)
				var eye := v3(cams[cn].eye) + Vector3(-1.5, 0.0, -0.5) * absf(swing)
				cam.look_at_from_position(eye, v3(cams[cn].at) + Vector3(0.0, 0.0, 1.5) * swing, Vector3.UP)
				crate.position = crate_start + Vector3(0.0, 0.0, 0.8) * swing
			await RenderingServer.frame_post_draw
			var found := 0.0
			for k in rd.get_captured_timestamps_count() - 1:
				if rd.get_captured_timestamp_name(k).begins_with("Ray Traced"):
					found += (rd.get_captured_timestamp_gpu_time(k + 1) - rd.get_captured_timestamp_gpu_time(k)) / 1000000.0
			if found > 0.0:
				pass_ms += found
				frame_ms += RenderingServer.viewport_get_measured_render_time_gpu(viewport)
				frames += 1
	if frames == 0:
		print("FAILED no ray traced pass was timed (run with --gpu-profile on a ray tracing GPU)")
	else:
		print("BENCH ", JSON.stringify({"gi_ms": pass_ms / frames, "frame_ms": frame_ms / frames, "frames": frames, "size": [root.get_texture().get_width(), root.get_texture().get_height()]}))
	get_tree().quit()

# A switched off lamp: the sun is off and a lamp behind the camera lights room A, so what the picture gets from it comes
# off surfaces the camera cannot all see. With the world radiance cache on, prints LAMP {the picture's mean luminance with
# the lamp on, a second after switching it off, and long after}: the light has to be gone within that second.
func lamp(cams: Dictionary) -> void:
	variant("rtgi_high_cache")
	sun.visible = false
	var omni := OmniLight3D.new()
	omni.omni_range = 8.0
	omni.light_energy = 6.0
	omni.shadow_enabled = true
	world.add_child(omni)
	var c: Dictionary = cams.a_away
	cam.look_at_from_position(v3(c.eye), v3(c.at), Vector3.UP)
	omni.position = v3(c.eye) - (v3(c.at) - v3(c.eye)).normalized() * 0.6 + Vector3(0.0, 0.6, 0.0)
	await settle(300)
	var on := mean_luminance(await capture())
	omni.visible = false
	await settle(60)
	var second := mean_luminance(await capture())
	await settle(600)
	var settled := mean_luminance(await capture())
	print("LAMP ", JSON.stringify({"on": on, "after_1s": second, "settled": settled}))
	get_tree().quit()

func mean_luminance(p_image: Image) -> float:
	p_image.convert(Image.FORMAT_RGBF)
	var data := p_image.get_data().to_float32_array()
	var sum := 0.0
	for i in range(0, data.size(), 3):
		sum += 0.2126 * data[i] + 0.7152 * data[i + 1] + 0.0722 * data[i + 2]
	return sum / (data.size() / 3)

func run() -> void:
	root = get_tree().root
	var web := OS.has_feature("web")
	var variants: String
	var camera_names: String
	var walk := false
	if web:
		walk = query("walk", "0") == "1"
		variants = query("variants", "sdfgi,sdfgi_occ,sdfgi_y75,sdfgi_occ_r16,voxelgi")
		camera_names = query("cams", "a_patch,a_away,b_in")
	else:
		var args := OS.get_cmdline_user_args()
		outdir = args[0]
		variants = args[1]
		camera_names = args[2] if args.size() > 2 else ""
		walk = args.size() > 3 and args[3] == "walk"
		DirAccess.make_dir_recursive_absolute(outdir)
	S = JSON.parse_string(FileAccess.get_file_as_string("res://scene.json"))
	root.use_hdr_2d = true
	root.msaa_3d = Viewport.MSAA_DISABLED
	build()
	print("ADAPTER ", RenderingServer.get_video_adapter_name(), " rt=", RenderingServer.is_raytracing_supported(), " size=", root.size)
	await settle(10)
	var cams := {}
	for c: Dictionary in S.cams:
		cams[c.name] = c
	if variants == "bench":
		await bench(cams)
		return
	if variants == "lamp":
		await lamp(cams)
		return
	for vn in variants.split(","):
		if (vn.begins_with("rt") or vn.ends_with("_rt")) and not RenderingServer.is_raytracing_supported():
			print("SKIP ", vn, " no hardware ray tracing")
			continue
		var frames := variant(vn)
		if frames < 0:
			print("SKIP ", vn, " the engine could not bake it")
			continue
		# The mirror has its own camera.
		for cn: String in (PackedStringArray(["mirror"]) if vn.begins_with("rtrefl") else camera_names.split(",")):
			var c: Dictionary = S.mirror if cn == "mirror" else cams[cn]
			if walk:
				await walk_to(c, cams.a_patch, frames)
			else:
				cam.look_at_from_position(v3(c.eye), v3(c.at), Vector3.UP)
			await settle(frames)
			var img: Image = await capture()
			if img == null or img.is_empty():
				print("FAILED ", vn, "_", cn, " no picture")
				continue
			if not web:
				img.save_exr(outdir.path_join("%s_%s.exr" % [vn, cn]))
			img.convert(Image.FORMAT_RGBF)
			if web:
				# Half size (each pixel the mean of four), a quarter of the download and of the page's memory.
				img.resize(img.get_width() / 2, img.get_height() / 2, Image.INTERPOLATE_BILINEAR)
			var name_f32 := "%s_%s.f32" % [vn, cn]
			if web:
				JavaScriptBridge.download_buffer(img.get_data(), name_f32)
				await settle(2)
			else:
				var file := FileAccess.open(outdir.path_join(name_f32), FileAccess.WRITE)
				file.store_buffer(img.get_data())
				file.close()
			print("SHOT ", name_f32, " ", img.get_width(), "x", img.get_height())
	print("LIGHTING_TRUTH_DONE")
	if web:
		JavaScriptBridge.eval("window.lightingTruthDone = true")
	else:
		get_tree().quit()
