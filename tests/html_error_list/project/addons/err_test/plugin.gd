@tool
extends EditorPlugin
## Drives task 222's script editor error list (tests/html_error_list/run.sh): the status bar's error and warning counts for .css and
## .html files, the first error beside them, the buttons that open the list of problems. Prints "[ERR-TEST] ok|FAIL <what>".

var out := OS.get_environment("ERR_OUT")
var failed := 0
var passed := 0


func _enter_tree() -> void:
	if OS.get_environment("ERR_TEST") != "":
		_run.call_deferred()


func _wait(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


func _check(cond: bool, what: String) -> void:
	if cond:
		passed += 1
		print("[ERR-TEST] ok ", what)
	else:
		failed += 1
		print("[ERR-TEST] FAIL ", what)


func _shot(name: String) -> void:
	if out == "":
		return
	await _wait(0.7)
	OS.execute("import", ["-window", "root", "%s/%s.png" % [out, name]])


func _code() -> CodeEdit:
	return EditorInterface.get_script_editor().get_current_editor().get_base_editor() as CodeEdit


func _problems(ce: CodeEdit) -> Object:
	for c in ce.get_children(true):
		if c.get_class() == "HtmlCodeProblems":
			return c
	return null


func _status_bar(ce: CodeEdit) -> Node:
	var n: Node = ce.get_parent()
	while n != null and n.get_class() != "CodeTextEditor":
		n = n.get_parent()
	return n


func _buttons(bar: Node) -> Array:
	# The status bar's error and warning buttons: the visible flat buttons whose text is a count.
	var found := []
	for b in bar.find_children("*", "Button", true, false):
		if (b as Button).text.is_valid_int() and (b as Button).is_visible_in_tree():
			found.append(b)
	return found


func _open(file: String) -> void:
	for list in EditorInterface.get_script_editor().find_children("*", "ItemList", true, false):
		for i in (list as ItemList).item_count:
			if (list as ItemList).get_item_text(i).begins_with(file):
				(list as ItemList).select(i)
				(list as ItemList).item_selected.emit(i)
	await _wait(2.0)


func _run() -> void:
	await _wait(9.0)
	EditorInterface.set_main_screen_editor("Script")
	await _wait(1.5)
	await _scenario()
	print("[ERR-TEST] passed ", passed, " failed ", failed)
	print("[ERR-TEST] DONE")
	await _wait(1.0)
	get_tree().quit(1 if failed > 0 else 0)


func _scenario() -> void:
	# A. bad.css: two warnings (an unknown property, an invalid value) and one for the media feature, no errors.
	await _open("bad.css")
	var ce := _code()
	var problems := _problems(ce)
	_check(problems != null, "bad.css has the problem finder")
	var bar := _status_bar(ce)
	_check(bar != null, "the text edit sits in the script editor's status bar")
	await _wait(1.0)
	var buttons := _buttons(bar)
	_check(buttons.size() == 1, "one button in the status bar: the warnings (%d)" % buttons.size())
	if buttons.size() == 1:
		_check((buttons[0] as Button).text == "3", "it counts three warnings (%s)" % (buttons[0] as Button).text)
	_check(problems.get_problem_count() >= 3, "the finder lists them (%d)" % problems.get_problem_count())
	_check(not problems.is_list_visible(), "the list is closed")
	_check(problems.get_badge() == null or not problems.get_badge().visible, "the badge gives way to the status bar's button")
	await _shot("css_warnings")
	# B. The button opens the list, and a second press closes it.
	if buttons.size() == 1:
		(buttons[0] as Button).pressed.emit()
		await _wait(0.5)
		_check(problems.is_list_visible(), "the warnings button opens the list of problems")
		await _shot("css_list_open")
		var found_media := false
		var tree: Tree = problems.get_list()
		var row := tree.get_root().get_first_child()
		while row != null:
			found_media = found_media or row.get_text(1).contains("video-dynamic-range")
			row = row.get_next()
		_check(found_media, "the list names the unknown media feature")
		(buttons[0] as Button).pressed.emit()
		await _wait(0.5)
		_check(not problems.is_list_visible(), "pressing it again closes the list")
	# C. Fixing the text clears the counts.
	ce.text = ".a { color: red; }\n"
	ce.text_changed.emit()
	await _wait(2.0)
	_check(_buttons(bar).is_empty(), "a clean file has no buttons in the status bar (%d)" % _buttons(bar).size())
	# D. A file that is clean to begin with.
	await _open("good.css")
	await _wait(1.0)
	_check(_buttons(_status_bar(_code())).is_empty(), "good.css has none")
	# E. An .html file: the style element's problem is listed.
	await _open("page.html")
	ce = _code()
	await _wait(1.5)
	bar = _status_bar(ce)
	buttons = _buttons(bar)
	_check(buttons.size() == 1, "page.html shows a warning count (%d)" % buttons.size())
	await _shot("html_warning")
