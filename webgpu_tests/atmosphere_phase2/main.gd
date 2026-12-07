extends Node3D
# Atmosphere phase 2 (webgpu_notes/TASKS.md section 2.77): the sun's disc and its setting, shadowed light shafts, a moon
# with stars and the Milky Way, the atmosphere without a Sky, absorption presets and the time of day helper.
# Run with run.sh. Arguments after "--": --out=<dir> (default user://shots), --cases=a,b (default all),
# --size=WxH. Every case saves PNGs and prints "CHECK pass|fail name info"; the run ends with ATMO2_DONE.

var out_dir := "user://shots"
var bench := false # --bench: the frame time A/B instead of the cases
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
		elif a == "--bench":
			bench = true
		elif a == "--sky":
			with_sky = true
		elif a.begins_with("--cases="):
			only = a.substr(8).split(",")
	DirAccess.make_dir_recursive_absolute(out_dir)
	_build()
	if bench:
		await _run_bench()
		get_tree().quit()
		return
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

# --- Absorption presets ---

func case_presets() -> void:
	props.visible = false
	ground.visible = false
	_aim_light(sun, 40.0)
	_look(25.0, 90.0, 80.0)
	var region := Rect2i(0, 0, 1280, 300)
	var earth_plain := await _shot("preset_none")
	var results := {}
	for name in ["earth", "mars", "alien"]:
		var p := AtmospherePreset.new()
		match name:
			"earth": p.load_preset(AtmospherePreset.PRESET_EARTH)
			"mars": p.load_preset(AtmospherePreset.PRESET_MARS_DUST)
			"alien": p.load_preset(AtmospherePreset.PRESET_ALIEN_GREEN)
		env.atmosphere_preset = p
		var img := await _shot("preset_%s_noon" % name)
		results[name] = _mean(img, region)
		# The same planet with the sun on its horizon: look at the sky around the sun.
		_aim_light(sun, 3.0)
		_look(8.0, 0.0, 70.0)
		await _shot("preset_%s_sunset" % name)
		_aim_light(sun, 40.0)
		_look(25.0, 90.0, 80.0)
	var e: Color = results["earth"]
	var m: Color = results["mars"]
	var a: Color = results["alien"]
	_check("earth_preset_sky_is_blue", e.b > e.r * 1.4, "earth %s" % e)
	_check("mars_preset_sky_is_butterscotch", m.r > m.b * 1.3, "mars %s" % m)
	_check("alien_preset_sky_is_green", a.g > a.r * 1.2 and a.g > a.b * 1.1, "alien %s" % a)
	# The Earth preset is what the Environment's own properties already were.
	var earth_resource := AtmospherePreset.new()
	env.atmosphere_preset = earth_resource
	var earth_preset := _mean(await _shot("preset_earth_again"), region)
	env.atmosphere_preset = null
	var plain := _mean(await _shot("preset_none_again"), region)
	_check("earth_preset_matches_the_plain_properties", absf(_lum(earth_preset) - _lum(plain)) < 0.01, "preset %.4f plain %.4f" % [_lum(earth_preset), _lum(plain)])
	var mars_sunset := _mean(await _shot_with_preset("mars_sunset_check", AtmospherePreset.PRESET_MARS_DUST), Rect2i(540, 360, 200, 200))
	var earth_sunset := _mean(await _shot_with_preset("earth_sunset_check", AtmospherePreset.PRESET_EARTH), Rect2i(540, 360, 200, 200))
	_check("mars_sunset_is_bluer_than_earth_s", mars_sunset.b / max(mars_sunset.r, 0.001) > 1.5 * earth_sunset.b / max(earth_sunset.r, 0.001), "mars %s earth %s" % [mars_sunset, earth_sunset])

func _shot_with_preset(name: String, which: int) -> Image:
	var p := AtmospherePreset.new()
	p.load_preset(which)
	env.atmosphere_preset = p
	_aim_light(sun, 1.5)
	_look(3.0, 0.0, 70.0)
	return await _shot(name)

# --- The time of day helper ---

func case_time_of_day() -> void:
	var T = ClassDB.instantiate("AtmosphereTimeOfDay")
	# The sun at an equinox noon over the equator is overhead; at a solstice noon at 45 degrees it is 45 + 23.44 degrees from the horizon on either side.
	var s1: Dictionary = T.calculate(0.0, 0.0, 0.0, 2026, 3, 20, 12.1, 0.0)
	_check("equinox_noon_sun_is_overhead", s1.sun_elevation > 88.0, "elevation %.2f" % s1.sun_elevation)
	var s2: Dictionary = T.calculate(45.0, 0.0, 0.0, 2026, 6, 21, 12.03, 0.0)
	_check("june_solstice_noon_at_45_north", absf(s2.sun_elevation - 68.44) < 0.6, "elevation %.2f" % s2.sun_elevation)
	_check("june_solstice_noon_sun_is_south", absf(s2.sun_azimuth - 180.0) < 3.0, "azimuth %.1f" % s2.sun_azimuth)
	var s3: Dictionary = T.calculate(45.0, 0.0, 0.0, 2026, 12, 21, 11.97, 0.0)
	_check("december_solstice_noon_at_45_north", absf(s3.sun_elevation - 21.56) < 0.6, "elevation %.2f" % s3.sun_elevation)
	var s4: Dictionary = T.calculate(45.0, 0.0, 0.0, 2026, 6, 21, 0.0, 0.0)
	_check("midnight_sun_is_below_the_horizon", s4.sun_elevation < -20.0, "elevation %.2f" % s4.sun_elevation)
	var rise: Dictionary = T.calculate(45.0, 0.0, 0.0, 2026, 3, 20, 6.0, 0.0)
	_check("equinox_sun_rises_in_the_east", absf(rise.sun_azimuth - 90.0) < 8.0 and absf(rise.sun_elevation) < 5.0, "az %.1f el %.2f" % [rise.sun_azimuth, rise.sun_elevation])
	# North turns the world: with north at +90 degrees the sun that was south is toward... the direction rotates with it.
	var turned: Dictionary = T.calculate(45.0, 0.0, 0.0, 2026, 6, 21, 12.03, PI / 2.0)
	_check("north_angle_turns_the_sky", turned.sun_direction.distance_to(s2.sun_direction.rotated(Vector3.UP, -PI / 2.0)) < 0.01 or turned.sun_direction.distance_to(s2.sun_direction.rotated(Vector3.UP, PI / 2.0)) < 0.01, "%s vs %s" % [turned.sun_direction, s2.sun_direction])
	# The moon: new on 2026-12-09, full on 2026-12-24 (to within a day).
	var full: Dictionary = T.calculate(0.0, 0.0, 0.0, 2026, 12, 24, 1.5, 0.0)
	var new: Dictionary = T.calculate(0.0, 0.0, 0.0, 2026, 12, 9, 23.9, 0.0)
	_check("full_moon_is_lit", full.moon_illumination > 0.95 and absf(full.moon_phase - 0.5) < 0.05, "illumination %.3f phase %.3f" % [full.moon_illumination, full.moon_phase])
	_check("new_moon_is_dark", new.moon_illumination < 0.05, "illumination %.3f" % new.moon_illumination)
	# The star sphere: a rotation, with the celestial pole at the latitude's elevation, due north.
	var basis: Basis = s2.stars_basis
	var pole := basis.transposed() * Vector3.UP
	_check("stars_basis_is_a_rotation", absf(basis.determinant() - 1.0) < 0.001 and basis.orthonormalized().is_equal_approx(basis), "det %.4f" % basis.determinant())
	_check("celestial_pole_is_at_the_latitude", absf(rad_to_deg(asin(pole.y)) - 45.0) < 0.1 and pole.z < -0.5, "pole %s" % pole)
	# Placing the lights.
	T.latitude = 45.0
	T.month = 6
	T.day = 21
	T.hour = 12.03
	T.sun_path = NodePath("../Sun")
	T.moon_path = NodePath("../Moon")
	T.environment = env
	T.name = "TimeOfDay"
	sun.name = "Sun"
	moon.name = "Moon"
	add_child(T)
	T.hour = 12.03
	var placed: Vector3 = sun.global_basis.z
	_check("helper_aims_the_sun_light", placed.distance_to(s2.sun_direction) < 0.01, "%s vs %s" % [placed, s2.sun_direction])
	T.hour = 0.0
	_check("helper_sets_the_star_sphere", env.atmosphere_stars_rotation.length() > 0.01, "%s" % env.atmosphere_stars_rotation)
	T.queue_free()
	sun.name = "SunLight"
	moon.name = "MoonLight"

# Run only on request: a day of sky as a numbered PNG sequence (ffmpeg makes the video).
func case_zz_sweep() -> void:
	if not ("zz_sweep" in OS.get_cmdline_user_args()[-1] or "--cases=zz_sweep" in OS.get_cmdline_user_args()):
		return
	var T = ClassDB.instantiate("AtmosphereTimeOfDay")
	T.latitude = 40.0
	T.month = 9
	T.day = 10
	T.sun_path = NodePath("../Sun")
	T.moon_path = NodePath("../Moon")
	T.environment = env
	sun.name = "Sun"
	moon.name = "Moon"
	add_child(T)
	moon.visible = true
	moon.light_energy = 0.15
	moon.light_color = Color(0.8, 0.88, 1.0)
	env.atmosphere_moon_enabled = true
	env.atmosphere_stars_intensity = 1.0
	env.atmosphere_milky_way_intensity = 1.0
	env.atmosphere_shafts = 1.0
	env.atmosphere_aerial_distance_scale = 4.0
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	env.tonemap_exposure = 1.0
	_look(6.0, 90.0, 80.0)
	DirAccess.make_dir_recursive_absolute(out_dir.path_join("sweep"))
	var frames := 150
	for i in frames:
		T.hour = 4.0 + 18.0 * float(i) / float(frames - 1)
		# Turn the camera to face the sun while it is up, the moon after.
		var d: Vector3 = sun.global_basis.z if T.get_sky().sun_elevation > -4.0 else moon.global_basis.z
		d.y = clamp(d.y, 0.05, 0.6)
		cam.look_at(cam.position + d, Vector3.UP)
		for k in 3:
			await get_tree().process_frame
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(out_dir.path_join("sweep/f%03d.png" % i))
	T.queue_free()
	sun.name = "SunLight"
	moon.name = "MoonLight"


# --- Frame time: the atmosphere off against on, and each phase 2 feature on top ---
# 1920 x 1080 shown in a quarter size window (webgpu_notes/TASKS.md trap 126: a full size window on Xvfb measures the copy), the
# mean of the GPU time over every frame, the arms interleaved round after round because the GPU is shared.

func _bench_arm(arm: String) -> void:
	_reset()
	# Everything the arms share: a lit scene with shadows, a camera that turns every frame (nothing is cached).
	props.visible = true
	ground.visible = true
	_aim_light(sun, 25.0)
	# A real frame's worth of other work, the same in every arm: with next to nothing to draw the GPU idles at 210 MHz and
	# the arms are measured at a clock that changes under them (the same 0.2 ms frame took 0.2 or 2 ms, by round). A frame
	# of about 5 ms keeps it at its boost clock, as in a game.
	env.ssao_enabled = true
	env.ssil_enabled = true
	env.ssr_enabled = true
	env.glow_enabled = true
	env.sdfgi_enabled = true
	if arm == "off":
		env.atmosphere_enabled = false
		var sky := Sky.new()
		sky.sky_material = ProceduralSkyMaterial.new()
		env.sky = sky
		return
	env.atmosphere_aerial_distance_scale = 4.0
	if arm == "shafts":
		env.atmosphere_shafts = 1.0
	if arm == "day_extras":
		# By day, with a moon in the sky as well: the moon's own volumes, its disc, stars (hidden by the sun, but drawn), a corona.
		moon.visible = true
		moon.light_energy = 0.15
		_aim_light(moon, 40.0, 20.0)
		env.atmosphere_moon_enabled = true
		env.atmosphere_stars_intensity = 1.0
		env.atmosphere_milky_way_intensity = 1.0
		env.atmosphere_sun_corona = 1.0
	if arm == "night_base" or arm == "night":
		_aim_light(sun, -30.0)
		moon.visible = true
		moon.light_energy = 0.15
		_aim_light(moon, 40.0, 20.0)
	if arm == "night":
		env.atmosphere_moon_enabled = true
		env.atmosphere_stars_intensity = 1.0
		env.atmosphere_milky_way_intensity = 1.0

func _run_bench() -> void:
	var win := get_window()
	win.content_scale_mode = Window.CONTENT_SCALE_MODE_VIEWPORT
	win.content_scale_size = Vector2i(1920, 1080)
	win.size = Vector2i(480, 270)
	await get_tree().process_frame
	var vp := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	var arms := ["off", "on", "shafts", "day_extras", "night_base", "night"]
	var rounds := 10
	var frames := 150
	var sums := {}
	var per_round := {}
	for a in arms:
		per_round[a] = []
	for r in rounds:
		for a in arms:
			_bench_arm(a)
			cam.position = Vector3(0, 2, 0)
			var yaw := 0.0
			for i in 30:
				yaw += 0.01
				cam.rotation = Vector3(0.05, yaw, 0)
				await get_tree().process_frame
			var total := 0.0
			for i in frames:
				yaw += 0.01
				cam.rotation = Vector3(0.05, yaw, 0)
				await get_tree().process_frame
				total += RenderingServer.viewport_get_measured_render_time_gpu(vp)
			per_round[a].append(total / frames)
	# Where the atmosphere's GPU time goes, from the renderer's own timestamps, for the arms that differ in what they run.
	var rd := RenderingServer.get_rendering_device()
	for a in ["on", "shafts", "night"]:
		_bench_arm(a)
		var yaw := 0.0
		var spans := {}
		var counted := 0
		for i in 150:
			yaw += 0.01
			cam.rotation = Vector3(0.05, yaw, 0)
			await get_tree().process_frame
			if i < 30:
				continue
			var n := rd.get_captured_timestamps_count()
			var names := []
			var times := []
			for k in n:
				names.append(rd.get_captured_timestamp_name(k))
				times.append(rd.get_captured_timestamp_gpu_time(k))
			for k in range(1, n):
				var key: String = names[k]
				if key.begins_with("Atmosphere") or key.begins_with("Update Volumetric") or key.begins_with("Render Setup") or key.begins_with("Setup Sky") or key.begins_with("Render Sky") or key.begins_with("Pre Opaque"):
					spans[key] = spans.get(key, 0.0) + (times[k] - times[k - 1]) / 1000.0
			counted += 1
		var line := "PASSES %s:" % a
		for key in spans:
			line += " [%s %.3f ms]" % [key, spans[key] / counted]
		print(line)
	# The GPU's clock changes between rounds on a machine without a locked clock (the same arm took 1.3 or 8.5 ms): the rounds
	# within 1.6 times the fastest round of any arm were measured at the boost clock, and those are the ones compared.
	var fastest := 1e9
	for a in arms:
		for x in per_round[a]:
			fastest = min(fastest, x)
	for a in arms:
		var v: Array = per_round[a]
		var fast := []
		for x in v:
			if x < 1.6 * fastest:
				fast.append(x)
		var mean := 0.0
		for x in fast:
			mean += x
		mean /= max(fast.size(), 1)
		var sorted := fast.duplicate()
		sorted.sort()
		print("BENCH %s boost-clock mean %.3f ms (%d of %d rounds) min %.3f median %.3f all rounds %s" % [a, mean, fast.size(), v.size(), sorted[0] if sorted.size() else 0.0, sorted[sorted.size() / 2] if sorted.size() else 0.0, v.map(func(x): return snappedf(x, 0.001))])
	print("BENCH_DONE")
