@tool
extends EditorPlugin

const N := 5000

func _enter_tree() -> void:
	_run.call_deferred()

func _frames(n: int) -> void:
	for i in n:
		await get_tree().process_frame

func _run() -> void:
	await get_tree().create_timer(3.0).timeout
	EditorInterface.open_scene_from_path("res://main.tscn")
	await get_tree().create_timer(1.5).timeout
	var root := EditorInterface.get_edited_scene_root()
	var mode := OS.get_environment("BENCH_MODE")
	if mode == "shot":
		var shared := BoxMesh.new()
		var a := MeshInstance3D.new(); a.name = "A"; a.mesh = shared
		var b := MeshInstance3D.new(); b.name = "B"; b.mesh = shared
		var c := MeshInstance3D.new(); c.name = "C"; c.mesh = BoxMesh.new()
		for n in [a, b, c]:
			root.add_child(n)
			n.owner = root
		await _frames(5)
		EditorInterface.edit_node(a)
		EditorInterface.get_selection().clear()
		EditorInterface.get_selection().add_node(a)
		await get_tree().create_timer(1.5).timeout
		get_viewport().get_texture().get_image().save_png(OS.get_environment("BENCH_OUT") + "_shared.png")
		EditorInterface.get_selection().clear()
		EditorInterface.get_selection().add_node(c)
		await get_tree().create_timer(1.5).timeout
		get_viewport().get_texture().get_image().save_png(OS.get_environment("BENCH_OUT") + "_unique.png")
		# remove b so a's mesh is no longer shared
		b.get_parent().remove_child(b)
		b.free()
		EditorInterface.get_selection().clear()
		EditorInterface.get_selection().add_node(a)
		await get_tree().create_timer(1.5).timeout
		get_viewport().get_texture().get_image().save_png(OS.get_environment("BENCH_OUT") + "_afterremove.png")
		get_tree().quit()
		return
	if mode == "undo":
		var shared := BoxMesh.new()
		var a := MeshInstance3D.new(); a.name = "A"; a.mesh = shared
		var b := MeshInstance3D.new(); b.name = "B"; b.mesh = shared
		for n in [a, b]:
			root.add_child(n)
			n.owner = root
		await _frames(5)
		var out := OS.get_environment("BENCH_OUT")
		var undo := get_undo_redo()
		EditorInterface.get_selection().clear()
		EditorInterface.get_selection().add_node(a)
		await get_tree().create_timer(1.0).timeout
		get_viewport().get_texture().get_image().save_png(out + "_u0_start.png")
		undo.create_action("rm B")
		undo.add_do_method(root, "remove_child", b)
		undo.add_undo_method(root, "add_child", b)
		undo.add_undo_method(b, "set_owner", root)
		undo.add_undo_reference(b)
		undo.commit_action()
		await get_tree().create_timer(1.0).timeout
		EditorInterface.get_selection().clear()
		EditorInterface.get_selection().add_node(a)
		await get_tree().create_timer(1.0).timeout
		get_viewport().get_texture().get_image().save_png(out + "_u1_removed.png")
		undo.get_history_undo_redo(undo.get_object_history_id(root)).undo()
		await get_tree().create_timer(1.0).timeout
		EditorInterface.get_selection().clear()
		EditorInterface.get_selection().add_node(a)
		await get_tree().create_timer(1.0).timeout
		get_viewport().get_texture().get_image().save_png(out + "_u2_undone.png")
		get_tree().quit()
		return
	# perf
	var shared := StandardMaterial3D.new()
	var res := []
	for rep in 3:
		var holder := Node3D.new()
		holder.name = "H%d" % rep
		root.add_child(holder)
		holder.owner = root
		await _frames(3)
		var t0 := Time.get_ticks_usec()
		for i in N:
			var m := MeshInstance3D.new()
			m.mesh = BoxMesh.new()
			m.material_override = shared
			holder.add_child(m)
			m.owner = root
		var t_add := Time.get_ticks_usec() - t0
		await _frames(3)
		var t_spawn := Time.get_ticks_usec() - t0
		var t1 := Time.get_ticks_usec()
		var victim := holder.get_child(N / 2)
		holder.remove_child(victim)
		victim.free()
		await _frames(3)
		var t_remove := Time.get_ticks_usec() - t1
		res.append("rep%d add=%.0fms spawn_total=%.0fms remove_one=%.0fms" % [rep, t_add / 1000.0, t_spawn / 1000.0, t_remove / 1000.0])
		var t2 := Time.get_ticks_usec()
		holder.get_parent().remove_child(holder)
		holder.free()
		await _frames(3)
		res.append("   clear_all=%.0fms" % [(Time.get_ticks_usec() - t2) / 1000.0])
	print("RESULT\n" + "\n".join(res))
	get_tree().quit()
