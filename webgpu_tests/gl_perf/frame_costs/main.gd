extends Node3D
## A picture that does not change, drawn every frame, with the things that have a fixed cost per frame: 40 boxes of 40
## separate meshes (an index buffer each), a shadowed directional and omni light, glow, a canvas shader that reads the
## screen's mipmaps (the back buffer blur) and one that reads the 2D signed distance field. `?area=1` (or `-- area`) adds
## an area light. A node outside the view moves each frame, so that the frame is never skipped as unchanged.

var _mover: Node2D
var _frames := 0


func _ready() -> void:
	var area := "area" in OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		area = String(JavaScriptBridge.eval("location.search")).contains("area=1")

	var cam := Camera3D.new()
	cam.position = Vector3(0, 3.5, 7)
	cam.rotation_degrees = Vector3(-27, 0, 0)
	add_child(cam)

	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.05, 0.07, 0.1)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.25, 0.25, 0.3)
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	env.glow_enabled = true
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var omni := OmniLight3D.new()
	omni.position = Vector3(1, 2, 1)
	omni.light_color = Color(1, 0.6, 0.3)
	omni.shadow_enabled = true
	add_child(omni)
	if area:
		var al := AreaLight3D.new()
		al.position = Vector3(-2, 1.5, 0)
		al.rotation_degrees = Vector3(-90, 0, 0)
		al.light_color = Color(0.3, 0.6, 1)
		al.light_energy = 4.0
		add_child(al)

	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.8, 0.8, 0.75)
	for i in 40:
		var mi := MeshInstance3D.new()
		var box := BoxMesh.new()
		box.size = Vector3(0.5, 0.3 + 0.02 * i, 0.5)
		box.material = mat
		mi.mesh = box
		mi.position = Vector3((i % 8) - 3.5, 0, (i / 8) - 2.0)
		add_child(mi)

	var layer := CanvasLayer.new()
	add_child(layer)
	_canvas_rect(layer, Rect2(0, 0, 80, 60), "shader_type canvas_item;\nuniform sampler2D screen : hint_screen_texture, filter_linear_mipmap;\nvoid fragment() { COLOR = textureLod(screen, SCREEN_UV, 2.0); }\n")
	var occluder := LightOccluder2D.new()
	var poly := OccluderPolygon2D.new()
	poly.polygon = PackedVector2Array([Vector2(250, 10), Vector2(300, 10), Vector2(275, 50)])
	occluder.occluder = poly
	layer.add_child(occluder)
	_canvas_rect(layer, Rect2(240, 0, 80, 60), "shader_type canvas_item;\nvoid fragment() { COLOR = vec4(vec3(texture_sdf(screen_uv_to_sdf(SCREEN_UV)) / 40.0), 1.0); }\n")

	_mover = Node2D.new()
	layer.add_child(_mover)


func _canvas_rect(layer: CanvasLayer, rect: Rect2, code: String) -> void:
	var r := ColorRect.new()
	r.position = rect.position
	r.size = rect.size
	var s := Shader.new()
	s.code = code
	var m := ShaderMaterial.new()
	m.shader = s
	r.material = m
	layer.add_child(r)


func _process(_delta: float) -> void:
	_frames += 1
	_mover.position = Vector2(-100 - (_frames % 2), -100)
	if _frames == 60:
		print("[FRAMECOSTS] ready")
