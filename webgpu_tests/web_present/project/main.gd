extends Node
## Page query (or `-- mode=... shot=<png>` natively): steady|disable|lowproc|offscreen|direct2d|direct3d|normal2d|normal3d
## The auto* and normal* pairs are for rendering/gl_compatibility/direct_to_screen (task 856): autoX is normalX with it on.
## (see ../run.mjs and ../native.sh). After FRAMES frames the page's
## window.presentState is "ready"; from then on "disable" and "offscreen" draw nothing into the canvas.

const FRAMES := 30

var mode := "steady"
var frame := 0
var spinner: Polygon2D
var shot := ""
## The mode without its "auto" or "normal".
var mode_key := ""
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
	if mode.begins_with("auto"):
		# Natively. A web export has it on already (the .web override), which is what these measure there.
		ProjectSettings.set_setting("rendering/gl_compatibility/direct_to_screen", true)
		mode_key = mode.trim_prefix("auto")
	elif mode.begins_with("normal"):
		mode_key = mode.trim_prefix("normal")
	# What autoX is measured against, and "direct" by hand: the offscreen path, which a web export no longer takes by
	# default. "disable", "lowproc" and "offscreen" stay on the default, as a game gets them.
	if mode == "steady" or mode.begins_with("normal") or direct:
		ProjectSettings.set_setting("rendering/gl_compatibility/direct_to_screen", false)
		ProjectSettings.set_setting("rendering/gl_compatibility/direct_to_screen.web", false)
	var auto := not mode_key.is_empty() and mode.begins_with("auto")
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
	match mode_key:
		"transparent":
			vp.transparent_bg = true
		"hdr":
			vp.use_hdr_2d = true
	if direct or auto and mode_key != "steady" or mode.begins_with("normal") and mode_key != "steady":
		# "direct2d" and "normal2d" (and 3d) draw the same scene, so the direct-to-screen picture must match the ordinary one.
		if mode_key == "3d" or (direct and mode.ends_with("3d")):
			# For auto3d the camera comes later, so that 3D has to take the viewport back.
			if not auto:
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
	elif mode_key.is_empty() or mode_key == "steady":
		_rect(Rect2(40, 40, 240, 280), Color(1, 0, 0))
		_rect(Rect2(360, 40, 240, 280), Color(0, 1, 0))
		# Top left only, so an upside-down picture does not pass.
		_rect(Rect2(0, 0, 30, 30), Color(0, 0, 1))
	if mode == "steady" or mode_key == "steady":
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


## The items which read the screen back, in a layer of their own, so that the first layer is already in the window when
## they are reached.
func _build_readers(group: bool) -> void:
	var layer := CanvasLayer.new()
	add_child(layer)
	if group:
		var copy := BackBufferCopy.new()
		copy.copy_mode = BackBufferCopy.COPY_MODE_VIEWPORT
		layer.add_child(copy)
		var cg := CanvasGroup.new()
		cg.self_modulate = Color(1, 1, 1, 0.5)
		layer.add_child(cg)
		var cr := ColorRect.new()
		cr.position = Vector2(100, 100)
		cr.size = Vector2(200, 100)
		cr.color = Color(1, 1, 0)
		cg.add_child(cr)
	var sc := ColorRect.new()
	sc.position = Vector2(300, 220)
	sc.size = Vector2(200, 100)
	var sh := Shader.new()
	sh.code = "shader_type canvas_item;\nuniform sampler2D screen : hint_screen_texture, filter_nearest;\nvoid fragment() {\n\tCOLOR = texture(screen, SCREEN_UV - vec2(0.3125, 0.25));\n}"
	var mat := ShaderMaterial.new()
	mat.shader = sh
	sc.material = mat
	layer.add_child(sc)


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
		if mode_key == "3d":
			_build_3d()
		if mode_key == "read":
			# The screenshot without waiting for the frame: ends direct drawing, and this first one may be black.
			get_viewport().get_texture().get_image()
		if mode_key == "resize":
			get_window().size = Vector2i(800, 450)
		if mode == "disable" or mode == "offscreen":
			RenderingServer.viewport_set_update_mode(get_viewport().get_viewport_rid(), RenderingServer.VIEWPORT_UPDATE_DISABLED)
		if mode == "lowproc":
			OS.low_processor_usage_mode = true
	# The window grows under an attached viewport, which must stay where it was put, counted from the top.
	if frame == FRAMES and mode == "normalresizerect":
		DisplayServer.window_set_size(DisplayServer.window_get_size() + Vector2i(0, 60))
	# One frame before the shot, so the picture is of the very frame which first meets them.
	if frame == FRAMES * 2 - 1 and (mode_key == "screen" or mode_key == "group"):
		_build_readers(mode_key == "group")
	if frame == FRAMES * 2:
		if OS.has_feature("web"):
			print("texture_memory=%d" % Performance.get_monitor(Performance.RENDER_TEXTURE_MEM_USED))
			JavaScriptBridge.eval("window.presentState = 'ready'")
		elif not shot.is_empty():
			_save_shot()


## Natively (native.sh): the window as the X server has it, which is only what was presented.
func _save_shot() -> void:
	# What the render targets and textures take, which the window's own picture does not.
	print("texture_memory=%d" % Performance.get_monitor(Performance.RENDER_TEXTURE_MEM_USED))
	var img: Image
	if mode_key == "await":
		await RenderingServer.frame_post_draw
		img = get_viewport().get_texture().get_image()
	elif mode_key == "read":
		img = get_viewport().get_texture().get_image()
	else:
		img = DisplayServer.screen_get_image(DisplayServer.window_get_current_screen())
		img = img.get_region(Rect2i(DisplayServer.window_get_position(), DisplayServer.window_get_size()))
	img.save_png(shot)
	get_tree().quit()
