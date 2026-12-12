extends Control

# The game of the DevTools harness: an HtmlView, and a file the editor side reads to see what the game really renders. A command
# file lets the harness edit the game's own copy of the stylesheet (what a script would do), so the two drift apart.

var view: HtmlView

func _ready() -> void:
	view = HtmlView.new()
	view.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	view.document = load("res://ui.html")
	add_child(view)
	var timer := Timer.new()
	timer.wait_time = 0.2
	timer.autostart = true
	timer.timeout.connect(_tick)
	add_child(timer)

func _tick() -> void:
	var cmd := "user://cmd.txt"
	if FileAccess.file_exists(cmd):
		var text := FileAccess.get_file_as_string(cmd).strip_edges()
		DirAccess.remove_absolute(ProjectSettings.globalize_path(cmd))
		if text == "drift":
			# The <style> element's sheet: a sheet linked from a file is read from the file again whenever the page rebuilds its sheets.
			for sheet in view.get_sheet_list():
				if sheet["kind"] == "style":
					view.edit_sheet_source(sheet["sheet_index"], String(sheet["text"]) + "\t.hint { line-height: 44px; }\n")
	var note = view.get_element_by_id("note")
	var hint = view.get_element_by_id("hint")
	if note == null or hint == null:
		return
	var state := {
		"note_color": note.get_computed_style("color"),
		"note_margin_top": note.get_computed_style("margin-top"),
		"hint_line_height": hint.get_computed_style("line-height"),
		"hint_font_style": hint.get_computed_style("font-style"),
		"hint_color": hint.get_computed_style("color"),
	}
	var f := FileAccess.open("user://state.json", FileAccess.WRITE)
	f.store_string(JSON.stringify(state))
