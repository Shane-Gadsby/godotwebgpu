extends Node3D
# Task 845: every shadowed light is lit in the one base pass of the Compatibility renderer. Counts draw calls (one per light
# pass), reads the shader compile counter and saves each case's picture, which ../compare.py holds against Forward+'s.
# `-- --cases=<name,...> [--out=<dir>]`; a case is <lamps>[s][t]: lamps (omni and spot by turns), s a sun, t a material with
# many textures (--textures), which leaves too few texture units for every lamp, k an area light, a reflection probe, a decal and a
# vertex lit and a transparent box besides, p every lamp an omni but the last, a spot with a projector texture, n the sun
# without its shadow, v everything vertex lit, which keeps the one light of the first pass apart in the shader (task 860),
# r a reflection probe which changes nothing but takes a texture unit,
# a a shadow_to_opacity floor which writes ALPHA, so it is blended: the blue background shows where no shadow falls (task 1038).

const BOXES := 199 # And the floor: 200 objects.

var camera: Camera3D
var stage: Node3D


func _ready() -> void:
	var out := ""
	var cases := "0sv,0snv,1s,2s,4s,8s,4,4st,0sa,1a,1sa,1atr"
	var textures := 12
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--cases="):
			cases = arg.trim_prefix("--cases=")
		elif arg.begins_with("--textures="):
			textures = int(arg.trim_prefix("--textures="))
		elif arg.begins_with("--out="):
			out = arg.trim_prefix("--out=")
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color.BLACK
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.15, 0.15, 0.15)
	add_child(env)
	camera = Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 12.0
	# With an orthogonal camera a sun's shadow map covers everything from near to far, and the light's max distance is
	# ignored: at the default far of 4000 a texel is about a metre and these boxes cast no visible shadow (task 1032).
	camera.far = 30.0
	camera.position = Vector3(0, 10, 0)
	camera.rotation = Vector3(-PI / 2, 0, 0)
	add_child(camera)
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	for case in cases.split(",", false):
		stage = Node3D.new()
		add_child(stage)
		# Something for a shadow catcher to let through, and the light which colours its shadows.
		env.environment.background_color = Color(0.35, 0.45, 0.6) if case.contains("a") else Color.BLACK
		env.environment.ambient_light_color = Color.WHITE if case.contains("a") else Color(0.15, 0.15, 0.15)
		build(int(case), case.contains("s"), textures if case.contains("t") else 0, case.contains("p"), case.contains("v"))
		if case.contains("a"):
			shadow_floor(31 if case.contains("t") else 0)
		if case.contains("k"):
			extras()
		if case.contains("r"):
			# It only takes the last texture unit of the floor with textures.
			var spare := ReflectionProbe.new()
			spare.size = Vector3(30, 10, 20)
			spare.intensity = 0.0
			spare.ambient_mode = ReflectionProbe.AMBIENT_DISABLED
			stage.add_child(spare)
		if case.contains("n"):
			for sun_light in stage.find_children("*", "DirectionalLight3D", false, false):
				sun_light.shadow_enabled = false
		await frames(20)
		print("case %s: draws %d compiles %d" % [case, draws(), compiles()])
		if out:
			get_viewport().get_texture().get_image().save_png(out.path_join(case + ".png"))
		if OS.has_feature("web"):
			# run_web.mjs takes the picture meanwhile.
			print("shot %s" % case)
			await get_tree().create_timer(2.0).timeout
		stage.queue_free()
		await frames(2)
	print("DONE")
	get_tree().quit()


func frames(n: int) -> void:
	for i in n:
		await get_tree().process_frame
		await RenderingServer.frame_post_draw


func draws() -> int:
	return RenderingServer.viewport_get_render_info(get_viewport().get_viewport_rid(),
			RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME)


func compiles() -> int:
	return RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW)


func material(textures: int, color: Color) -> Material:
	if textures == 0:
		var m := StandardMaterial3D.new()
		m.albedo_color = color
		return m
	var code := "shader_type spatial;\nuniform vec4 color : source_color;\n"
	var sum := "vec3(0.0)"
	for i in textures:
		code += "uniform sampler2D t%d : hint_default_white;\n" % i
		sum += " + texture(t%d, UV).rgb" % i
	code += "void fragment() { ALBEDO = color.rgb * (%s) / %d.0; }\n" % [sum, textures]
	var s := Shader.new()
	s.code = code
	var sm := ShaderMaterial.new()
	sm.shader = s
	sm.set_shader_parameter("color", color)
	return sm


func box(size: Vector3, at: Vector3, mat: Material) -> void:
	var m := MeshInstance3D.new()
	m.mesh = BoxMesh.new()
	m.mesh.size = size
	m.position = at
	m.material_override = mat
	stage.add_child(m)


# Every lamp reaches every object, so each object is lit by all of them.
func build(lamps: int, sun: bool, textures: int, projector: bool, vertex_lit: bool) -> void:
	var mat := material(textures, Color(0.6, 0.6, 0.6))
	if vertex_lit:
		(mat as StandardMaterial3D).shading_mode = BaseMaterial3D.SHADING_MODE_PER_VERTEX
	box(Vector3(24, 0.2, 14), Vector3(0, -0.1, 0), mat)
	var rng := RandomNumberGenerator.new()
	rng.seed = 845
	for i in BOXES:
		var m := MeshInstance3D.new()
		m.mesh = BoxMesh.new() # One each: boxes sharing a mesh would be drawn in one call.
		m.mesh.size = Vector3(0.25, 0.5, 0.25)
		m.material_override = mat
		m.position = Vector3((i % 20 - 9.5) * 0.9 + rng.randf_range(-0.2, 0.2), 0.25, (i / 20 - 4.5) * 0.9 + rng.randf_range(-0.2, 0.2))
		stage.add_child(m)
	for i in lamps:
		var at := Vector3(-4.0 + 8.0 * ((i % 4) / 3.0), 3.5, -1.5 + 3.0 * (i / 4))
		var l: Light3D
		# The projector's texture sits on a unit a cube map would otherwise take, from the fifth omni lamp on.
		if i % 2 == 0 or (projector and i < lamps - 1):
			var o := OmniLight3D.new()
			o.omni_range = 30.0
			o.omni_attenuation = 0.0
			o.omni_shadow_mode = OmniLight3D.SHADOW_CUBE
			l = o
		else:
			var s := SpotLight3D.new()
			s.spot_range = 30.0
			s.spot_angle = 75.0
			s.spot_attenuation = 0.0
			s.rotation = Vector3(-PI / 2, 0, 0)
			l = s
		l.position = at
		l.light_energy = 1.6 / lamps
		l.light_color = [Color(1, 0.7, 0.5), Color(0.5, 0.7, 1), Color(0.7, 1, 0.6), Color(1, 0.6, 0.9)][i % 4]
		l.shadow_enabled = true
		if projector and i == lamps - 1:
			var image := Image.create(16, 16, false, Image.FORMAT_RGBA8)
			image.fill(Color.WHITE)
			# Half dark, and bright: a projector that is left out shows.
			image.fill_rect(Rect2i(0, 0, 8, 16), Color.BLACK)
			l.light_energy = 1.5
			l.light_projector = ImageTexture.create_from_image(image)
		stage.add_child(l)
	if sun:
		var d := DirectionalLight3D.new()
		d.rotation = Vector3(-PI / 3, PI / 5, 0)
		d.light_energy = 0.5
		d.shadow_enabled = true
		d.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL
		stage.add_child(d)


# The floor, which is the first box built, as a shadow catcher: red where shadowed, clear where lit. Red and white
# ambient light, so the opacity in a shadow (at most the ambient light on the albedo) is 1. With textures it leaves
# no texture unit for a lamp's shadow map, and the lamp keeps a pass to itself.
func shadow_floor(textures: int) -> void:
	var shader := Shader.new()
	var sum := "1.0"
	var uniforms := ""
	for i in textures:
		uniforms += "uniform sampler2D t%d : hint_default_white;\n" % i
		sum += " * texture(t%d, UV).r" % i
	shader.code = "shader_type spatial;\nrender_mode shadow_to_opacity;\n%svoid fragment() { ALBEDO = vec3(%s, 0.0, 0.0); ALPHA = 1.0; }\n" % [uniforms, sum]
	var material := ShaderMaterial.new()
	material.shader = shader
	(stage.get_child(0) as MeshInstance3D).material_override = material


# What else takes texture units or a path of its own, to catch a clash (which GL reports as an error).
func extras() -> void:
	var probe := ReflectionProbe.new()
	probe.size = Vector3(30, 10, 20)
	stage.add_child(probe)
	var decal := Decal.new()
	decal.size = Vector3(8, 4, 6)
	var image := Image.create(16, 16, false, Image.FORMAT_RGBA8)
	image.fill(Color(1, 0, 0, 0.5))
	decal.texture_albedo = ImageTexture.create_from_image(image)
	stage.add_child(decal)
	var area := AreaLight3D.new()
	area.position = Vector3(0, 3, 0)
	area.rotation = Vector3(-PI / 2, 0, 0)
	area.area_size = Vector2(3, 2)
	area.light_energy = 0.3
	stage.add_child(area)
	var vertex := StandardMaterial3D.new()
	vertex.shading_mode = BaseMaterial3D.SHADING_MODE_PER_VERTEX
	box(Vector3(2, 1, 2), Vector3(-4, 0.5, 2), vertex)
	var glass := StandardMaterial3D.new()
	glass.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	glass.albedo_color = Color(0.3, 0.8, 1.0, 0.5)
	box(Vector3(2, 1, 2), Vector3(4, 0.8, -2), glass)
