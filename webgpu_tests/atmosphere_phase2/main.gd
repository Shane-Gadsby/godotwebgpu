extends Node3D
# Atmosphere phase 2 (webgpu_notes/TASKS.md section 2.77): the sun's disc and its setting, shadowed light shafts, a moon
# with stars and the Milky Way, the atmosphere without a Sky, absorption presets and the time of day helper.
# Run with run.sh. Arguments after "--": --out=<dir> (default user://shots), --cases=a,b (default all),
# --size=WxH. Every case saves PNGs and prints "CHECK pass|fail name info"; the run ends with ATMO2_DONE.

var out_dir := "user://shots"
var with_sky := false # --sky: give the Environment an empty Sky instead of relying on the atmosphere's own
var failures := 0
var env: Environment
var we: WorldEnvironment
var sun: DirectionalLight3D
var moon: DirectionalLight3D
var cam: Camera3D
var ground: MeshInstance3D
var props: Node3D

func _ready() -> void:
	var only: PackedStringArray = []
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.substr(6)
		elif a == "--sky":
			with_sky = true
		elif a.begins_with("--cases="):
			only = a.substr(8).split(",")
	DirAccess.make_dir_recursive_absolute(out_dir)
	_build()
	for m in get_method_list():
		if not String(m.name).begins_with("case_"):
			continue
		var cname := String(m.name).substr(5)
		if only.size() > 0 and not (cname in only):
			continue
		print("CASE ", cname)
		_reset()
		await call(m.name)
	print("ATMO2_DONE failures=", failures)
	get_tree().quit(1 if failures > 0 else 0)

func _build() -> void:
	env = Environment.new()
	env.background_mode = Environment.BG_SKY # Deliberately no Sky: the atmosphere draws it.
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.atmosphere_enabled = true
	we = WorldEnvironment.new()
	we.environment = env
	add_child(we)
	sun = DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 3000.0
	add_child(sun)
	moon = DirectionalLight3D.new()
	moon.light_energy = 0.0
	moon.visible = false
	add_child(moon)
	cam = Camera3D.new()
	cam.position = Vector3(0, 2, 0)
	cam.far = 200000.0
	add_child(cam)
	ground = MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60000, 60000)
	ground.mesh = pm
	var gm := StandardMaterial3D.new()
	gm.albedo_color = Color(0.25, 0.3, 0.2)
	gm.roughness = 1.0
	ground.material_override = gm
	add_child(ground)
	props = Node3D.new()
	add_child(props)
	for i in 40:
		var b := MeshInstance3D.new()
		var bm := BoxMesh.new()
		bm.size = Vector3(60, 150 + 40 * (i % 5), 60)
		b.mesh = bm
		var m := StandardMaterial3D.new()
		m.albedo_color = Color(0.55, 0.55, 0.6)
		b.material_override = m
		var a := TAU * float(i) / 40.0
		var dist := 600.0 + 700.0 * i
		b.position = Vector3(sin(a) * dist, bm.size.y * 0.5, -cos(a) * dist)
		props.add_child(b)

func _reset() -> void:
	# Everything the cases touch, back to the Earth defaults.
	var fresh := Environment.new()
	for p in fresh.get_property_list():
		if String(p.name).begins_with("atmosphere_"):
			env.set(p.name, fresh.get(p.name))
	env.atmosphere_enabled = true
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new() if with_sky else null
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	ground.visible = true
	props.visible = true
	sun.visible = true
	sun.light_energy = 1.0
	sun.light_angular_distance = 0.0 # Take the real sun's size from the atmosphere.
	moon.visible = false
	moon.light_energy = 0.0
	cam.position = Vector3(0, 2, 0)
	cam.fov = 75.0
	cam.rotation = Vector3.ZERO
	get_viewport().size = Vector2i(1280, 720)

func _dir(elevation: float, azimuth := 0.0) -> Vector3:
	var el := deg_to_rad(elevation)
	var az := deg_to_rad(azimuth)
	return Vector3(sin(az) * cos(el), sin(el), -cos(az) * cos(el))

func _aim_light(l: Light3D, elevation: float, azimuth := 0.0) -> void:
	# +Z of the light's basis points toward the light.
	var d := _dir(elevation, azimuth)
	l.basis = Basis.looking_at(-d, Vector3.UP if absf(d.y) < 0.99 else Vector3.RIGHT)

func _look(elevation: float, azimuth := 0.0, fov := 75.0) -> void:
	cam.fov = fov
	var d := _dir(elevation, azimuth)
	cam.look_at(cam.position + d, Vector3.UP if absf(d.y) < 0.99 else Vector3.RIGHT)

func _settle(frames := 10) -> void:
	for i in frames:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw

func _shot(name: String) -> Image:
	await _settle()
	var img := get_viewport().get_texture().get_image()
	img.save_png(out_dir.path_join(name + ".png"))
	return img

func _lum(c: Color) -> float:
	return c.r * 0.2126 + c.g * 0.7152 + c.b * 0.0722

func _mean(img: Image, r: Rect2i) -> Color:
	var s := Color(0, 0, 0, 0)
	var n := 0
	for y in range(r.position.y, r.end.y):
		for x in range(r.position.x, r.end.x):
			s += img.get_pixel(x, y)
			n += 1
	return s / float(max(n, 1))

func _count_bright(img: Image, threshold: float, r := Rect2i()) -> int:
	if r.size == Vector2i.ZERO:
		r = Rect2i(Vector2i.ZERO, img.get_size())
	var n := 0
	for y in range(r.position.y, r.end.y):
		for x in range(r.position.x, r.end.x):
			if _lum(img.get_pixel(x, y)) > threshold:
				n += 1
	return n

func _check(name: String, ok: bool, info := "") -> void:
	if not ok:
		failures += 1
	print("CHECK ", "pass " if ok else "fail ", name, " ", info)

func _has(obj: Object, prop: String) -> bool:
	for p in obj.get_property_list():
		if p.name == prop:
			return true
	return false

# --- The sun ---

func _zoom_on_sun(elevation: float) -> void:
	_aim_light(sun, elevation)
	_look(elevation, 0.0, 6.0)

func case_sun_limb() -> void:
	ground.visible = false
	props.visible = false
	env.atmosphere_sun_disc_intensity = 0.25
	_zoom_on_sun(30.0)
	env.atmosphere_sun_limb_darkening = 0.0
	var flat := await _shot("sun_limb_off")
	env.atmosphere_sun_limb_darkening = 1.0
	var dark := await _shot("sun_limb_on")
	var c := Vector2i(640, 360)
	# The disc is about 0.0047 rad across half its width: 0.0047 / (6 deg / 720 px) = 32 px at the centre of the view.
	var centre_off := _lum(_mean(flat, Rect2i(c - Vector2i(3, 3), Vector2i(6, 6))))
	var edge_off := _lum(_mean(flat, Rect2i(c + Vector2i(24, -3), Vector2i(6, 6))))
	var centre_on := _lum(_mean(dark, Rect2i(c - Vector2i(3, 3), Vector2i(6, 6))))
	var edge_on := _lum(_mean(dark, Rect2i(c + Vector2i(24, -3), Vector2i(6, 6))))
	_check("limb_darkening_off_is_flat", absf(centre_off - edge_off) < 0.03 * centre_off, "centre %.3f edge %.3f" % [centre_off, edge_off])
	_check("limb_darkening_on_dims_the_edge", edge_on < 0.9 * centre_on, "centre %.3f edge %.3f" % [centre_on, edge_on])

func case_sun_size() -> void:
	ground.visible = false
	props.visible = false
	env.atmosphere_sun_disc_intensity = 1.0
	_aim_light(sun, 30.0)
	_look(30.0, 0.0, 30.0)
	var small := _count_bright(await _shot("sun_size_default"), 0.9)
	env.atmosphere_sun_angular_size = 3.0
	var big := _count_bright(await _shot("sun_size_3deg"), 0.9)
	_check("angular_size_enlarges_the_disc", big > 8 * small and small > 0, "default %d px, 3 deg %d px" % [small, big])

func case_sun_corona() -> void:
	ground.visible = false
	props.visible = false
	_aim_light(sun, 30.0)
	_look(30.0, 0.0, 12.0)
	var off := await _shot("sun_corona_off")
	env.atmosphere_sun_corona = 2.0
	var on := await _shot("sun_corona_on")
	# Outside the disc (about 16 px in radius at this zoom), two to three radii from its centre.
	var r := Rect2i(Vector2i(640 + 34, 360 - 10), Vector2i(20, 20))
	var l_off := _lum(_mean(off, r))
	var l_on := _lum(_mean(on, r))
	_check("corona_adds_light_around_the_disc", l_on > 1.15 * l_off, "off %.3f on %.3f" % [l_off, l_on])

func case_sun_sets_behind_the_planet() -> void:
	ground.visible = false
	props.visible = false
	var counts := []
	for elev in [1.0, 0.0, -0.2, -0.6]:
		_aim_light(sun, elev)
		_look(0.0, 0.0, 14.0)
		var img := await _shot("sunset_%+.1f" % elev)
		# The disc is clipped white in the tonemapped picture, and the sky around the horizon is not.
		counts.append(_count_bright(img, 0.9))
	print("sunset counts ", counts)
	_check("sun_is_whole_above_the_horizon", counts[0] > 100, str(counts))
	_check("sun_is_cut_by_the_horizon", counts[1] > 0 and counts[1] < counts[0] and counts[2] < counts[1], str(counts))
	_check("sun_is_gone_below_the_planet", counts[3] == 0, str(counts))

# --- Light shafts ---

func _add_shaft_wall() -> Array:
	# A row of tall slabs between the camera and a low sun, with gaps: the air behind it is in shadow in stripes.
	var made := []
	for i in range(-8, 9):
		var b := MeshInstance3D.new()
		var bm := BoxMesh.new()
		bm.size = Vector3(16, 300, 6)
		b.mesh = bm
		var m := StandardMaterial3D.new()
		m.albedo_color = Color(0.2, 0.2, 0.22)
		b.material_override = m
		b.position = Vector3(i * 40.0, 150.0, -330.0)
		add_child(b)
		made.append(b)
	return made

func case_shafts() -> void:
	props.visible = false
	var wall := _add_shaft_wall()
	_aim_light(sun, 7.0)
	_look(5.0, 0.0, 75.0)
	env.atmosphere_aerial_distance_scale = 10.0
	env.atmosphere_mie_density = 4.0
	var off := await _shot("shafts_off")
	env.atmosphere_shafts = 1.0
	var on := await _shot("shafts_on")
	var whole := Rect2i(Vector2i.ZERO, off.get_size())
	var l_off := _lum(_mean(off, whole))
	var l_on := _lum(_mean(on, whole))
	var diff := 0.0
	for y in range(0, 720, 4):
		for x in range(0, 1280, 4):
			diff += absf(_lum(on.get_pixel(x, y)) - _lum(off.get_pixel(x, y)))
	diff /= (720 / 4) * (1280 / 4)
	_check("shafts_take_light_from_the_shadowed_air", l_on < 0.99 * l_off and diff > 0.004, "mean off %.4f on %.4f, mean difference %.4f" % [l_off, l_on, diff])
	for b in wall:
		b.queue_free()

func _row_variation(img: Image, y: int) -> float:
	var sum := 0.0
	var sum2 := 0.0
	var n := 0
	for x in range(0, img.get_width(), 2):
		var l := _lum(img.get_pixel(x, y))
		sum += l
		sum2 += l * l
		n += 1
	var mean := sum / n
	return sqrt(max(sum2 / n - mean * mean, 0.0))

# --- No Sky resource ---

func case_no_sky_resource() -> void:
	_aim_light(sun, 35.0)
	_look(20.0, 0.0, 75.0)
	env.sky = null
	var on := await _shot("no_sky_atmosphere")
	var l_on := _lum(_mean(on, Rect2i(0, 0, 1280, 200)))
	env.atmosphere_enabled = false
	var off := await _shot("no_sky_atmosphere_off")
	var l_off := _lum(_mean(off, Rect2i(0, 0, 1280, 200)))
	_check("atmosphere_draws_the_sky_without_a_sky_resource", l_on > 0.1 and l_off < 0.02, "on %.3f off %.3f" % [l_on, l_off])

# --- The moon, stars and the Milky Way ---

func _night_setup() -> void:
	ground.visible = false
	props.visible = false
	_aim_light(sun, -40.0)
	sun.light_energy = 1.0
	moon.visible = true
	moon.light_energy = 0.2
	moon.light_color = Color(0.8, 0.88, 1.0)
	moon.light_angular_distance = 0.0
	_aim_light(moon, 32.0, 20.0)
	env.atmosphere_moon_enabled = true

func case_moon() -> void:
	_night_setup()
	_look(32.0, 20.0, 12.0)
	env.atmosphere_moon_enabled = false
	var off := await _shot("moon_off")
	env.atmosphere_moon_enabled = true
	var on := await _shot("moon_on")
	var disc := _count_bright(on, 0.5)
	var sky_off := _lum(_mean(off, Rect2i(0, 0, 300, 200)))
	var sky_on := _lum(_mean(on, Rect2i(0, 0, 300, 200)))
	_check("moon_disc_is_drawn", disc > 100 and _count_bright(off, 0.5) == 0, "bright px on %d off %d" % [disc, _count_bright(off, 0.5)])
	_check("moon_scatters_light_into_the_night_sky", sky_on > 1.5 * sky_off, "sky off %.4f on %.4f" % [sky_off, sky_on])
	# A moon on the other side of the sun is a full moon; beside it, a crescent.
	_aim_light(sun, -40.0, 20.0 + 180.0)
	var full := _count_bright(await _shot("moon_full"), 0.5)
	_aim_light(sun, 0.0, 20.0 + 100.0)
	var half := _count_bright(await _shot("moon_quarter"), 0.5)
	_check("moon_has_phases", half < 0.8 * full, "bright px full %d quarter %d" % [full, half])

func case_stars() -> void:
	_night_setup()
	env.atmosphere_moon_enabled = false
	_look(60.0, 0.0, 90.0)
	var off := await _shot("stars_off")
	env.atmosphere_stars_intensity = 1.0
	var stars := await _shot("stars_on")
	env.atmosphere_milky_way_intensity = 1.0
	var mw := await _shot("stars_milky_way")
	var n_off := _count_bright(off, 0.12)
	var n_stars := _count_bright(stars, 0.12)
	_check("stars_appear_at_night", n_stars > n_off + 20, "bright px off %d on %d" % [n_off, n_stars])
	var whole := Rect2i(Vector2i.ZERO, off.get_size())
	_check("milky_way_adds_a_band", _lum(_mean(mw, whole)) > 1.2 * _lum(_mean(stars, whole)), "mean %.4f vs %.4f" % [_lum(_mean(mw, whole)), _lum(_mean(stars, whole))])
	# By day they are hidden.
	_aim_light(sun, 45.0)
	env.atmosphere_stars_intensity = 0.0
	env.atmosphere_milky_way_intensity = 0.0
	var day_off := await _shot("stars_by_day_off")
	env.atmosphere_stars_intensity = 1.0
	env.atmosphere_milky_way_intensity = 1.0
	var day := await _shot("stars_by_day")
	var day_diff := absf(_lum(_mean(day, whole)) - _lum(_mean(day_off, whole)))
	_check("stars_are_hidden_by_day", day_diff < 0.003, "mean difference by day %.5f" % day_diff)
