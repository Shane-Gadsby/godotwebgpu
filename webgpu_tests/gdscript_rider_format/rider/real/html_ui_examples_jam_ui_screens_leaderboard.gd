extends "res://screens/screen_base.gd"

## A scrolling list. The mouse wheel, touch drag, Up/Down and Page Up/Down all scroll the .rows element.

var _me: HtmlElement


func _ready() -> void:
	back_to = &"menu"
	var rows := query_selector("#rows")
	for i in Game.leaderboard.size():
		var entry := Game.leaderboard[i]
		var row := create_element("li")
		row.add_class("cols")
		row.toggle_class("top", i < 3)
		row.toggle_class("me", entry["me"])
		row.inner_html = "<span class='rank'>%d</span><span>%s</span><span class='num'>%s</span>" % [i + 1,
			entry["name"], _thousands(entry["score"])]
		rows.append_child(row)
		if entry["me"]:
			_me = row
	focus_element(".btn")
	_on_find_me()


func _on_find_me() -> void:
	if _me:
		_me.scroll_into_view()


func _thousands(n: int) -> String:
	var s := str(n)
	var out := ""
	for i in s.length():
		if i > 0 and (s.length() - i) % 3 == 0:
			out += ","
		out += s[i]
	return out
