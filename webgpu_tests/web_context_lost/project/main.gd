extends Node
## A 2D and a 3D picture made of textures, meshes and shaders (see ../run.mjs). window.gameReady is true once it is drawn,
## window.gameFrames counts processed frames, and the game saves to user:// when the page says its WebGL context is lost.

const SAVE := "user://context_lost_save.txt"

var frames := 0
var on_lost: JavaScriptObject
var lost := false
var churn_texture: ImageTexture
var churn: MeshInstance3D


func _ready() -> void:
	_build_2d()
	_build_3d()
	var img := Image.create_empty(32, 32, false, Image.FORMAT_RGBA8)
	churn_texture = ImageTexture.create_from_image(img)
	churn = MeshInstance3D.new()
	add_child(churn)
	if not OS.has_feature("web"):
		return
	if FileAccess.file_exists(SAVE):
		JavaScriptBridge.eval("window.saveFound = %s" % JSON.stringify(FileAccess.get_file_as_string(SAVE)))
	on_lost = JavaScriptBridge.create_callback(_on_context_lost)
	JavaScriptBridge.get_interface("window").addEventListener("godot-webgl-context-lost", on_lost)


func _on_context_lost(_args: Array) -> void:
	lost = true
	var f := FileAccess.open(SAVE, FileAccess.WRITE)
	f.store_string("saved at the loss")
	f.close()


func _process(_delta: float) -> void:
	frames += 1
	if lost:
		_churn()
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.gameFrames = %d; window.gameReady = %s" % [frames, "true" if frames > 30 else "false"])


# What a running game does to the renderer: none of it may fail or spam the console while the context is lost.
func _churn() -> void:
	var img := Image.create_empty(32, 32, false, Image.FORMAT_RGBA8)
	img.fill(Color(frames % 2, 0, 0))
	churn_texture.update(img)
	var made := ImageTexture.create_from_image(img)
	var mesh := ImmediateMesh.new()
	mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
	for v: Vector3 in [Vector3(0, 3, 0), Vector3(0.1, 3, 0), Vector3(0, 3.1, 0)]:
		mesh.surface_add_vertex(v)
	mesh.surface_end()
	var mat := StandardMaterial3D.new()
	mat.albedo_texture = made
	mat.roughness = float(frames % 10) / 10.0
	mesh.surface_set_material(0, mat)
	churn.mesh = mesh


func _solid(a: Color, b: Color) -> ImageTexture:
	var img := Image.create_empty(64, 64, true, Image.FORMAT_RGBA8)
	img.fill(a)
	img.fill_rect(Rect2i(32, 0, 32, 64), b)
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)


func _shader(code: String) -> ShaderMaterial:
	var s := Shader.new()
	s.code = code
	var m := ShaderMaterial.new()
	m.shader = s
	return m


func _build_2d() -> void:
	# A texture: red on the left, yellow on the right.
	var sprite := Sprite2D.new()
	sprite.texture = _solid(Color(1, 0, 0), Color(1, 1, 0))
	sprite.position = Vector2(80, 80)
	add_child(sprite)
	# A canvas shader.
	var rect := ColorRect.new()
	rect.position = Vector2(540, 40)
	rect.size = Vector2(60, 60)
	rect.material = _shader("shader_type canvas_item;\nvoid fragment() { COLOR = vec4(0.0, 1.0, 1.0, 1.0); }")
	add_child(rect)


func _build_3d() -> void:
	var cam := Camera3D.new()
	cam.position = Vector3(0, 0, 4)
	add_child(cam)
	# A built-in mesh with a textured standard material: blue.
	var box := MeshInstance3D.new()
	var mesh := BoxMesh.new()
	mesh.size = Vector3(1.2, 1.2, 0.2)
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.albedo_texture = _solid(Color(0, 0, 1), Color(0, 0, 1))
	mesh.material = mat
	box.mesh = mesh
	box.position = Vector3(-1.2, -0.8, 0)
	add_child(box)
	# A mesh made of arrays with a spatial shader: green.
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = PackedVector3Array([Vector3(-0.8, -0.8, 0), Vector3(0, 0.8, 0), Vector3(0.8, -0.8, 0)])
	var tri := ArrayMesh.new()
	tri.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	tri.surface_set_material(0, _shader("shader_type spatial;\nrender_mode unshaded, cull_disabled;\nvoid fragment() { ALBEDO = vec3(0.0, 1.0, 0.0); }"))
	var inst := MeshInstance3D.new()
	inst.mesh = tri
	inst.position = Vector3(1.2, -0.8, 0)
	add_child(inst)
