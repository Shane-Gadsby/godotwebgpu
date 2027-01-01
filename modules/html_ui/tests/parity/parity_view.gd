# Lays out one parity fixture in an 800x600 HtmlView under p_root and returns HtmlView._dump_layout(): what the native run
# (godot_dump.gd) and the web run (web_main.gd) both measure.
extends RefCounted

const VIEW_SIZE := Vector2(800, 600)

static func dump(root: Node, n: String, path: String, text: String, text_rendering := -1) -> Variant:
	# Dynamic calls: the script must parse in a build without the module too (the caller checked).
	var view: Control = ClassDB.instantiate("HtmlView")
	# A browser window does not grow to its content: keep the 800x600 viewport the references were taken at.
	view.set("fit_content", false)
	if text_rendering >= 0:
		view.set("text_rendering", text_rendering)
	if n.begins_with("sb_"):
		view.set("scrollbar_style", 2) # classic: the references of sb_* fixtures were taken with scrollbars that take room
	root.add_child(view)
	view.position = Vector2.ZERO
	view.custom_minimum_size = VIEW_SIZE
	view.size = VIEW_SIZE
	view.call("load_html_string", text, path)
	view.call("update_now")
	_parity_open(view, text)
	# Web fonts may arrive a frame later; settle, then lay out again so the dump is the settled one.
	await Engine.get_main_loop().process_frame # (the root is not in the tree yet in a -s script)
	view.call("update_now")
	var result: Variant = view.call("_dump_layout")
	root.remove_child(view)
	view.free()
	return result

# <meta name="parity-open" content="modal:#d; popover:#p@#invoker; show:#e">: what the fixture opens before it is measured; the
# Chrome half (chrome_dump.mjs, parityOpen) reads the same meta.
static func _parity_open(view: Control, text: String) -> void:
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
