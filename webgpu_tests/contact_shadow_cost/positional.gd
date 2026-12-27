extends SceneTree
# Contact shadows of omni, spot and area lights (board task 1084). A low box with shadow casting OFF sits on a floor,
# seen from above and lit from the side, so only a contact shadow can darken the floor beside it. Measures the mean
# luminance of a patch there, for each light type and setting, in one process. Prints PASS/FAIL lines and RESULT.
#   godot --path <project> -s positional.gd

const SETTING := "rendering/lights_and_shadows/contact_shadow/"
const DEFAULT_BLUR := 2.0

var root3d: Node3D
var cam: Camera3D
var lights: Array[Light3D] = []
var failed := false


func _initialize() -> void:
	_run.call_deferred()


func _light(kind: String, x: float) -> Light3D:
	var light: Light3D
	match kind:
		"omni":
			light = OmniLight3D.new()
			light.omni_range = 4.0
		"spot":
			light = SpotLight3D.new()
			light.spot_range = 4.0
			light.spot_angle = 50.0
		"area":
			light = AreaLight3D.new()
			light.area_range = 4.0
			light.area_size = Vector2(0.1, 0.1)
	light.shadow_enabled = true
	light.shadow_contact_shadows_blur = 0.0
	root3d.add_child(light)
	light.look_at_from_position(Vector3(x, 0.35, 0.0), Vector3.ZERO, Vector3.UP)
	lights.push_back(light)
	return light


func _clear_lights() -> void:
	for l in lights:
		l.free()
	lights.clear()


func _shot() -> Image:
	for i in 12:
		await process_frame
	await RenderingServer.frame_post_draw
	return get_root().get_texture().get_image()


# Mean luminance of the floor patch beside the box, on the side away from a light at -x (side = 1) or +x (side = -1).
func _patch(img: Image, side: float) -> float:
	var centre := cam.unproject_position(Vector3(side * 0.085, 0.0, 0.0))
	var sum := 0.0
	var count := 0
	for x in range(-3, 4):
		for y in range(-20, 21):
			sum += img.get_pixel(int(centre.x) + x, int(centre.y) + y).get_luminance()
			count += 1
	return sum / count


# How rough the shadow is: each pixel's distance from the mean of its neighbours to the left and right, and above and
# below, averaged over the floor beside the box. A smooth gradient gives almost nothing, a dither pattern does not.
func _dither(img: Image) -> float:
	var at := cam.unproject_position(Vector3(0.05, 0.0, 0.0))
	var sum := 0.0
	var count := 0
	for x in range(2, 60):
		for y in range(-60, 61):
			var px := int(at.x) + x
			var py := int(at.y) + y
			var here := img.get_pixel(px, py).get_luminance()
			sum += absf(here - (img.get_pixel(px - 1, py).get_luminance() + img.get_pixel(px + 1, py).get_luminance()) * 0.5)
			sum += absf(here - (img.get_pixel(px, py - 1).get_luminance() + img.get_pixel(px, py + 1).get_luminance()) * 0.5)
			count += 2
	return sum / count


# The largest step between neighbouring pixels going away from the box, against the same floor without contact shadows.
func _largest_step(img: Image, lit: Image) -> float:
	var at := cam.unproject_position(Vector3(0.05, 0.0, 0.0))
	var largest := 0.0
	var previous := -1.0
	for x in range(3, 140):
		var share := 0.0
		for y in range(-20, 21):
			var px := int(at.x) + x
			var py := int(at.y) + y
			share += img.get_pixel(px, py).get_luminance() / lit.get_pixel(px, py).get_luminance()
		share /= 41.0
		if previous >= 0.0:
			largest = maxf(largest, absf(share - previous))
		previous = share
	return largest


# The share of the lit floor's luminance left at a pixel.
func _share(img: Image, lit: Image, x: int, y: int) -> float:
	return img.get_pixel(x, y).get_luminance() / lit.get_pixel(x, y).get_luminance()


# The grain the jittered rays leave in the shadow 10 to 30 pixels from the box: each pixel's distance from the mean of
# the ones above and below it, along the box, where the shadow itself does not change.
func _grain(img: Image, lit: Image) -> float:
	var at := cam.unproject_position(Vector3(0.04, 0.0, 0.0))
	var sum := 0.0
	var count := 0
	for x in range(10, 30):
		for y in range(-100, 101):
			var px := int(at.x) + x
			var py := int(at.y) + y
			sum += absf(2.0 * _share(img, lit, px, py) - _share(img, lit, px, py - 1) - _share(img, lit, px, py + 1))
			count += 1
	return sum / count


# How much of the lit floor the shadow takes right against the box.
func _contact_darkness(img: Image, lit: Image) -> float:
	var at := cam.unproject_position(Vector3(0.04, 0.0, 0.0))
	var sum := 0.0
	var count := 0
	for x in range(4, 9):
		for y in range(-40, 41):
			sum += 1.0 - _share(img, lit, int(at.x) + x, int(at.y) + y)
			count += 1
	return sum / count


func _check(what: String, ok: bool, detail: String) -> void:
	print("%s %s: %s" % ["PASS" if ok else "FAIL", what, detail])
	failed = failed or not ok


func _contact(enabled: bool, max_lights: int) -> void:
	ProjectSettings.set_setting(SETTING + "enabled", enabled)
	ProjectSettings.set_setting(SETTING + "max_positional_lights", max_lights)


# The per-light settings: their default, that the inspector shows them and that a saved scene keeps them, on every kind.
func _check_saving() -> void:
	for type in ["DirectionalLight3D", "OmniLight3D", "SpotLight3D", "AreaLight3D"]:
		var light: Light3D = ClassDB.instantiate(type)
		_check(type + " blur defaults to 2", light.shadow_contact_shadows_blur == DEFAULT_BLUR and light.get_param(Light3D.PARAM_CONTACT_SHADOW_BLUR) == DEFAULT_BLUR,
				"%s" % light.shadow_contact_shadows_blur)
		var shown := 0
		for property in light.get_property_list():
			if property.name in ["shadow_contact_shadows_allow", "shadow_contact_shadows_blur"] and property.usage & PROPERTY_USAGE_STORAGE and property.usage & PROPERTY_USAGE_EDITOR:
				shown += 1
		_check(type + " shows and stores its contact shadow settings", shown == 2, "%d of 2" % shown)
		var saved: Array[float] = []
		for value in [DEFAULT_BLUR, 5.0]:
			light.shadow_contact_shadows_blur = value
			light.shadow_contact_shadows_allow = value == DEFAULT_BLUR
			var scene := PackedScene.new()
			scene.pack(light)
			ResourceSaver.save(scene, "res://light.tscn")
			var loaded: Light3D = ResourceLoader.load("res://light.tscn", "", ResourceLoader.CACHE_MODE_IGNORE).instantiate()
			saved.push_back(loaded.shadow_contact_shadows_blur)
			_check(type + " saved with blur %s loads with it" % value,
					loaded.shadow_contact_shadows_blur == value and loaded.shadow_contact_shadows_allow == (value == DEFAULT_BLUR),
					"%s, allow %s" % [loaded.shadow_contact_shadows_blur, loaded.shadow_contact_shadows_allow])
			loaded.free()
		light.free()


func _run() -> void:
	_check_saving()
	root3d = Node3D.new()
	get_root().add_child(root3d)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	var we := WorldEnvironment.new()
	we.environment = env
	root3d.add_child(we)

	var floor_mesh := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(6, 6)
	floor_mesh.mesh = plane
	root3d.add_child(floor_mesh)

	var box := MeshInstance3D.new()
	var box_mesh := BoxMesh.new()
	box_mesh.size = Vector3(0.08, 0.08, 0.6)
	box.mesh = box_mesh
	box.position = Vector3(0, 0.04, 0)
	box.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root3d.add_child(box)

	cam = Camera3D.new()
	cam.fov = 50.0
	root3d.add_child(cam)
	cam.look_at_from_position(Vector3(0, 2.0, 0.001), Vector3.ZERO, Vector3.FORWARD)

	ProjectSettings.set_setting(SETTING + "surface_thickness", 0.1)
	print("adapter: ", RenderingServer.get_video_adapter_name())

	for kind in ["omni", "spot", "area"]:
		_clear_lights()
		var light := _light(kind, -0.6)
		_contact(false, 0)
		var off := await _shot()
		var lit := _patch(off, 1.0)
		_check(kind + " patch is lit without contact shadows", lit > 0.05, "%.4f" % lit)
		_contact(true, 0)
		var zero := await _shot()
		_check(kind + " with max_positional_lights 0 renders as with contact shadows off", zero.get_data() == off.get_data(), "%.4f" % _patch(zero, 1.0))
		_contact(true, 4)
		var on := _patch(await _shot(), 1.0)
		_check(kind + " contact shadow darkens the patch", on < lit * 0.75, "%.4f, lit %.4f" % [on, lit])
		light.shadow_contact_shadows_allow = false
		var disallowed := _patch(await _shot(), 1.0)
		_check(kind + " with shadow_contact_shadows_allow off is lit", disallowed > lit * 0.95, "%.4f, lit %.4f" % [disallowed, lit])
		light.shadow_contact_shadows_allow = true
		light.shadow_enabled = false
		var unshadowed := _patch(await _shot(), 1.0)
		_check(kind + " without shadows has no contact shadow", unshadowed > lit * 0.95, "%.4f, lit %.4f" % [unshadowed, lit])

	# Two lamps and one place: the lamp nearer the camera gets it.
	_clear_lights()
	_light("omni", -0.6)
	_light("omni", 0.6)
	for near in [-1.0, 1.0]:
		cam.look_at_from_position(Vector3(near * 0.4, 2.0, 0.001), Vector3(near * 0.4, 0, 0), Vector3.FORWARD)
		_contact(true, 0)
		var base := await _shot()
		_contact(true, 1)
		var one := await _shot()
		# The lamp at x = near * 0.6 shadows the patch on the other side of the box.
		var chosen := _patch(one, -near) / _patch(base, -near)
		var other := _patch(one, near) / _patch(base, near)
		_check("cap of 1, camera by the %s lamp" % ["left" if near < 0 else "right"], chosen < 0.94 and other > 0.98,
				"nearer lamp's patch %.2f of lit, farther lamp's %.2f" % [chosen, other])
		_contact(true, 2)
		var two := await _shot()
		_check("cap of 2 shadows both", _patch(two, -near) / _patch(base, -near) < 0.94 and _patch(two, near) / _patch(base, near) < 0.94,
				"%.2f and %.2f of lit" % [_patch(two, -near) / _patch(base, -near), _patch(two, near) / _patch(base, near)])

	# The noise of shadow_contact_shadows_blur must be resolved without temporal antialiasing, and a ray that runs out
	# must fade rather than stop. For a lamp and for the sun.
	cam.look_at_from_position(Vector3(0, 2.0, 0.001), Vector3.ZERO, Vector3.FORWARD)
	for kind in ["omni", "sun"]:
		_clear_lights()
		var light: Light3D
		if kind == "omni":
			light = _light(kind, -0.6)
		else:
			light = DirectionalLight3D.new()
			light.shadow_enabled = true
			root3d.add_child(light)
			light.look_at_from_position(Vector3(-0.6, 0.35, 0.0), Vector3.ZERO, Vector3.UP)
			lights.push_back(light)
		light.shadow_contact_shadows_blur = DEFAULT_BLUR
		_contact(false, 4)
		var lit := await _shot()
		_contact(true, 4)
		var blurred := await _shot()
		var rough := _dither(blurred) - _dither(lit)
		_check(kind + " blurred contact shadow has no dither", rough < 0.004, "%.5f above the lit floor's" % rough)
		# The filter widens with the distance to the caster: the grain goes further out, the contact stays.
		var grain := _grain(blurred, lit)
		var limit := 0.006 if kind == "omni" else 0.004
		_check(kind + " contact shadow is softened away from the caster", grain < limit, "grain %.4f, under %.4f" % [grain, limit])
		var contact := _contact_darkness(blurred, lit)
		_check(kind + " contact shadow stays against the caster", contact > 0.02, "takes %.3f of the lit floor" % contact)
		ProjectSettings.set_setting(SETTING + "shadow_length", 0) # Short, so that the ray ends inside the shadow.
		var short_ray := await _shot()
		ProjectSettings.set_setting(SETTING + "shadow_length", 1)
		var step := _largest_step(short_ray, lit)
		_check(kind + " contact shadow fades out where the ray ends", step < 0.04, "largest step %.3f of the lit floor" % step)

	print("RESULT: ", "FAIL" if failed else "PASS")
	quit(1 if failed else 0)
