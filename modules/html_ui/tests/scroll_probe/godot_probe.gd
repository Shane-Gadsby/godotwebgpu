# Scroll probe, Godot half: the same fixtures and the same numbers as probe.mjs, read through HtmlView.
#
#   godot --headless --path modules/html_ui/tests/parity -s res://../scroll_probe/godot_probe.gd ...   (run.sh does this)
#
# Reads <dir>/fixtures/<name>.html (the scroll_probe folder is this script's own project: it has no project.godot, so run.sh passes
# --path to a scratch project and the folder with --dir), writes <out>/<name>.json.
extends SceneTree

func _round(v: float) -> float:
	return roundf(v * 100.0) / 100.0

func _pair(v: Vector2) -> Array:
	return [_round(v.x), _round(v.y)]

func _initialize() -> void:
	_run()

func _run() -> void:
	var dir := ""
	var out_dir := ""
	var names: PackedStringArray = []
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		if args[i] == "--dir":
			i += 1
			dir = args[i]
		elif args[i] == "--out":
			i += 1
			out_dir = args[i]
		else:
			names.append(args[i].trim_suffix(".html"))
		i += 1
	if not ClassDB.class_exists("HtmlView"):
		printerr("godot_probe: no HtmlView in this build")
		quit(2)
		return
	if names.is_empty():
		for f in DirAccess.get_files_at(dir + "/fixtures"):
			if f.ends_with(".html"):
				names.append(f.get_basename())
		names.sort()
	DirAccess.make_dir_recursive_absolute(out_dir)
	var id_re := RegEx.new()
	id_re.compile("\\bid=\"([\\w-]+)\"")
	for n in names:
		var text := FileAccess.get_file_as_string("%s/fixtures/%s.html" % [dir, n])
		var view: Control = ClassDB.instantiate("HtmlView")
		view.set("content_minimum_size", false)
		root.add_child(view)
		view.position = Vector2.ZERO
		view.custom_minimum_size = Vector2(800, 600)
		view.size = Vector2(800, 600)
		view.call("load_html_string", text, dir + "/fixtures/" + n + ".html")
		view.call("update_now")
		await process_frame
		view.call("update_now")
		var ids: Array = ["doc"]
		for m in id_re.search_all(text):
			ids.append(m.get_string(1))
		var result := {}
		for id in ids:
			var el: Object = view.call("get_document_element") if id == "doc" else view.call("get_element_by_id", id)
			if el == null:
				continue
			var entry := {}
			var scroll: Vector2 = el.call("get_scroll_size")
			var client: Vector2 = el.call("get_client_size")
			entry["scroll"] = [roundi(scroll.x), roundi(scroll.y)]
			entry["client"] = [roundi(client.x), roundi(client.y)]
			entry["rest"] = _pair(el.call("get_scroll_position"))
			el.call("scroll_to", Vector2(-1e5, -1e5))
			view.call("update_now")
			entry["min"] = _pair(el.call("get_scroll_position"))
			el.call("scroll_to", Vector2(1e5, 1e5))
			view.call("update_now")
			entry["max"] = _pair(el.call("get_scroll_position"))
			el.call("scroll_to", Vector2.ZERO)
			result[id] = entry
		var f := FileAccess.open("%s/%s.json" % [out_dir, n], FileAccess.WRITE)
		f.store_string(JSON.stringify(result, " ") + "\n")
		f.close()
		print("  %s: %d elements" % [n, result.size()])
		root.remove_child(view)
		view.free()
	quit(0)
