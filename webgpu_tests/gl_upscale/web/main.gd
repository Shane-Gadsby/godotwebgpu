## Page query ?mode=<key of MODES> (natively: -- <mode> <png>): a detailed lit scene with textures, thin geometry and
## text at full, 0.77 and 0.5 3D resolution, for gl_antialiasing/count.mjs, timing and pictures (board task 896).
extends Node3D

const FRAMES := 60
const BILINEAR := Viewport.SCALING_3D_MODE_BILINEAR
const FSR := Viewport.SCALING_3D_MODE_FSR

# Mode -> scaling mode, 3D scale.
const MODES := {
	"s100": [BILINEAR, 1.0],
	"s100_fsr": [FSR, 1.0],
	"s77_bil": [BILINEAR, 0.77],
	"s77_fsr": [FSR, 0.77],
	"s50_bil": [BILINEAR, 0.5],
	"s50_fsr": [FSR, 0.5],
}

var _frame := 0


func _ready() -> void:
	var mode := "s100"
	if OS.has_feature("web"):
		var query = JavaScriptBridge.eval("new URLSearchParams(window.location.search).get('mode')")
		if query != null:
			mode = String(query)
	elif not OS.get_cmdline_user_args().is_empty():
		mode = OS.get_cmdline_user_args()[0]
	get_viewport().scaling_3d_mode = MODES[mode][0]
	get_viewport().scaling_3d_scale = MODES[mode][1]
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.25, 0.3, 0.4)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.45, 0.48, 0.55)
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var world := WorldEnvironment.new()
	world.environment = environment
	add_child(world)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 4.5, 10)
	camera.rotation_degrees = Vector3(-18, 0, 0)
	camera.fov = 55.0
	add_child(camera)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 35, 0)
	sun.shadow_enabled = true
	add_child(sun)
	_box(Vector3(0, -0.25, 0), Vector3(30, 0.5, 30), _textured(_tiles(), Vector3(12, 12, 12)))
	var bricks := _textured(_bricks(), Vector3(2, 2, 2))
	for i in 5:
		var at := Vector3(-6.0 + i * 3.0, 0.8, -3.0 - (i % 2))
		_box(at, Vector3(1.6, 1.6, 1.6), bricks).rotation_degrees.y = 12.0 * i - 20.0
		var sphere := MeshInstance3D.new()
		var ball := SphereMesh.new()
		ball.radius = 0.55
		ball.height = 1.1
		ball.material = _textured(_bricks(), Vector3(3, 2, 1))
		sphere.mesh = ball
		sphere.position = Vector3(-4.8 + i * 2.4, 0.6, 1.0)
		add_child(sphere)
	# Thin geometry: a fence and slanted wires.
	var metal := StandardMaterial3D.new()
	metal.albedo_color = Color(0.85, 0.83, 0.78)
	for i in range(-24, 25):
		_box(Vector3(i * 0.28, 1.4, -6.0), Vector3(0.04, 2.8, 0.04), metal)
	for i in range(-5, 6):
		_box(Vector3(i * 1.4, 3.6, -6.0), Vector3(1.8, 0.02, 0.02), metal).rotation_degrees.z = 5.0 + 6.0 * absf(i)
	var label := Label3D.new()
	label.text = "Sphinx of black quartz, judge my vow.\n0123456789 ABCDEFGHIJKLM"
	label.font_size = 48
	label.pixel_size = 0.008
	label.position = Vector3(0, 3.4, -2.0)
	add_child(label)


func _textured(p_texture: Texture2D, p_scale: Vector3) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.albedo_texture = p_texture
	material.uv1_scale = p_scale
	return material


func _tiles() -> Texture2D:
	var image := Image.create_empty(256, 256, false, Image.FORMAT_RGB8)
	for y in 256:
		for x in 256:
			var grain := fposmod(sin(x * 12.9898 + y * 78.233) * 43758.5453, 1.0) * 0.12
			var base := 0.55 if (x / 64 + y / 64) % 2 == 0 else 0.3
			var line := x % 64 < 3 or y % 64 < 3
			image.set_pixel(x, y, Color(0.12, 0.12, 0.12) if line else Color(base + grain, base + grain * 0.8, base * 0.85 + grain))
	image.generate_mipmaps()
	return ImageTexture.create_from_image(image)


func _bricks() -> Texture2D:
	var image := Image.create_empty(256, 256, false, Image.FORMAT_RGB8)
	for y in 256:
		for x in 256:
			var row := y / 32
			var mortar := y % 32 < 4 or (x + (32 if row % 2 else 0)) % 64 < 4
			var grain := fposmod(sin(x * 45.13 + y * 91.7) * 9631.77, 1.0) * 0.14
			image.set_pixel(x, y, Color(0.75, 0.72, 0.66) if mortar else Color(0.55 + grain, 0.25 + grain * 0.6, 0.18 + grain * 0.4))
	image.generate_mipmaps()
	return ImageTexture.create_from_image(image)


func _box(p_at: Vector3, p_size: Vector3, p_material: Material) -> MeshInstance3D:
	var instance := MeshInstance3D.new()
	var mesh := BoxMesh.new()
	mesh.size = p_size
	mesh.material = p_material
	instance.mesh = mesh
	instance.position = p_at
	add_child(instance)
	return instance


func _process(_delta: float) -> void:
	_frame += 1
	if _frame != FRAMES:
		return
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.glState = 'ready'")
	elif OS.get_cmdline_user_args().size() > 1:
		get_viewport().get_texture().get_image().save_png(OS.get_cmdline_user_args()[1])
		get_tree().quit()
