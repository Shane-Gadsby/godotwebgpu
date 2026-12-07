extends Node3D
var frames := 0
func _ready():
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new(); env.sky.sky_material = ProceduralSkyMaterial.new()
	env.sdfgi_enabled = true
	# Atmosphere phase 2: the aerial volume with shafts and a moon, stars, and the Environment's own sky (TASKS.md 2.77).
	env.atmosphere_enabled = true
	env.atmosphere_shafts = 1.0
	env.atmosphere_moon_enabled = true
	env.atmosphere_stars_intensity = 1.0
	env.atmosphere_milky_way_intensity = 1.0
	var we := WorldEnvironment.new(); we.environment = env; add_child(we)
	var w = ClassDB.instantiate("Weather3D"); add_child(w)
	for p in w.get_property_list():
		if p.name in ["wetness", "rain_intensity", "intensity", "puddles"]: w.set(p.name, 1.0)
	var sun := DirectionalLight3D.new(); sun.shadow_enabled = true; sun.directional_shadow_max_distance = 2000.0
	sun.rotation_degrees = Vector3(-50, 30, 0); add_child(sun)
	var moon := DirectionalLight3D.new(); moon.light_energy = 0.2; moon.rotation_degrees = Vector3(-30, 200, 0); add_child(moon)
	var cam := Camera3D.new(); cam.position = Vector3(0, 3, 8); add_child(cam)
	var sh := Shader.new()
	sh.code = "shader_type spatial;\nrender_mode shadows_disabled;\nvoid fragment(){ ALBEDO = vec3(0.6); NORMAL_MAP = vec3(0.5,0.5,1.0); }"
	var smat := ShaderMaterial.new(); smat.shader = sh
	var a := MeshInstance3D.new(); a.mesh = BoxMesh.new(); a.material_override = smat; add_child(a)
	var g := MeshInstance3D.new(); var pm := PlaneMesh.new(); pm.size = Vector2(50, 50); g.mesh = pm
	g.material_override = StandardMaterial3D.new(); g.position.y = -0.5; add_child(g)
	get_viewport().shadow_clipmap_quality = 2
func _process(_d):
	frames += 1
	if frames == 120:
		print("REPRO_DONE frames=", frames)
		get_tree().quit()
