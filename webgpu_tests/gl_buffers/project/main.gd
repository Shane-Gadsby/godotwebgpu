extends Node
## Page query: ?mode=... (see ../run.mjs). After FRAMES frames the page's window.glState is "ready". The "*_off" modes
## run an effect for the first half of them and then turn it off, so its buffers must be gone by the time it is ready.

const FRAMES := 60

var mode := "plain"
var frame := 0
var env: Environment
var camera: Camera3D
var sun: DirectionalLight3D
var occluder: LightOccluder2D


func _ready() -> void:
	if OS.has_feature("web"):
		var q = JavaScriptBridge.eval("new URLSearchParams(window.location.search).get('mode')")
		if q != null:
			mode = String(q)
	if mode == "views2d":
		for i in 3:
			var sv := _sub_viewport(Vector2i(320, 180))
			_rect(sv, Rect2(20, 20, 280, 140), Color.from_hsv(i / 3.0, 1, 1))
			var shown := TextureRect.new()
			shown.texture = sv.get_texture()
			shown.position = Vector2(i * 160, 40)
			shown.scale = Vector2(0.5, 0.5)
			add_child(shown)
		return
	if mode == "shadows2d":
		_shadows_2d()
		return
	if mode == "views3d_finish":
		# Two viewports of different size that share the camera finish pass.
		var sizes: Array[Vector2i] = [Vector2i(320, 180), Vector2i(256, 144)]
		for i in 2:
			var sv := _sub_viewport(sizes[i])
			var attributes := CameraAttributesPractical.new()
			attributes.sharpening_enabled = true
			_build_3d(sv)
			camera.attributes = attributes
			var shown := TextureRect.new()
			shown.texture = sv.get_texture()
			shown.position = Vector2(i * 320, 40)
			add_child(shown)
		return
	_build_3d(self)
	if mode.begins_with("screen"):
		_screen_reader()
	if mode.begins_with("glow") or mode.begins_with("msaa_glow"):
		env.glow_enabled = true
	if mode.begins_with("msaa"):
		get_viewport().msaa_3d = Viewport.MSAA_4X
	if mode.begins_with("ssao") or mode.begins_with("msaa_ssao"):
		env.ssao_enabled = true
	if mode.begins_with("shafts") or mode.begins_with("msaa_shafts"):
		env.light_shafts_enabled = true
		env.light_shafts_threshold = 0.2
		sun.light_shafts_enabled = true
	if mode.begins_with("finish"):
		var attributes := CameraAttributesPractical.new()
		attributes.sharpening_enabled = true
		camera.attributes = attributes


# A point and a directional light, each with a shadow, on one occluder.
func _shadows_2d() -> void:
	_rect(self, Rect2(0, 0, 640, 360), Color(0.5, 0.5, 0.5))
	var light := PointLight2D.new()
	var gradient := GradientTexture2D.new()
	gradient.width = 512
	gradient.height = 512
	gradient.fill = GradientTexture2D.FILL_RADIAL
	gradient.fill_from = Vector2(0.5, 0.5)
	gradient.fill_to = Vector2(1.0, 0.5)
	gradient.gradient = Gradient.new()
	gradient.gradient.colors = PackedColorArray([Color.WHITE, Color.BLACK])
	light.texture = gradient
	light.position = Vector2(200, 180)
	light.shadow_enabled = true
	add_child(light)
	var sun_2d := DirectionalLight2D.new()
	sun_2d.rotation_degrees = 45
	sun_2d.energy = 0.5
	sun_2d.shadow_enabled = true
	add_child(sun_2d)
	occluder = LightOccluder2D.new()
	occluder.occluder = OccluderPolygon2D.new()
	occluder.occluder.polygon = PackedVector2Array([Vector2(-30, -30), Vector2(30, -30), Vector2(30, 30), Vector2(-30, 30)])
	occluder.position = Vector2(320, 180)
	add_child(occluder)


func _sub_viewport(size: Vector2i) -> SubViewport:
	var sv := SubViewport.new()
	sv.size = size
	sv.own_world_3d = true
	sv.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(sv)
	return sv


func _rect(parent: Node, r: Rect2, c: Color) -> void:
	var cr := ColorRect.new()
	cr.position = r.position
	cr.size = r.size
	cr.color = c
	parent.add_child(cr)


func _build_3d(parent: Node) -> void:
	env = Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.3, 0.4, 0.6)
	var we := WorldEnvironment.new()
	we.environment = env
	parent.add_child(we)
	camera = Camera3D.new()
	camera.position = Vector3(0, 1, 4)
	parent.add_child(camera)
	sun = DirectionalLight3D.new()
	# Behind the scene, so its shafts are on screen.
	sun.rotation_degrees = Vector3(10, 175, 0)
	parent.add_child(sun)
	# A near box before a larger one, added in the order only a depth test gets right.
	_box(parent, Vector3(0, 0.5, 0.5), Vector3(1, 1, 0.2), Color(1, 0.2, 0.1), 0)
	_box(parent, Vector3(0.3, 0.5, -1.5), Vector3(3, 2, 0.2), Color(0.1, 0.8, 0.2), 1)
	_box(parent, Vector3(0, -0.6, 0), Vector3(5, 0.2, 4), Color(0.8, 0.8, 0.8), 0)


func _box(parent: Node, at: Vector3, s: Vector3, c: Color, priority: int) -> void:
	var m := MeshInstance3D.new()
	var b := BoxMesh.new()
	b.size = s
	var mat := StandardMaterial3D.new()
	mat.albedo_color = c
	mat.render_priority = priority
	b.material = mat
	m.mesh = b
	m.position = at
	parent.add_child(m)


# A pane that reads the screen and the depth behind it.
func _screen_reader() -> void:
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode unshaded, cull_disabled;
uniform sampler2D screen : hint_screen_texture, filter_nearest;
uniform sampler2D depth : hint_depth_texture, filter_nearest;
void fragment() {
	float d = texture(depth, SCREEN_UV).r;
	ALBEDO = texture(screen, SCREEN_UV).bgr * (d > 0.0 ? 1.0 : 0.5);
}
"""
	var m := MeshInstance3D.new()
	var q := QuadMesh.new()
	q.size = Vector2(1.5, 1.0)
	var mat := ShaderMaterial.new()
	mat.shader = shader
	q.material = mat
	m.mesh = q
	m.position = Vector3(-0.8, 0.6, 1.5)
	add_child(m)


func _process(_delta: float) -> void:
	frame += 1
	if occluder:
		# A shadow is only drawn again when something changed: move too little to see.
		occluder.position.x = 320.0 + 0.001 * (frame % 2)
	if frame == FRAMES / 2 and mode.ends_with("_off"):
		env.glow_enabled = false
		env.light_shafts_enabled = false
		camera.attributes = null
	if frame == FRAMES and OS.has_feature("web"):
		JavaScriptBridge.eval("window.glState = 'ready'")
