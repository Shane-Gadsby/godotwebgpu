extends Node
## Page query: ?mode=steady|disable|lowproc|offscreen|direct3d (see ../run.mjs). After FRAMES frames the page's
## window.presentState is "ready"; from then on "disable" and "offscreen" draw nothing into the canvas.

const FRAMES := 30

var mode := "steady"
var frame := 0
var spinner: Polygon2D


func _ready() -> void:
	if OS.has_feature("web"):
		var q = JavaScriptBridge.eval("new URLSearchParams(window.location.search).get('mode')")
		if q != null:
			mode = String(q)
	if mode.begins_with("direct"):
		if mode == "direct3d":
			_build_3d()
		else:
			_rect(Rect2(40, 40, 240, 280), Color(1, 0, 0))
			_rect(Rect2(360, 40, 240, 280), Color(0, 1, 0))
		var rid := get_viewport().get_viewport_rid()
		RenderingServer.viewport_attach_to_screen(rid, Rect2(Vector2(), Vector2(get_window().size)))
		RenderingServer.viewport_set_render_direct_to_screen(rid, true)
	else:
		_rect(Rect2(40, 40, 240, 280), Color(1, 0, 0))
		_rect(Rect2(360, 40, 240, 280), Color(0, 1, 0))
	if mode != "direct3d":
		# Top left only, so an upside-down picture does not pass.
		_rect(Rect2(0, 0, 30, 30), Color(0, 0, 1))
	if mode == "steady":
		spinner = Polygon2D.new()
		spinner.polygon = PackedVector2Array([Vector2(-20, -20), Vector2(20, -20), Vector2(0, 30)])
		spinner.position = Vector2(320, 180)
		add_child(spinner)
	if mode == "offscreen":
		# Work that runs every frame and never touches the canvas: a SubViewport nobody shows, with particles.
		var sv := SubViewport.new()
		sv.size = Vector2i(128, 128)
		sv.render_target_update_mode = SubViewport.UPDATE_ALWAYS
		add_child(sv)
		var p := GPUParticles2D.new()
		var pm := ParticleProcessMaterial.new()
		p.process_material = pm
		p.amount = 64
		p.position = Vector2(64, 64)
		sv.add_child(p)


func _rect(r: Rect2, c: Color) -> void:
	var cr := ColorRect.new()
	cr.position = r.position
	cr.size = r.size
	cr.color = c
	add_child(cr)


func _build_3d() -> void:
	# A near red box in front of a far, larger green one, added in the order that only a depth test gets right.
	var cam := Camera3D.new()
	cam.position = Vector3(0, 0, 4)
	add_child(cam)
	_box(Vector3(0, 0, 0.5), 1.0, Color(1, 0, 0), 0)
	_box(Vector3(0, 0, -1.5), 3.0, Color(0, 1, 0), 1)
	# Above the middle only, so an upside-down picture does not pass.
	_box(Vector3(0, 1.4, 0.5), 0.3, Color(0, 0, 1), 0)


func _box(at: Vector3, s: float, c: Color, priority: int) -> void:
	var m := MeshInstance3D.new()
	var b := BoxMesh.new()
	b.size = Vector3(s, s, 0.2)
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.albedo_color = c
	mat.render_priority = priority
	b.material = mat
	m.mesh = b
	m.position = at
	add_child(m)


func _process(delta: float) -> void:
	frame += 1
	if spinner:
		spinner.rotation += delta * 3.0
	if frame == FRAMES:
		if mode == "disable" or mode == "offscreen":
			RenderingServer.viewport_set_update_mode(get_viewport().get_viewport_rid(), RenderingServer.VIEWPORT_UPDATE_DISABLED)
		if mode == "lowproc":
			OS.low_processor_usage_mode = true
	if frame == FRAMES * 2 and OS.has_feature("web"):
		JavaScriptBridge.eval("window.presentState = 'ready'")
