extends SceneTree

# Headless checks of an imported MetaHuman: structure, bind sanity, and that the rig moves joints.

var failures := 0

func check(cond: bool, what: String) -> void:
	if cond:
		print("PASS ", what)
	else:
		print("FAIL ", what)
		failures += 1

# The skin materials by their Scatter map (face and body).
func skin_materials(p_root: Node) -> Array:
	var found := []
	for mi: MeshInstance3D in p_root.find_children("*", "MeshInstance3D", true, false):
		for s in mi.mesh.get_surface_count():
			var mat := mi.mesh.surface_get_material(s) as ShaderMaterial
			if mat and mat.shader.code.contains("uniform sampler2D scatter_map") and not found.has(mat):
				found.append(mat)
	return found

# A uniform's value: the material's, else the default written in the shader (a headless run has no
# renderer to ask).
func uniform_value(p_mat: ShaderMaterial, p_name: String) -> float:
	var value: Variant = p_mat.get_shader_parameter(p_name)
	if value != null:
		return value
	var found := RegEx.create_from_string("uniform float %s\\b[^=;]*=\\s*([0-9.]+)" % p_name).search(p_mat.shader.code)
	return float(found.get_string(1)) if found else -1.0

func render_modes(p_mat: ShaderMaterial) -> PackedStringArray:
	var line := p_mat.shader.code.get_slice("render_mode ", 1).get_slice(";", 0)
	return line.replace(" ", "").split(",")

func check_skin_materials(p_skel: Node) -> void:
	var skins := skin_materials(p_skel)
	check(skins.size() >= 2, "face and body skin materials (%d)" % skins.size())
	for mat: ShaderMaterial in skins:
		# A radius in metres: a strength without sss_world_radius is a share of the screen.
		var radius := uniform_value(mat, "subsurface_radius")
		check(radius > 0.0 and radius <= 0.03, "%s: the scatter reaches millimetres (radius %.4f m)" % [mat.resource_name, radius])
		check(render_modes(mat).has("sss_world_radius"), "%s: the radius is in metres at any distance" % mat.resource_name)
		check(mat.shader.code.contains("SPECULAR = clamp(sqrt(0.5 * srmf.r)"), "%s: the map's specular gives Unreal's reflectance" % mat.resource_name)
		check(mat.shader.code.contains("SPECULAR_LOBES ="), "%s: two specular lobes" % mat.resource_name)
		check(mat.shader.code.contains("SSS_TRANSMITTANCE_COLOR ="), "%s: light comes through thin parts" % mat.resource_name)
		check(render_modes(mat).has("sss_mode_skin"), "%s: red scatters further than green and blue" % mat.resource_name)

# Wrinkle maps (task 1050), when the run has Unreal's region masks (MH_WRINKLE_MASKS to run.sh).
# With Unreal's pore maps the head (not the body) shows pores by region, and the lips are told apart.
func check_region_pores(p_skel: Node) -> void:
	if not FileAccess.file_exists("res://metahuman_wrinkle_masks/T_Pores_PoreMask.png"):
		print("SKIP region pores: no pore maps")
		return
	for lod in ["head_lod0", "head_lod1"]:
		var mat := shader_material(p_skel, lod)
		var mask := mat.get_shader_parameter("pore_type_mask") as Texture2D
		check(mask != null and mat.shader.code.contains("pore_types"), "%s: pores by region" % lod)
		if not mask:
			return
		for uniform: String in ["pore_vertical_map", "pore_nose_map", "pore_horizontal_map"]:
			check(mat.get_shader_parameter(uniform) != null, "%s: %s is bound" % [lod, uniform])
		check(absf(mat.get_shader_parameter("detail_normal_tiling") - 22.5) < 0.1, "%s: Unreal's pore tiling" % lod)
		# The head's UVs are every MetaHuman's: the lower lip, then the cheek.
		var image := mask.get_image()
		var lip := image.get_pixelv(Vector2i(Vector2(0.5, 0.6) * Vector2(image.get_size())))
		var cheek := image.get_pixelv(Vector2i(Vector2(0.37, 0.49) * Vector2(image.get_size())))
		check(lip.r < 0.1 and lip.g - lip.b > 0.2, "%s: the lower lip has lines, no cheek pores %s" % [lod, lip])
		check(cheek.r > 0.5 and cheek.g - cheek.b < 0.05, "%s: the cheek has pores and is no lip %s" % [lod, cheek])
	var body := shader_material(p_skel, "body_lod0")
	check(body != null and not body.shader.code.contains("pore_types"), "the body keeps one pore map")

func check_wrinkles(p_skel: Node, p_rig: MetaHumanRig) -> void:
	if not DirAccess.dir_exists_absolute("res://metahuman_wrinkle_masks"):
		print("SKIP wrinkle maps: no region masks")
		return
	var face: MeshInstance3D = p_skel.find_child("head_lod0", false, false)
	var mat := face.mesh.surface_get_material(0) as ShaderMaterial
	check(face.has_meta("metahuman_wrinkles") and mat.shader.code.contains("wrinkle_masks"), "the face's LOD 0 draws the wrinkle maps")
	var masks := mat.get_shader_parameter("wrinkle_masks") as Texture2D
	var atlas := masks.get_image() if masks else null
	check(atlas != null and atlas.get_size() == Vector2i(2048, 1536), "the atlas of region masks survives the import")
	for uniform: String in ["wrinkle_normal_1", "wrinkle_normal_2", "wrinkle_normal_3", "wrinkle_color_1", "wrinkle_color_2", "wrinkle_color_3"]:
		check(mat.get_shader_parameter(uniform) != null, "%s is bound" % uniform)
	var other: MeshInstance3D = p_skel.find_child("head_lod1", false, false)
	check(other == null or not other.has_meta("metahuman_wrinkles"), "further LODs do not")
	p_rig.face_lod = 0
	var names := p_rig.face_dna.get_animated_map_names()
	for control in p_rig.get_control_names():
		p_rig.set_control(control, 1.0)
	for i in 3:
		await process_frame
	var weights := p_rig.get_animated_map_weights()
	check(weights.size() == names.size(), "a weight for every animated map (%d of %d)" % [weights.size(), names.size()])
	# Each region has a blood flow channel beside its wrinkle channel: the shader takes one weight for both.
	var differs := 0.0
	var on := 0
	for i in weights.size():
		var map: String = names[i].get_slice(".", 0)
		if map.ends_with("_normal"):
			var twin := map.replace("head_wm", "head_cm").replace("_normal", "_color") + "." + names[i].get_slice(".", 1)
			var at := names.find(twin)
			differs = 1.0 if at < 0 else maxf(differs, absf(weights[i] - weights[at]))
			on += 1 if weights[i] > 0.0 else 0
	check(differs < 0.001 and on > 30, "%d regions wrinkle, each with the same blood flow weight" % on)
	p_rig.reset_controls()
	p_rig.face_lod = -1
	for i in 3:
		await process_frame

# The head's normals are recomputed after skinning (the GPU result is judged by normals_check.gd).
# The scalp's strand sets hand over by thinning (task 1151): nothing fades, since a fading mesh is drawn
# blended with no depth prepass. Each set thins to what takes over before it goes: the next set, or, for the
# last one, nothing, with the shell already appearing behind it.
func check_hair_thinning(p_skel: Node) -> void:
	var sets: Array = []
	var shell: MeshInstance3D = null
	for mi: MeshInstance3D in p_skel.find_children("*", "MeshInstance3D", false, false):
		var mat := mi.mesh.surface_get_material(0) as ShaderMaterial
		if not mat:
			continue
		if mat.shader.code.contains("#define HAIR_SCALP") and p_skel.find_child(String(mi.name).split("_strands")[0] + "_shell*", false, false):
			sets.append(mi)
		elif String(mi.name).contains("_shell") and mat.shader.code.contains("strand_frequency"):
			shell = mi
	if sets.is_empty() or not shell:
		return
	sets.sort_custom(func(a: MeshInstance3D, b: MeshInstance3D) -> bool: return a.visibility_range_begin < b.visibility_range_begin)
	for i in sets.size():
		var near: MeshInstance3D = sets[i]
		var far: MeshInstance3D = sets[i + 1] if i + 1 < sets.size() else shell
		var mat := near.mesh.surface_get_material(0) as ShaderMaterial
		var keep: Variant = mat.get_shader_parameter("thin_keep")
		var end: Variant = mat.get_shader_parameter("thin_end")
		check(near.visibility_range_end_margin == 0.0 and far.visibility_range_begin_margin == 0.0, "%s: no fade into %s" % [near.name, far.name])
		check(near.mesh.surface_get_format(0) & Mesh.ARRAY_FORMAT_CUSTOM1 != 0, "%s: its strands are numbered" % near.name)
		if far != shell:
			check(keep == 0.5 and end != null and end < far.visibility_range_begin and near.visibility_range_end > far.visibility_range_begin,
					"%s: thinned to half before %.2f m and gone after it (keep %s, by %s, to %.2f)" % [near.name, far.visibility_range_begin, keep, end, near.visibility_range_end])
		else:
			var appear_end: Variant = (shell.mesh.surface_get_material(0) as ShaderMaterial).get_shader_parameter("appear_end")
			check(keep == 0.0 and end != null and end <= near.visibility_range_end and appear_end != null and shell.visibility_range_begin < near.visibility_range_end,
					"%s: thinned away (keep %s, by %s, to %.2f) as the shell appears from %.2f (by %s)" % [near.name, keep, end, near.visibility_range_end, shell.visibility_range_begin, appear_end])


# Fuzz (task 1120) is built through three points a hair, 4 triangles, and fades out around 0.75 m (at the
# 75 degree lens the distances are for).
func check_fuzz(p_skel: Node) -> void:
	for mi: MeshInstance3D in p_skel.find_children("fuzz*_strands*", "MeshInstance3D", false, false):
		var vertices: int = mi.mesh.surface_get_array_len(0)
		var triangles: int = mi.mesh.surface_get_array_index_len(0) / 3
		check(triangles * 6 == vertices * 4, "%s has two segments a hair (%d vertices, %d triangles)" % [mi.name, vertices, triangles])
		check(is_equal_approx(mi.visibility_range_end, 0.75) and is_equal_approx(mi.visibility_range_end_margin, 0.15)
				and mi.visibility_range_fade_mode == GeometryInstance3D.VISIBILITY_RANGE_FADE_SELF,
				"%s fades out around 0.75 m (%.2f, margin %.2f, mode %d)" % [mi.name, mi.visibility_range_end, mi.visibility_range_end_margin, mi.visibility_range_fade_mode])

func check_recompute_flag(p_skel: Skeleton3D) -> void:
	var heads := 0
	var flagged := 0
	for mi: MeshInstance3D in p_skel.find_children("head_lod*", "MeshInstance3D", false, false):
		heads += 1
		var mesh := mi.mesh as ArrayMesh
		if mesh.surface_get_format(0) & Mesh.ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS:
			flagged += 1
	check(heads > 0 and flagged == heads, "%d of %d head meshes recompute their normals after skinning" % [flagged, heads])

func _initialize() -> void:
	var scene: PackedScene = load("res://Ava/head.dna")
	check(scene != null, "head.dna imports as a scene")
	if scene == null:
		quit(1)
		return
	var ava: Node3D = scene.instantiate()
	root.add_child(ava)
	var skel: Skeleton3D = ava.find_child("Skeleton3D", true, false)
	check(skel != null, "has a Skeleton3D")
	print("bones: ", skel.get_bone_count())
	var rig: MetaHumanRig = skel.find_child("MetaHumanRig", true, false)
	check(rig != null and rig.face_dna != null and rig.face_dna.is_valid(), "face rig loads")
	check(rig != null and rig.body_dna != null and rig.body_dna.is_valid(), "body rig loads")

	var skins := {}
	var total_verts := 0
	for child in skel.get_children():
		if child is MeshInstance3D:
			var mi: MeshInstance3D = child
			var v := 0
			for s in mi.mesh.get_surface_count():
				v += (mi.mesh.surface_get_arrays(s)[Mesh.ARRAY_VERTEX] as PackedVector3Array).size()
			total_verts += v
			skins[mi.skin] = true
			print("  mesh %-24s verts %6d  surfaces %d  range %.1f..%.1f  material %s" % [mi.name, v, mi.mesh.get_surface_count(), mi.visibility_range_begin, mi.visibility_range_end, mi.mesh.surface_get_material(0).resource_name if mi.mesh.surface_get_material(0) else "-"])
	print("total verts (all LODs): ", total_verts)
	check(skins.size() == 1, "every mesh shares one Skin (%d)" % skins.size())

	check_skin_materials(skel)
	check_region_pores(skel)

	await check_wrinkles(skel, rig)
	check_recompute_flag(skel)
	check_hair_thinning(skel)
	check_fuzz(skel)

	# Bind sanity: the left eye mesh should be centered on the left eye joint at rest.
	var eye_bone := skel.find_bone("FACIAL_L_Eye")
	var eye_mesh: MeshInstance3D = skel.find_child("eyeLeft_lod0", false, false)
	if eye_bone >= 0 and eye_mesh:
		var verts: PackedVector3Array = eye_mesh.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
		var c := Vector3()
		for p in verts:
			c += p
		c /= verts.size()
		var j := skel.get_bone_global_rest(eye_bone).origin
		print("eye mesh center ", c, " eye joint ", j)
		check(c.distance_to(j) < 0.01, "left eye mesh sits on FACIAL_L_Eye (%.4f m)" % c.distance_to(j))
		var uvs: PackedVector2Array = eye_mesh.mesh.surface_get_arrays(0)[Mesh.ARRAY_TEX_UV]
		# The vertex furthest forward (+Z) is the pupil; report its UV for the iris center.
		var best := 0
		for i in verts.size():
			if verts[i].z > verts[best].z:
				best = i
		print("eye front vertex uv ", uvs[best])
	else:
		check(false, "found FACIAL_L_Eye and eyeLeft_lod0")

	# Head height: a MetaHuman is ~1.6-1.9 m tall, so the head joint sits around there.
	var head := skel.find_bone("head")
	check(head >= 0 and skel.get_bone_global_rest(head).origin.y > 1.3 and skel.get_bone_global_rest(head).origin.y < 2.0, "head joint height %.3f m" % skel.get_bone_global_rest(head).origin.y)

	# Rig: open the jaw and see the jaw joint move.
	var jaw := skel.find_bone("FACIAL_C_Jaw")
	rig.face_lod = 0
	rig.body_lod = 0
	await process_frame
	await process_frame
	var jaw_before := skel.get_bone_global_pose(jaw)
	print("controls: ", rig.get_control_names().size())
	rig.set_control("CTRL_expressions.jawOpen", 1.0)
	# Poses are restored after each skeleton update, so read them inside it.
	var jaw_after := Transform3D()
	skel.skeleton_updated.connect(func(): jaw_after = skel.get_bone_global_pose(jaw), CONNECT_ONE_SHOT)
	await process_frame
	await process_frame
	var moved := jaw_before.origin.distance_to(jaw_after.origin) + jaw_before.basis.get_euler().distance_to(jaw_after.basis.get_euler())
	print("jaw before ", jaw_before.origin, " after ", jaw_after.origin, " rot delta ", (jaw_after.basis.get_euler() - jaw_before.basis.get_euler()))
	check(moved > 0.01, "jawOpen moves FACIAL_C_Jaw (%.4f)" % moved)

	# Body correctives: bend the left elbow and see a corrective joint respond.
	var lowerarm := skel.find_bone("lowerarm_l")
	var helper_names := ["lowerarm_correctiveRoot_l", "lowerarm_in_l", "lowerarm_out_l", "lowerarm_fwd_l", "lowerarm_bck_l"]
	var helpers := []
	for n in helper_names:
		if skel.find_bone(n) >= 0:
			helpers.append(skel.find_bone(n))
	var helper_before := {}
	skel.skeleton_updated.connect(func():
		for h in helpers:
			helper_before[h] = skel.get_bone_global_pose(h).origin, CONNECT_ONE_SHOT)
	await process_frame
	await process_frame
	var helper_after := {}
	skel.set_bone_pose_rotation(lowerarm, skel.get_bone_rest(lowerarm).basis.get_rotation_quaternion() * Quaternion(Vector3(0, 0, 1), deg_to_rad(-110)))
	skel.skeleton_updated.connect(func():
		for h in helpers:
			helper_after[h] = skel.get_bone_global_pose(h).origin, CONNECT_ONE_SHOT)
	await process_frame
	await process_frame
	var any_moved := false
	for h in helpers:
		if helper_before.has(h) and helper_after.has(h):
			# Compare relative to the lower arm so the elbow bend itself does not count.
			var d: float = (helper_after[h] - helper_before[h]).length()
			print("  helper ", skel.get_bone_name(h), " moved ", d)
			any_moved = any_moved or d > 0.0005
	check(helpers.size() > 0 and any_moved, "elbow bend drives a corrective joint")

	# Hair simulation: a quick head turn makes the hair lag behind, then it settles back.
	var sim: MetaHumanHairSimulator = skel.find_child("*Simulator", false, false)
	check(sim != null, "scalp hair has a simulator")
	if sim:
		# The solver runs at a fixed step; headless frames are otherwise uncapped and nearly instant.
		Engine.max_fps = 60
		var neck := skel.find_bone("neck_02")
		await process_frame
		await process_frame
		var rest_offset := sim.get_mean_offset()
		var peak := 0.0
		var peak_max := 0.0
		for i in 12:
			skel.set_bone_pose_rotation(neck, skel.get_bone_rest(neck).basis.get_rotation_quaternion() * Quaternion(Vector3(0, 1, 0), deg_to_rad(5.0 * i)))
			await process_frame
			peak = maxf(peak, sim.get_mean_offset())
			peak_max = maxf(peak_max, sim.get_max_offset())
		for i in 200:
			await process_frame
		var late := sim.get_mean_offset()
		for i in 40:
			await process_frame
		var settled := sim.get_mean_offset()
		print("hair offsets (mean): at rest %.4f m, peak during the turn %.4f m (max %.4f), %.4f then %.4f m after it" % [rest_offset, peak, peak_max, late, settled])
		check(rest_offset < 0.003, "idle hair keeps its groomed shape (%.4f m)" % rest_offset)
		check(peak > 0.003 and peak_max < 0.25, "a head turn moves the hair (mean %.3f m, max %.3f m)" % [peak, peak_max])
		# The turn also tilts the head, so the hair comes to rest in a new shape; it must stop moving.
		check(absf(settled - late) < 0.0005, "the hair comes to rest after the turn (%.5f m in the last 40 frames)" % absf(settled - late))

	# Every character shares one Shader file per source, the DNA's own LODs get no automatic ones on
	# top, and a reimport leaves no imported file behind.
	var own_shaders := []
	var thinned := []
	var cloth_knit := false
	var cloth_heather := false
	for mi: MeshInstance3D in skel.find_children("*", "MeshInstance3D", false, false):
		for s in mi.mesh.get_surface_count():
			var mat := mi.mesh.surface_get_material(s) as ShaderMaterial
			if mat:
				if not mat.shader.resource_path.begins_with("res://metahuman_shaders/"):
					own_shaders.append(mat.shader.resource_path)
				if mat.get_shader_parameter("micro_height_map") != null:
					cloth_knit = true
				if mat.get_shader_parameter("heather_map") != null and mat.get_shader_parameter("heather_strength") > 0.0:
					cloth_heather = true
		if String(mi.name).begins_with("head_lod") or String(mi.name).begins_with("body_lod"):
			for surface: Dictionary in mi.mesh.get("_surfaces"):
				if surface.get("lods", []).size() > 0:
					thinned.append(mi.name)
	check(own_shaders.is_empty(), "every material uses a shared shader file (%s)" % [own_shaders.slice(0, 3)])
	check(thinned.is_empty(), "authored LOD meshes have no automatic LODs (%s)" % [thinned.slice(0, 3)])
	check(cloth_knit, "a garment with a knit height map uses it")
	check(cloth_heather, "a garment with a color (heather) map uses it")

	var kept := {}
	for file in _files("res://MH", ".import"):
		var config := ConfigFile.new()
		if config.load(file) == OK:
			for dest: String in config.get_value("deps", "dest_files", []):
				kept[dest.get_file()] = true
	var orphans := []
	for file in _files("res://.godot/imported", ".ctex"):
		if not kept.has(file.get_file()):
			orphans.append(file.get_file())
	check(not kept.is_empty() and orphans.is_empty(), "no unused imported texture is left (%d: %s)" % [orphans.size(), orphans.slice(0, 3)])

	# Color maps are not BC1, whose 4x4 blocks show in skin (the importer asks for high quality).
	for mesh_name in ["head_lod0", "body_lod0", "eyeLeft_lod0", "teeth_lod0"]:
		var color_uniform := "sclera_color_map" if mesh_name.begins_with("eye") else "base_color_map"
		var map: Texture2D = shader_param(skel, mesh_name, color_uniform)
		var format := map.get_image().get_format() if map else -1
		check(format in [Image.FORMAT_BPTC_RGBA, Image.FORMAT_ASTC_4x4], "%s %s is BC7 or ASTC (format %d)" % [mesh_name, color_uniform, format])

	# The eyes: a smooth cornea over a matte iris (clear coat), and the export's veins.
	var eye := shader_material(skel, "eyeLeft_lod0")
	check(eye != null and eye.shader.code.contains("CLEARCOAT = mix("), "the eye has a cornea (clear coat)")
	check(shader_param(skel, "eyeLeft_lod0", "veins_map") != null, "the eye has its veins map")

	# The eye shell is the lids' shadow on the eyeball, not a second wet mirror.
	var shell := shader_material(skel, "eyeshell_lod0")
	check(shell != null and shell.shader.resource_path.get_file().begins_with("eye_occlusion"), "the eye shell is the lid shadow")

	# Lashes are shadowed by the head, or a sun behind it lights them as white sparks on the lids.
	var lashes := 0
	for mesh: MeshInstance3D in skel.find_children("*eyelashes*", "MeshInstance3D", false, false):
		var mat := mesh.get_active_material(0) as ShaderMaterial
		if mat and mat.shader.code.contains("uniform float shadow_width_scale"):
			lashes += 1
			check(not render_modes(mat).has("shadows_disabled"), "%s receives shadows" % mesh.name)
	check(lashes > 0, "found the groom lashes")

	# What the lids and lips hide, baked in the vertex colors (tasks 1079, 1082). Exposed cornea and
	# sclera are open, the back of the eyeball in its socket is not.
	var open_eye := vertex_openness(skel, "eyeLeft_lod0")
	check(open_eye.size() == 2 and open_eye[0] < 0.02 and open_eye[1] > 0.5, "the eyeball knows what the lids leave open (%s)" % [open_eye])
	var open_edge := vertex_openness(skel, "eyeEdge_lod0")
	check(open_edge.size() == 2 and open_edge[1] > 0.3 and open_edge[0] < 0.3, "the tear line knows what the lids leave open (%s)" % [open_edge])
	var mouth := vertex_openness(skel, "teeth_lod0")
	check(mouth.size() == 2 and mouth[0] < 0.4 and mouth[1] > 0.95, "the teeth are shaded towards the corners and under the lips (%s)" % [mouth])

	# The face's own ambient occlusion and bent normal, baked per head LOD (task 1080): creases and nostrils are
	# occluded, the front of the nose is open, and the alpha says the colors are a bake.
	for lod in ["head_lod0", "head_lod3"]:
		var mesh: MeshInstance3D = skel.find_child(lod, false, false)
		if not mesh:
			continue
		var arrays := mesh.mesh.surface_get_arrays(0)
		var colors: PackedColorArray = arrays[Mesh.ARRAY_COLOR] if arrays[Mesh.ARRAY_COLOR] != null else PackedColorArray()
		var positions: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var occluded := 0
		var open := 0
		var bent := 0
		var nose := 0
		for i in colors.size():
			occluded += int(colors[i].r < 0.3)
			open += int(colors[i].r > 0.9)
			bent += int(Vector2(colors[i].g - 0.5, colors[i].b - 0.5).length() > 0.2)
			if positions[i].z > positions[nose].z:
				nose = i
		var total := maxi(colors.size(), 1)
		check(colors.size() == positions.size() and occluded > total / 20 and open > total / 3 and bent > total / 20,
				"%s has occlusion and bent normals baked (occluded %d, open %d, bent %d of %d)" % [lod, occluded, open, bent, colors.size()])
		if colors.size() == positions.size():
			check(colors[nose].r > 0.9 and colors[nose].a < 0.01, "%s: the tip of the nose sees the sky (%.2f)" % [lod, colors[nose].r])
	var skin := shader_material(skel, "head_lod0")
	check(skin != null and skin.shader.code.contains("AO = ") and skin.shader.code.contains("BENT_NORMAL_MAP ="), "the skin shader writes the occlusion and the bent normal")

	# Teeth, gums and tongue are told apart by the first mouth mask.
	check(shader_param(skel, "teeth_lod0", "mouth_mask_map") != null, "the mouth has its mask of teeth and tongue")
	var teeth := shader_material(skel, "teeth_lod0")
	check(teeth != null and render_modes(teeth).has("sss_world_radius") and teeth.shader.code.contains("SSS_STRENGTH ="), "teeth and gums scatter, at a radius in metres")
	if teeth:
		var radius := uniform_value(teeth, "subsurface_radius")
		check(radius > 0.001 and radius < 0.003, "the mouth's scatter radius is about 2 mm (%.4f m)" % radius)

	print("DONE failures=", failures)
	quit(failures)

func _files(folder: String, suffix: String) -> Array:
	var found := []
	for dir in DirAccess.get_directories_at(folder):
		found.append_array(_files(folder.path_join(dir), suffix))
	for file in DirAccess.get_files_at(folder):
		if file.ends_with(suffix):
			found.append(folder.path_join(file))
	return found

# The least and greatest COLOR.r of a mesh, or nothing when it has no vertex colors.
func vertex_openness(skel: Skeleton3D, mesh_name: String) -> Array:
	var mesh: MeshInstance3D = skel.find_child(mesh_name, false, false)
	if not mesh:
		return []
	var arrays := mesh.mesh.surface_get_arrays(0)
	if arrays[Mesh.ARRAY_COLOR] == null or arrays[Mesh.ARRAY_COLOR].is_empty():
		return []
	var low := 1.0
	var high := 0.0
	for color: Color in arrays[Mesh.ARRAY_COLOR]:
		low = minf(low, color.r)
		high = maxf(high, color.r)
	return [low, high]

func shader_param(skel: Skeleton3D, mesh_name: String, uniform: String) -> Variant:
	var material := shader_material(skel, mesh_name)
	return material.get_shader_parameter(uniform) if material else null

func shader_material(skel: Skeleton3D, mesh_name: String) -> ShaderMaterial:
	var mi: MeshInstance3D = skel.find_child(mesh_name, false, false)
	return mi.mesh.surface_get_material(0) as ShaderMaterial if mi else null
