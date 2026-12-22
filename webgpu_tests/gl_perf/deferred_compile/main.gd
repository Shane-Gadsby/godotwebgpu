extends Node3D
## Four things that each need a shader, left of the screen to right (80 px wide each, 60 px high, along the top):
##   0 a ColorRect with the default canvas shader (green), 1 a canvas shader that returns red,
##   2 a canvas shader the page's init script corrupts at the GL level (the "force_fail_marker" name), which must give an
##     error in the console at its first draw and leave a hole that shows what is behind it,
##   3 a ColorRect with a canvas shader that returns yellow.
## Behind them, over the whole screen, a 3D quad with an unshaded spatial shader (blue), so the scene shader is used too.
## Prints "[DEFERRED] ready" when it has drawn for a while.

const SETTLE_FRAMES := 20
var frames := 0


func _canvas_rect(x: int, code: String) -> ColorRect:
	var r := ColorRect.new()
	r.position = Vector2(x * 80, 0)
	r.size = Vector2(80, 60)
	if not code.is_empty():
		var s := Shader.new()
		s.code = code
		var m := ShaderMaterial.new()
		m.shader = s
		r.material = m
	else:
		r.color = Color(0, 1, 0)
	return r


func _ready() -> void:
	JavaScriptBridge.eval("window.__boot && window.__boot()")
	var cam := Camera3D.new()
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.size = 2.0
	cam.position = Vector3(0, 0, 2)
	add_child(cam)
	var quad := MeshInstance3D.new()
	var qm := QuadMesh.new()
	qm.size = Vector2(4, 2.4)
	quad.mesh = qm
	var s3 := Shader.new()
	s3.code = "shader_type spatial;\nrender_mode unshaded;\nvoid fragment() { ALBEDO = vec3(0.0, 0.0, 1.0); }\n"
	var m3 := ShaderMaterial.new()
	m3.shader = s3
	quad.material_override = m3
	add_child(quad)
	var layer := CanvasLayer.new()
	add_child(layer)
	layer.add_child(_canvas_rect(0, ""))
	layer.add_child(_canvas_rect(1, "shader_type canvas_item;\nvoid fragment() { COLOR = vec4(1.0, 0.0, 0.0, 1.0); }\n"))
	layer.add_child(_canvas_rect(2, "shader_type canvas_item;\nuniform float force_fail_marker = 1.0;\nvoid fragment() { COLOR = vec4(0.0, 1.0, 1.0, force_fail_marker); }\n"))
	layer.add_child(_canvas_rect(3, "shader_type canvas_item;\nvoid fragment() { COLOR = vec4(1.0, 1.0, 0.0, 1.0); }\n"))


func _process(_delta: float) -> void:
	frames += 1
	if frames == SETTLE_FRAMES:
		print("[DEFERRED] ready")
