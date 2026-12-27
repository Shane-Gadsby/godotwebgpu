extends Node
## Page query (or `-- mode=... shot=<png>` natively): steady|disable|lowproc|offscreen|direct2d|direct3d|normal2d|normal3d
## (see ../run.mjs and ../native.sh). After FRAMES frames the page's
## window.presentState is "ready"; from then on "disable" and "offscreen" draw nothing into the canvas.

const FRAMES := 30

var mode := "steady"
var frame := 0
var spinner: Polygon2D
var shot := ""
## Where the 2D scene goes: this node, or in the "rect" modes a SubViewport attached to part of the window.
var scene: Node = self

## In window coordinates, from the top left, as in every renderer.
const RECT := Rect2(40, 30, 560, 320)


func _ready() -> void:
	if OS.has_feature("web"):
		var q = JavaScriptBridge.eval("new URLSearchParams(window.location.search).get('mode')")
		if q != null:
			mode = String(q)
	else:
		for a in OS.get_cmdline_user_args():
			if a.begins_with("mode="):
				mode = a.trim_prefix("mode=")
			elif a.begins_with("shot="):
				shot = a.trim_prefix("shot=")
	var direct := mode.begins_with("direct")
	var vp: Viewport = get_viewport()
	if mode.ends_with("rect"):
		var sv := SubViewport.new()
		sv.size = Vector2i(RECT.size)
		sv.render_target_update_mode = SubViewport.UPDATE_ALWAYS
		add_child(sv)
		# Or the root viewport would be drawn over it.
		RenderingServer.viewport_set_update_mode(vp.get_viewport_rid(), RenderingServer.VIEWPORT_UPDATE_DISABLED)
		vp = sv
		scene = sv
		RenderingServer.viewport_attach_to_screen(vp.get_viewport_rid(), RECT)
	if direct or mode.begins_with("normal"):
		# "direct2d" and "normal2d" (and 3d) draw the same scene, so the direct-to-screen picture must match the ordinary one.
		if mode.ends_with("3d"):
			_build_3d()
		else:
			_rect(Rect2(40, 40, 240, 280), Color(1, 0, 0))
			_rect(Rect2(360, 40, 240, 280), Color(0, 1, 0))
		# Top left only, so an upside-down picture does not pass.
		_rect(Rect2(0, 0, 30, 30), Color(0, 0, 1))
		_build_screen_space()
	if direct:
		var rid := vp.get_viewport_rid()
		if scene == self:
			RenderingServer.viewport_attach_to_screen(rid, Rect2(Vector2(), Vector2(get_window().size)))
		RenderingServer.viewport_set_render_direct_to_screen(rid, true)
	elif not mode.begins_with("normal"):
		_rect(Rect2(40, 40, 240, 280), Color(1, 0, 0))
		_rect(Rect2(360, 40, 240, 280), Color(0, 1, 0))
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
	scene.add_child(cr)


## What depends on which way up the target is: the scissor rect of a clipping Control, SCREEN_UV and FRAGCOORD.
func _build_screen_space() -> void:
	var clip := Control.new()
	clip.position = Vector2(200, 10)
	clip.size = Vector2(60, 20)
	clip.clip_contents = true
	scene.add_child(clip)
	var inside := ColorRect.new()
	inside.position = Vector2(-10, -10)
	inside.size = Vector2(200, 200)
	inside.color = Color(1, 1, 0)
	clip.add_child(inside)
	# Green grows downwards in both.
	_shaded(Rect2(400, 4, 60, 30), "COLOR = vec4(0.0, step(0.05, SCREEN_UV.y), 1.0, 1.0);")
	_shaded(Rect2(480, 4, 60, 30), "COLOR = vec4(0.0, step(18.0, FRAGCOORD.y), 1.0, 1.0);")


func _shaded(r: Rect2, code: String) -> void:
	var cr := ColorRect.new()
	cr.position = r.position
	cr.size = r.size
	var sh := Shader.new()
	sh.code = "shader_type canvas_item;\nvoid fragment() {\n\t%s\n}" % code
	var mat := ShaderMaterial.new()
	mat.shader = sh
	cr.material = mat
	scene.add_child(cr)


func _build_3d() -> void:
	# A near red box in front of a far, larger green one, added in the order that only a depth test gets right.
	var cam := Camera3D.new()
	cam.position = Vector3(0, 0, 4)
	add_child(cam)
	_box(Vector3(0, 0, 0.5), 1.0, Color(1, 0, 0), 0)
	_box(Vector3(0, 0, -1.5), 3.0, Color(0, 1, 0), 1)
	# Above the middle only.
	_box(Vector3(0, 1.3, 0.5), 0.4, Color(1, 1, 1), 2)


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
	# The window grows under an attached viewport, which must stay where it was put, counted from the top.
	if frame == FRAMES and mode == "normalresizerect":
		DisplayServer.window_set_size(DisplayServer.window_get_size() + Vector2i(0, 60))
	if frame == FRAMES * 2:
		if OS.has_feature("web"):
			JavaScriptBridge.eval("window.presentState = 'ready'")
		elif not shot.is_empty():
			_save_shot()


## Natively (native.sh): the window as the X server has it, which is only what was presented.
func _save_shot() -> void:
	var img := DisplayServer.screen_get_image(DisplayServer.window_get_current_screen())
	img.get_region(Rect2i(DisplayServer.window_get_position(), DisplayServer.window_get_size())).save_png(shot)
	get_tree().quit()
