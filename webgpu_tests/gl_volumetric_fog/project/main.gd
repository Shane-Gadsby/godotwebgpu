## Draws one scene with volumetric fog under each setting in VARIANTS into a 960x540 viewport and saves the pictures to
## the folder after "--". With a second folder (the same pictures drawn by Forward+), it checks that over a grid of
## patches each setting changes the Compatibility picture as it changes the Forward+ one.
## Each shadowed light must also darken the fog at a point its occluder shades, and an off-centre camera (in both
## renderers) must show what a wider centred one shows there.
## The surfaces are dark, so that what differs between the variants is mostly the fog. They are shaded, as Forward+
## draws no directional shadow into the fog of a scene of unshaded materials.
extends Node

const SIZE := Vector2i(960, 540)
const PATCH := 12 # Half size of a sampled square, in pixels.
# Where on screen each shadowed light's fog is shaded, and how much of the unshadowed light may remain.
const SHADED := {"sun_shadowed": [Vector2i(420, 225), 0.5], "omni_shadowed": [Vector2i(420, 225), 0.5],
		"spot_shadowed": [Vector2i(540, 315), 0.75]}
const FRAMES := 40 # For temporal reprojection to settle, and for shaders to compile.

# name -> [base variant, tolerance in 8-bit steps, changes]. The changes are on top of the base's.
const VARIANTS := {
	"off": ["", 0.0, {"volumetric_fog_enabled": false}],
	# Global fog, lit by the unshadowed lights.
	"fog": ["off", 8.0, {"volumetric_fog_enabled": true}],
	"dense": ["fog", 8.0, {"volumetric_fog_density": 0.12}],
	"albedo": ["fog", 8.0, {"volumetric_fog_albedo": Color(0.2, 0.9, 0.3)}],
	"emission": ["fog", 8.0, {"volumetric_fog_emission": Color(0.1, 0.05, 0.3), "volumetric_fog_emission_energy": 2.0}],
	"anisotropy": ["fog", 8.0, {"volumetric_fog_anisotropy": 0.8}],
	"length": ["fog", 8.0, {"volumetric_fog_length": 24.0}],
	"spread": ["off", 8.0, {"volumetric_fog_enabled": true, "volumetric_fog_detail_spread": 0.6}],
	"ambient": ["fog", 8.0, {"volumetric_fog_ambient_inject": 0.3, "ambient_light_energy": 2.0, "ambient_light_color": Color(1, 1, 1)}],
	"no_temporal": ["off", 10.0, {"volumetric_fog_enabled": true, "volumetric_fog_temporal_reprojection_enabled": false}],
	"sky_affect": ["fog", 8.0, {"volumetric_fog_sky_affect": 0.3}],
	"with_depth_fog": ["fog", 8.0, {"fog_enabled": true, "fog_density": 0.02, "fog_light_color": Color(0.6, 0.1, 0.1)}],
	# No light at all, for the shadow checks.
	"dark": ["fog", 0.0, {"nodes": []}],
	# One thing at a time.
	"sun": ["fog", 8.0, {"nodes": ["Sun"]}],
	"sun_shadowed": ["sun", 8.0, {"nodes": ["SunShadowed"]}],
	# The same as "fog", which draws the omni light already: only the base of the shadowed one.
	"omni": ["fog", 0.0, {"nodes": ["Omni"]}],
	"omni_shadowed": ["omni", 8.0, {"nodes": ["OmniShadowed"]}],
	"spot": ["fog", 8.0, {"nodes": ["Spot"]}],
	"spot_shadowed": ["spot", 8.0, {"nodes": ["SpotShadowed"]}],
	# FogVolumes, in a scene with no global fog but the enabled effect.
	"volume_base": ["off", 0.0, {"volumetric_fog_enabled": true, "volumetric_fog_density": 0.0, "nodes": ["Omni"]}],
	"box": ["volume_base", 8.0, {"nodes": ["Omni", "Box"]}],
	"ellipsoid": ["volume_base", 8.0, {"nodes": ["Omni", "Ellipsoid"]}],
	"cone": ["volume_base", 8.0, {"nodes": ["Omni", "Cone"]}],
	"cylinder": ["volume_base", 8.0, {"nodes": ["Omni", "Cylinder"]}],
	"world": ["volume_base", 8.0, {"nodes": ["Omni", "World"]}],
	"material": ["volume_base", 8.0, {"nodes": ["Omni", "Material"]}],
	"shader": ["volume_base", 8.0, {"nodes": ["Omni", "Shader"]}],
	# Area lights, facing down and across the view.
	"area": ["fog", 8.0, {"nodes": ["Area"]}],
	"area_side": ["fog", 8.0, {"nodes": ["AreaSide"]}],
	"area_anisotropy": ["area", 8.0, {"volumetric_fog_anisotropy": 0.8}],
	# Projector textures. Neither Forward+ nor the Compatibility renderer puts them into the fog. Without temporal
	# reprojection, so that nothing is left in these dark pictures of the variants drawn before.
	"spot_still": ["spot", 0.0, {"volumetric_fog_temporal_reprojection_enabled": false}],
	"spot_projector": ["spot_still", 0.0, {"nodes": ["SpotProjector"]}],
	"omni_still": ["omni", 0.0, {"volumetric_fog_temporal_reprojection_enabled": false}],
	"omni_projector": ["omni_still", 0.0, {"nodes": ["OmniProjector"]}],
	# Lights of every kind at once.
	"many": ["fog", 8.0, {"nodes": ["Sun", "Omni", "Spot", "Area", "AreaSide"]}],
	# Two shadowed lights of different kinds together, against the same two without shadows.
	"pair": ["fog", 8.0, {"nodes": ["Omni", "Spot"]}],
	"pair_shadowed": ["pair", 8.0, {"nodes": ["OmniShadowed", "SpotShadowed"]}],
	# An off-centre camera, checked against a wider centred one whose picture holds its own.
	# One lamp is out to the side, where only they see it.
	"wide": ["fog", 0.0, {"nodes": ["Omni", "Spot", "Area", "SideLamp"], "wide": true}],
	"off_centre": ["fog", 0.0, {"nodes": ["Omni", "Spot", "Area", "SideLamp"], "off_centre": true}],
	# The same with fog volumes, one of them out to the side.
	"wide_volumes": ["fog", 0.0, {"nodes": ["Omni", "SideLamp", "Box", "SideVolume"], "wide": true}],
	"off_centre_volumes": ["fog", 0.0, {"nodes": ["Omni", "SideLamp", "Box", "SideVolume"], "off_centre": true}],
}

# The off-centre camera's view is moved by these shares of its picture, right and up: left and down here, where the lamps
# are. The wide one is this much larger, and so is its grid, so that both have cells of the same size.
const OFF_CENTRE := Vector2(-0.35, -0.2)
const GRID := 64
const WIDE := 1.75

var _viewport: SubViewport
var _world_environment: WorldEnvironment
var _camera: Camera3D
var _nodes := {}
var _images := {}
var _failures := 0


func _ready() -> void:
	_build()
	var args := OS.get_cmdline_user_args()
	var out: String = args[0] if not args.is_empty() else "user://"
	for variant in VARIANTS:
		var settings := _settings(variant)
		for name in _nodes:
			_nodes[name].visible = name in settings.get("nodes", ["Omni"])
		_world_environment.environment = _environment(settings)
		_aim(settings.get("off_centre", false), settings.get("wide", false))
		RenderingServer.environment_set_volumetric_fog_volume_size(int(GRID * (WIDE if settings.get("wide", false) else 1.0)), GRID)
		for i in FRAMES:
			await RenderingServer.frame_post_draw
		var image := _viewport.get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(variant + ".png"))
		_images[variant] = image
	if args.size() > 1:
		_check(args[1])
		print("gl_volumetric_fog: %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	get_tree().quit(1 if _failures > 0 else 0)


func _settings(p_variant: String) -> Dictionary:
	var base: String = VARIANTS[p_variant][0]
	var settings := _settings(base) if base != "" else {}
	settings.merge(VARIANTS[p_variant][2], true)
	return settings


func _environment(p_settings: Dictionary) -> Environment:
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.25, 0.3, 0.4)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.3, 0.3, 0.5)
	environment.volumetric_fog_density = 0.04
	environment.volumetric_fog_ambient_inject = 0.0
	environment.ambient_light_sky_contribution = 0.0
	for property in p_settings:
		if property not in ["nodes", "off_centre", "wide"]:
			environment.set(property, p_settings[property])
	return environment


# The usual camera, one whose frustum is moved right and up (as an XR eye's is), or one wide enough to hold both.
func _aim(p_off_centre: bool, p_wide: bool) -> void:
	var height := 2.0 * _camera.near * tan(deg_to_rad(35.0))
	if p_off_centre:
		var width := height * SIZE.x / SIZE.y
		_camera.set_frustum(height, Vector2(width, height) * OFF_CENTRE, _camera.near, _camera.far)
	elif p_wide:
		_camera.set_frustum(height * WIDE, Vector2.ZERO, _camera.near, _camera.far)
	else:
		_camera.set_perspective(70.0, _camera.near, _camera.far)


func _box(p_size: Vector3, p_at: Vector3, p_color: Color) -> void:
	var box := MeshInstance3D.new()
	box.mesh = BoxMesh.new()
	box.mesh.size = p_size
	box.position = p_at
	var material := StandardMaterial3D.new()
	material.albedo_color = p_color
	box.material_override = material
	_viewport.add_child(box)


func _add(p_name: String, p_node: Node3D, p_at: Vector3) -> Node3D:
	p_node.position = p_at
	_viewport.add_child(p_node)
	_nodes[p_name] = p_node
	return p_node


func _volume(p_name: String, p_shape: RenderingServer.FogVolumeShape, p_material: Material) -> void:
	var volume := FogVolume.new()
	volume.shape = p_shape
	volume.size = Vector3(5, 4, 5)
	volume.material = p_material
	_add(p_name, volume, Vector3(-1.0, 2.0, -9.0))


func _fog_material(p_density: float, p_albedo: Color) -> FogMaterial:
	var material := FogMaterial.new()
	material.density = p_density
	material.albedo = p_albedo
	return material


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	_viewport.positional_shadow_atlas_size = 2048
	add_child(_viewport)
	_world_environment = WorldEnvironment.new()
	_viewport.add_child(_world_environment)
	_camera = Camera3D.new()
	_camera.position = Vector3(0, 2.5, 2)
	_camera.fov = 70
	_viewport.add_child(_camera)
	_camera.make_current()

	# A floor, a back wall with sky above it, and pillars to shade the lights.
	_box(Vector3(40, 0.2, 40), Vector3(0, -0.1, -14), Color(0.08, 0.08, 0.08))
	_box(Vector3(40, 7, 0.2), Vector3(0, 3.5, -26), Color(0.15, 0.1, 0.08))
	for x in [-4.0, 0.0, 4.0]:
		_box(Vector3(1.0, 4.0, 1.0), Vector3(x, 2.0, -12), Color(0.05, 0.05, 0.05))

	# Occluders for the shadowed lights: a roof for the sun, a slab by the omni light and a board in the spot's cone.
	_box(Vector3(20, 0.3, 36), Vector3(5, 12, -26), Color(0.05, 0.05, 0.05))
	_box(Vector3(0.2, 7, 8), Vector3(-4.4, 3, -14.5), Color(0.05, 0.05, 0.05))
	_box(Vector3(1.4, 1.4, 0.2), Vector3(2.55, 4.3, -6.8), Color(0.05, 0.05, 0.05))

	for shadowed in [false, true]:
		var suffix := "Shadowed" if shadowed else ""
		var sun := DirectionalLight3D.new()
		sun.rotation = Vector3(-0.5, 2.3, 0)
		sun.light_color = Color(1.0, 0.85, 0.6)
		sun.light_energy = 0.6
		sun.shadow_enabled = shadowed
		_add("Sun" + suffix, sun, Vector3.ZERO)
		var omni := OmniLight3D.new()
		omni.light_color = Color(1.0, 0.2, 0.1)
		omni.light_energy = 10.0
		omni.omni_range = 10.0
		omni.shadow_enabled = shadowed
		_add("Omni" + suffix, omni, Vector3(-5.0, 3.0, -14.5))
		var spot := SpotLight3D.new()
		spot.light_color = Color(0.2, 0.4, 1.0)
		spot.light_energy = 60.0
		spot.spot_range = 18.0
		spot.spot_angle = 30.0
		spot.rotation = Vector3(-0.35, 0.25, 0)
		spot.shadow_enabled = shadowed
		_add("Spot" + suffix, spot, Vector3(3.0, 5.0, -5.0))

	var area := AreaLight3D.new()
	area.light_color = Color(0.3, 1.0, 0.4)
	area.light_energy = 12.0
	area.area_range = 12.0
	area.area_size = Vector2(4.0, 2.0)
	area.rotation = Vector3(-PI / 2, 0, 0)
	_add("Area", area, Vector3(-1.0, 6.0, -10.0))
	var side := area.duplicate() as AreaLight3D
	side.light_color = Color(1.0, 0.3, 0.8)
	side.area_size = Vector2(3.0, 3.0)
	side.rotation = Vector3(0, -PI / 2, 0)
	_add("AreaSide", side, Vector3(-6.0, 3.0, -9.0))

	var lamp := OmniLight3D.new()
	lamp.light_color = Color(1.0, 0.8, 0.3)
	lamp.light_energy = 16.0
	lamp.omni_range = 5.0
	_add("SideLamp", lamp, Vector3(-13.0, 1.5, -6.0))

	# Stripes, so that a projected pattern would show.
	var stripes := Image.create_empty(64, 64, false, Image.FORMAT_RGB8)
	for x in 64:
		stripes.fill_rect(Rect2i(x, 0, 1, 64), Color(1, 0, 0) if (x / 8) % 2 == 0 else Color(0, 1, 0))
	var projector := ImageTexture.create_from_image(stripes)
	for kind in ["Spot", "Omni"]:
		var projected := _nodes[kind].duplicate() as Light3D
		projected.light_projector = projector
		_add(kind + "Projector", projected, _nodes[kind].position)

	_volume("Box", RenderingServer.FOG_VOLUME_SHAPE_BOX, _fog_material(0.5, Color(0.9, 0.9, 0.9)))
	_volume("Ellipsoid", RenderingServer.FOG_VOLUME_SHAPE_ELLIPSOID, _fog_material(0.5, Color(0.9, 0.9, 0.9)))
	_volume("Cone", RenderingServer.FOG_VOLUME_SHAPE_CONE, _fog_material(0.5, Color(0.9, 0.9, 0.9)))
	_volume("Cylinder", RenderingServer.FOG_VOLUME_SHAPE_CYLINDER, _fog_material(0.5, Color(0.9, 0.9, 0.9)))
	_volume("World", RenderingServer.FOG_VOLUME_SHAPE_WORLD, _fog_material(0.06, Color(0.9, 0.9, 0.9)))
	# Outside what the centred camera sees.
	_volume("SideVolume", RenderingServer.FOG_VOLUME_SHAPE_BOX, _fog_material(0.5, Color(0.9, 0.5, 0.2)))
	_nodes["SideVolume"].position = Vector3(-12.5, 1.5, -6.0)
	var material := _fog_material(0.8, Color(0.3, 0.8, 0.4))
	material.height_falloff = 1.0
	# Bright enough for Forward+, which packs a cell's emission into 8 and 9 bits.
	material.emission = Color(0.3, 0.0, 0.5)
	_volume("Material", RenderingServer.FOG_VOLUME_SHAPE_BOX, material)
	var shader := Shader.new()
	shader.code = """shader_type fog;
uniform vec3 tint : source_color = vec3(0.9, 0.6, 0.2);
void fog() {
	DENSITY = step(0.5, fract(WORLD_POSITION.x * 0.5)) * (1.0 - UVW.y);
	ALBEDO = tint;
	EMISSION = vec3(0.0, 0.02, 0.0);
}"""
	var shader_material := ShaderMaterial.new()
	shader_material.shader = shader
	_volume("Shader", RenderingServer.FOG_VOLUME_SHAPE_BOX, shader_material)


func _mean(p_image: Image, p_at: Vector2i) -> Vector3:
	var sum := Vector3.ZERO
	for y in range(-PATCH, PATCH):
		for x in range(-PATCH, PATCH):
			var color := p_image.get_pixelv(p_at + Vector2i(x, y))
			sum += Vector3(color.r, color.g, color.b)
	return sum * (255.0 / (4 * PATCH * PATCH))


func _largest(p_vector: Vector3) -> float:
	return maxf(absf(p_vector.x), maxf(absf(p_vector.y), absf(p_vector.z)))


func _expect(p_ok: bool, p_what: String, p_value: float) -> void:
	print("%s %s (%.1f)" % ["ok  " if p_ok else "FAIL", p_what, p_value])
	if not p_ok:
		_failures += 1


func _check(p_reference: String) -> void:
	var references := {}
	for variant in VARIANTS:
		references[variant] = Image.load_from_file(p_reference.path_join(variant + ".png"))
	for variant in SHADED:
		var at: Vector2i = SHADED[variant][0]
		var base: String = VARIANTS[variant][0]
		# What the light adds to the fog, over the fog without it.
		var lit := _largest(_mean(_images[base], at) - _mean(_images["dark"], at))
		var left := _largest(_mean(_images[variant], at) - _mean(_images["dark"], at))
		_expect(lit > 8.0, "%s: the unshadowed light reaches %s" % [variant, at], lit)
		_expect(left <= lit * SHADED[variant][1], "%s: the shadow takes it away" % variant, left)
	_check_area()
	_check_projectors(references)
	_check_pair()
	_check_off_centre(references)
	for variant in VARIANTS:
		var base: String = VARIANTS[variant][0]
		var tolerance: float = VARIANTS[variant][1]
		if tolerance == 0.0:
			continue
		var worst := 0.0
		var worst_patch := Vector2i()
		var total := 0.0
		var changed := 0.0
		var patches := 0
		for y in range(45, SIZE.y, 90):
			for x in range(60, SIZE.x, 120):
				var at := Vector2i(x, y)
				var ours := _mean(_images[variant], at) - _mean(_images[base], at)
				var theirs := _mean(references[variant], at) - _mean(references[base], at)
				changed = maxf(changed, _largest(theirs))
				total += _largest(ours - theirs)
				patches += 1
				if _largest(ours - theirs) > worst:
					worst = _largest(ours - theirs)
					worst_patch = at
		_expect(changed > tolerance, "%s: Forward+ changes from %s" % [variant, base], changed)
		# A grid cell covers many pixels, and where a shadow's or a volume's edge crosses a patch the two renderers may
		# round it differently: the worst patch gets twice the room of the mean.
		_expect(worst <= tolerance * 2.0, "%s: changes from %s as in Forward+, worst at %s" % [variant, base, worst_patch], worst)
		_expect(total / patches <= tolerance * 0.5, "%s: and on average" % variant, total / patches)


# How far a variant moves from another, over the same grid of patches as the comparison with Forward+.
func _change(p_images: Dictionary, p_variant: String, p_from: String) -> float:
	var largest := 0.0
	for y in range(45, SIZE.y, 90):
		for x in range(60, SIZE.x, 120):
			largest = maxf(largest, _largest(_mean(p_images[p_variant], Vector2i(x, y)) - _mean(p_images[p_from], Vector2i(x, y))))
	return largest


# An area light must light the fog itself, not only the surfaces: take what it adds to the picture with no fog away.
func _check_area() -> void:
	# The sky, in front of the light's side: only fog can light it.
	var sky := Vector2i(330, 45)
	for variant in ["area", "area_side"]:
		var lit := _largest(_mean(_images[variant], sky) - _mean(_images["dark"], sky))
		_expect(lit > 4.0, "%s: the light reaches the fog against the sky at %s" % [variant, sky], lit)


# Forward+ has no projectors in its fog, so the sky (fog alone) is the same with and without one in both renderers.
func _check_projectors(p_references: Dictionary) -> void:
	for kind in ["spot", "omni"]:
		var variant: String = kind + "_projector"
		var without: String = kind + "_still"
		for y in [20, 45, 70]:
			for x in range(60, SIZE.x, 120):
				var at := Vector2i(x, y)
				var ours := _largest(_mean(_images[variant], at) - _mean(_images[without], at))
				var theirs := _largest(_mean(p_references[variant], at) - _mean(p_references[without], at))
				if ours > 1.5 or theirs > 1.5:
					_expect(false, "%s: the fog at %s is as without it (Forward+ %.1f)" % [variant, at, theirs], ours)
		_expect(true, "%s: fog compared with the light without a projector" % variant, 0.0)


func _check_pair() -> void:
	for variant in ["omni_shadowed", "spot_shadowed"]:
		var at: Vector2i = SHADED[variant][0]
		var less := _largest(_mean(_images["pair"], at) - _mean(_images["pair_shadowed"], at))
		var alone := _largest(_mean(_images[VARIANTS[variant][0]], at) - _mean(_images[variant], at))
		_expect(less > alone * 0.5, "pair_shadowed: the shadow of %s is still there" % variant, less)


# The wide camera's picture holds the off-centre one's, smaller. The fog, the lamps in it and the sky behind must agree,
# to the edges of the off-centre picture, which lie outside what a centred camera sees.
func _check_off_centre(p_references: Dictionary) -> void:
	for variant in ["off_centre", "off_centre_volumes"]:
		_check_against_wide(p_references, variant, variant.replace("off_centre", "wide"))


func _check_against_wide(p_references: Dictionary, p_variant: String, p_wide: String) -> void:
	var middle := Vector2(SIZE) / 2.0
	var shift := Vector2(SIZE) * Vector2(OFF_CENTRE.x, -OFF_CENTRE.y)
	for renderer in [["Compatibility", _images], ["Forward+", p_references]]:
		var images: Dictionary = renderer[1]
		var worst := 0.0
		var worst_patch := Vector2i()
		var total := 0.0
		var patches := 0
		for y in range(45, SIZE.y, 45):
			for x in range(60, SIZE.x, 60):
				var at := Vector2i(x, y)
				var in_wide := Vector2i(middle + (Vector2(at) + shift - middle) / WIDE)
				var difference := _largest(_mean(images[p_variant], at) - _mean(images[p_wide], in_wide))
				total += difference
				patches += 1
				if difference > worst:
					worst = difference
					worst_patch = at
		_expect(worst <= 16.0, "%s: %s matches the centred camera, worst at %s" % [p_variant, renderer[0], worst_patch], worst)
		_expect(total / patches <= 3.0, "%s: %s, and on average" % [p_variant, renderer[0]], total / patches)
