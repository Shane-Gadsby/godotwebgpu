extends SceneTree
# One arm of run.sh: a lit scene with the contact shadow project setting and the sun's contact shadows as given, then
# prints whether the normal-roughness pre-pass ran and the average GPU time of a frame.
#   godot --path <project> -s main.gd -- allow=<0|1> sun_shadow=<0|1> [max_positional=<n>]   (n adds a shadowed omni light)

const WARMUP := 60
const MEASURED := 240

var probe: CompositorEffect
var vp: RID
var frame := 0
var gpu_total := 0.0


func _arg(name: String, fallback: String) -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with(name + "="):
			return a.substr(name.length() + 1)
	return fallback


func _initialize() -> void:
	var root3d := Node3D.new()
	get_root().add_child(root3d)

	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	var we := WorldEnvironment.new()
	we.environment = env
	root3d.add_child(we)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = _arg("sun_shadow", "1") == "1"
	sun.shadow_contact_shadows_allow = _arg("allow", "0") == "1"
	root3d.add_child(sun)

	# A shadowed lamp, which only costs the pre-pass when positional lights may cast contact shadows (task 1084).
	var max_positional := _arg("max_positional", "")
	if max_positional != "":
		ProjectSettings.set_setting("rendering/lights_and_shadows/contact_shadow/max_positional_lights", int(max_positional))
		var lamp := OmniLight3D.new()
		lamp.position = Vector3(0, 3, -6)
		lamp.omni_range = 12.0
		lamp.shadow_enabled = true
		root3d.add_child(lamp)

	# Enough detailed geometry for the extra pass to show in the GPU time: normal-mapped spheres over a floor.
	var mat := StandardMaterial3D.new()
	mat.normal_enabled = true
	var noise := NoiseTexture2D.new()
	noise.noise = FastNoiseLite.new()
	noise.as_normal_map = true
	mat.normal_texture = noise
	mat.roughness = 0.4
	var sphere := SphereMesh.new()
	sphere.material = mat
	for x in 20:
		for z in 20:
			var mi := MeshInstance3D.new()
			mi.mesh = sphere
			mi.position = Vector3(x * 1.5 - 15, 0.5, z * 1.5 - 30)
			root3d.add_child(mi)
	var floor_mesh := PlaneMesh.new()
	floor_mesh.size = Vector2(80, 80)
	floor_mesh.material = mat
	var fl := MeshInstance3D.new()
	fl.mesh = floor_mesh
	root3d.add_child(fl)

	var cam := Camera3D.new()
	cam.position = Vector3(0, 6, 8)
	cam.rotation_degrees = Vector3(-25, 0, 0)
	probe = load("res://probe.gd").new()
	var comp := Compositor.new()
	comp.compositor_effects = [probe]
	cam.compositor = comp
	root3d.add_child(cam)

	vp = get_root().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)


func _process(_delta: float) -> bool:
	frame += 1
	if frame > WARMUP:
		gpu_total += RenderingServer.viewport_get_measured_render_time_gpu(vp)
	if frame >= WARMUP + MEASURED:
		print("RESULT normal_roughness=%d effect_frames=%d gpu_ms=%.3f adapter=%s" % [
				int(probe.saw_normal_roughness), probe.frames, gpu_total / MEASURED, RenderingServer.get_video_adapter_name()])
		return true
	return false
