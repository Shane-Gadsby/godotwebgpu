# Parity harness, Godot half: loads each fixture into an 800x600 HtmlView and writes HtmlView.dump_layout() as JSON.
#
#   godot --headless --path modules/html_ui/tests/parity -s res://godot_dump.gd -- [fixture ...] [--out <dir>]
#         [--text-rendering auto|bitmap|msdf]
#
# Without fixture names every res://fixtures/*.html is dumped. Results go to <dir> (default <project>/results) as
# <fixture>.json in the same shape as references/<fixture>.json, which compare.mjs reads. Exit code 0 when every
# fixture was dumped, 1 when one failed to load or dump, 2 when HtmlView is not in this build.
#
# --text-rendering sets HtmlView.text_rendering (default: the project's), so the same fixtures run with every text painted from
# bitmap or from MSDF glyphs. Layout never looks at it, so the boxes must come out the same: parity stays 288/288 in each mode.
extends SceneTree

const VIEW_SIZE := Vector2(800, 600)
const FIXTURES_DIR := "res://fixtures"

func _initialize() -> void:
	_run()

# <meta name="parity-open" content="modal:#d; popover:#p@#invoker; show:#e">: what the fixture opens before it is measured; the
# Chrome half (chrome_dump.mjs, parityOpen) reads the same meta.
func _parity_open(view: Control, text: String) -> void:
	var re := RegEx.new()
	re.compile("<meta\\s+name=\"parity-open\"\\s+content=\"([^\"]*)\"")
	var found := re.search(text)
	if found == null:
		return
	var item_re := RegEx.new()
	item_re.compile("^(\\w+):#([\\w-]+)(?:@#([\\w-]+))?$")
	for item in found.get_string(1).split(";"):
		var m := item_re.search(item.strip_edges())
		if m == null:
			continue
		var el: Object = view.call("get_element_by_id", m.get_string(2))
		if el == null:
			printerr("godot_dump: parity-open: no #%s" % m.get_string(2))
			continue
		match m.get_string(1):
			"modal":
				el.call("show_modal")
			"show":
				el.call("show")
			"popover":
				if m.get_string(3) != "":
					el.call("show_popover", view.call("get_element_by_id", m.get_string(3)))
				else:
					el.call("show_popover")
	view.call("update_now")


func _run() -> void:
	var names: PackedStringArray = []
	var out_dir := ProjectSettings.globalize_path("res://results")
	var text_rendering := -1
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		if args[i] == "--out" and i + 1 < args.size():
			i += 1
			out_dir = args[i]
		elif args[i] == "--text-rendering" and i + 1 < args.size():
			i += 1
			text_rendering = ["auto", "bitmap", "msdf"].find(args[i].to_lower())
			if text_rendering < 0:
				printerr("godot_dump: --text-rendering takes auto, bitmap or msdf, not %s" % args[i])
				quit(64)
				return
		else:
			names.append(args[i].trim_suffix(".html"))
		i += 1

	if not ClassDB.class_exists("HtmlView"):
		printerr("godot_dump: this build has no HtmlView class (modules/html_ui not built in)")
		quit(2)
		return

	if names.is_empty():
		for f in DirAccess.get_files_at(FIXTURES_DIR):
			if f.ends_with(".html"):
				names.append(f.get_basename())
		names.sort()
	DirAccess.make_dir_recursive_absolute(out_dir)

	var failed := 0
	for n in names:
		var path := "%s/%s.html" % [FIXTURES_DIR, n]
		if not FileAccess.file_exists(path):
			printerr("godot_dump: %s: no such fixture" % n)
			failed += 1
			continue
		var text := FileAccess.get_file_as_string(path)
		# Dynamic calls: the script must parse in a build without the module too (checked above).
		var view: Control = ClassDB.instantiate("HtmlView")
		# A browser window does not grow to its content: keep the 800x600 viewport the references were taken at.
		view.set("content_minimum_size", false)
		if text_rendering >= 0:
			view.set("text_rendering", text_rendering)
		if n.begins_with("sb_"):
			view.set("scrollbar_style",
					2)  # classic: the references of sb_* fixtures were taken with scrollbars that take room
		root.add_child(view)
		view.position = Vector2.ZERO
		view.custom_minimum_size = VIEW_SIZE
		view.size = VIEW_SIZE
		view.call("load_html_string", text, path)
		view.call("update_now")
		_parity_open(view, text)
		# Web fonts may arrive a frame later; settle, then lay out again so the dump is the settled one.
		await process_frame
		view.call("update_now")
		var dump: Variant = view.call("dump_layout")
		if typeof(dump) != TYPE_DICTIONARY or not dump.has("boxes"):
			printerr("godot_dump: %s: dump_layout() returned %s" % [n, str(dump)])
			failed += 1
		else:
			dump["fixture"] = n
			var f := FileAccess.open("%s/%s.json" % [out_dir, n], FileAccess.WRITE)
			if f == null:
				printerr("godot_dump: cannot write %s/%s.json" % [out_dir, n])
				failed += 1
			else:
				f.store_string(JSON.stringify(dump, " ") + "\n")
				f.close()
				print("  %s: %d boxes" % [n, dump["boxes"].size()])
		root.remove_child(view)
		view.free()

	print("godot_dump: %d fixtures, %d failed -> %s" % [names.size(), failed, out_dir])
	quit(1 if failed else 0)
