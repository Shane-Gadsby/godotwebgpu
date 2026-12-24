@tool
extends EditorPlugin

# The HTML Gallery dock (task 656) in a real, windowed editor: it opens, scans the kit, draws a grid of pictures one per cell, marks each
# against its golden (the kit's own, under res://tests/gallery/golden) and writes goldens on request. GALLERY_TEST=1 runs it and quits with the
# number of failed checks; GALLERY_SHOTS is a folder for a screenshot of the dock. Lines: "[GALLERY-TEST] PASS|FAIL <name> <detail>".

var base: Control
var failures := 0


func _enter_tree() -> void:
	base = EditorInterface.get_base_control()
	if OS.get_environment("GALLERY_TEST") == "1":
		_run.call_deferred()


func check(name: String, ok: bool, detail := "") -> void:
	if not ok:
		failures += 1
	print("[GALLERY-TEST] %s %s %s" % ["PASS" if ok else "FAIL", name, detail])


func frames(n := 6) -> void:
	for i in n:
		await get_tree().process_frame
	await get_tree().create_timer(0.15).timeout


func button(root: Node, text: String) -> Button:
	for b in root.find_children("*", "Button", true, false):
		if b.text == text:
			return b
	return null


func labels_with(root: Node, text: String) -> int:
	var n := 0
	for l in root.find_children("*", "Label", true, false):
		if l.text.contains(text):
			n += 1
	return n


func status_of(dock: Node) -> String:
	# The status line is the first Label directly in the dock's column.
	for l in dock.find_children("*", "Label", true, false):
		if l.text.contains("cells drawn") or l.text.contains("pages in") or l.text.contains("Drawing"):
			return l.text
	return ""


func wait_drawn(dock: Node, timeout := 60.0) -> bool:
	var waited := 0.0
	while waited < timeout:
		if status_of(dock).contains("cells drawn"):
			return true
		await get_tree().create_timer(0.25).timeout
		waited += 0.25
	return false


func shot(name: String) -> void:
	var dir := OS.get_environment("GALLERY_SHOTS")
	if dir.is_empty():
		return
	DirAccess.make_dir_recursive_absolute(dir)
	await frames(4) # the editor draws only when something changed: no frame_post_draw to wait for
	base.get_viewport().get_texture().get_image().save_png(dir.path_join(name + ".png"))


func _run() -> void:
	await frames(30)
	var dock: Control = base.find_child("HTML Gallery", true, false)
	check("the editor has an HTML Gallery dock", dock != null)
	if dock == null:
		print("[GALLERY-TEST] SUMMARY %d failed" % 1)
		get_tree().quit(1)
		return
	dock.make_visible()
	await frames(20)
	check("the dock opens", dock.is_visible_in_tree())
	check("it scanned the kit when it opened", status_of(dock).contains("pages in"), status_of(dock))
	var draw := button(dock, "Draw")
	check("it has a Draw button", draw != null)
	# One page, so the run is short: pick the pause menu in the page list.
	var page: OptionButton = dock.find_children("*", "OptionButton", true, false)[0]
	var pick := -1
	for i in page.item_count:
		if page.get_item_text(i).begins_with("screens/pause_menu"):
			pick = i
	check("the page list names the pause menu", pick > 0)
	page.select(pick)
	draw.pressed.emit()
	var drawn := await wait_drawn(dock)
	check("the cells are drawn", drawn, status_of(dock))
	await frames(10)
	var rects := dock.find_children("*", "TextureRect", true, false)
	var with_picture := 0
	for r in rects:
		if r.texture != null and r.texture.get_width() > 100:
			with_picture += 1
	# Six states of one page: rest, hover, focus, pressed, disabled and pad focus.
	check("each cell has its picture", with_picture == 6, "%d of 6" % with_picture)
	var golden := labels_with(dock, "(no golden)")
	var differs := labels_with(dock, "(differs)")
	print("[GALLERY-TEST] INFO %d without a golden, %d differ, status: %s" % [golden, differs, status_of(dock)])
	check("each cell is marked against its golden", golden + differs + labels_with(dock, "screens/pause_menu/") >= 6)
	await shot("gallery_pause_menu")
	# Writing goldens makes the cells match: a second draw has none missing and none that differ.
	var golden_dir := "user://gallery_goldens"
	var golden_edit: LineEdit = dock.find_children("*", "LineEdit", true, false)[1]
	golden_edit.text = golden_dir
	button(dock, "Write Goldens").pressed.emit()
	await frames(10)
	check("Write Goldens writes a picture for each cell", DirAccess.dir_exists_absolute(ProjectSettings.globalize_path(golden_dir).path_join("screens/pause_menu")) and DirAccess.get_files_at(ProjectSettings.globalize_path(golden_dir).path_join("screens/pause_menu")).size() == 6)
	draw.pressed.emit()
	await wait_drawn(dock)
	await frames(10)
	check("a second draw finds no cell without a golden or different from it", labels_with(dock, "(no golden)") == 0 and labels_with(dock, "(differs)") == 0, status_of(dock))
	print("[GALLERY-TEST] SUMMARY %d failed" % failures)
	get_tree().quit(failures)
