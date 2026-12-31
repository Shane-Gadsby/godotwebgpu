extends SceneTree

# metahuman/hair/scalp_ribbons: ribbons_check.gd <1 (Far Step Only) | 2 (None)>, on the strand pass scene run.sh
# imports again with that value. Which scalp meshes there are, what the strand pass took from the material that
# is not made, and that the stand-in comes and goes with rendering/hair/strand_quality. Prints PASS/FAIL and DONE.

var failures := 0

func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		failures += 1

func _initialize() -> void:
	run.call_deferred()

func frames() -> void:
	for i in 4:
		await process_frame

func run() -> void:
	var none := OS.get_cmdline_user_args()[0] == "2"
	var character: Node3D = (load("res://MH/head.dna") as PackedScene).instantiate()
	root.add_child(character)
	var hair: MetaHumanStrandHair
	for node in character.find_children("*_strand_pass", "MetaHumanStrandHair", true, false):
		if not node.face_hair:
			hair = node
	check(hair != null, "the scalp has a strand pass node")
	if hair == null:
		print("DONE failures=%d" % failures)
		quit()
		return
	var stem := String(hair.name).trim_suffix("_strand_pass")
	var names: Array = []
	var stand_ins: Array[GeometryInstance3D] = []
	for path in hair.fallback_meshes:
		var mesh := hair.get_node_or_null(path) as GeometryInstance3D
		if mesh:
			stand_ins.append(mesh)
			names.append(String(mesh.name).trim_prefix(stem + "_"))
	names.sort()
	var expected: Array = ["shell"] if none else ["shadow", "shell", "strands_far"]
	check(names == expected and stand_ins.size() == hair.fallback_meshes.size(), "the scalp meshes are %s (%s)" % [expected, names])
	var ribbons := character.find_children(stem + "_strands*", "MeshInstance3D", true, false).map(func(n): return String(n.name))
	check(ribbons == ([] if none else [stem + "_strands_far"]), "and no other ribbon is shipped (%s)" % [ribbons])
	# The near step's values, not the far step's four times wider ones.
	var data := hair.strand_data
	check(is_equal_approx(data.width_scale, 1.0) and is_equal_approx(data.root_darkening, 0.5), "the strands are as wide and dark at the root as with every step (width_scale %.2f, root_darkening %.2f)" % [data.width_scale, data.root_darkening])

	var camera := Camera3D.new()
	root.add_child(camera)
	var center: Vector3 = hair.get_strand_transform() * data.get_aabb().get_center()
	camera.look_at_from_position(center + Vector3(0, 0, 0.9), center)
	camera.make_current()
	var casts := stand_ins.map(func(n): return n.cast_shadow)
	await frames()
	check(hair.is_strand_pass_active(), "the strand pass is active")
	var shadows_only := stand_ins.all(func(n): return not n.visible or n.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY)
	var casting := stand_ins.any(func(n): return n.visible and n.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY)
	check(shadows_only and casting, "while it draws, the stand-ins are hidden or cast shadows only, and one does")
	ProjectSettings.set_setting("rendering/hair/strand_quality", 0)
	await frames()
	var restored := range(stand_ins.size()).all(func(i): return stand_ins[i].visible and stand_ins[i].cast_shadow == casts[i])
	check(not hair.is_strand_pass_active() and restored, "on the Ribbons tier they are drawn again")
	var shell: GeometryInstance3D = character.find_child(stem + "_shell", true, false)
	var from := shell.visibility_range_begin
	check((from == 0.0 and shell.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_ON) if none else from > 0.0,
			"the shell is drawn from %.2f m and casts %d" % [from, shell.cast_shadow])
	if not none:
		var far: GeometryInstance3D = character.find_child(stem + "_strands_far", true, false)
		check(far.visibility_range_begin == 0.0 and far.visibility_range_end > from, "the far step stands in from the camera to the shell (%.2f to %.2f m)" % [far.visibility_range_begin, far.visibility_range_end])
	print("DONE failures=%d" % failures)
	quit()
