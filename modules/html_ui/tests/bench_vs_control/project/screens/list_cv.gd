extends "res://screens/list.gd"
# The scrolling list again, with content-visibility: auto on every row of the HtmlView version (the Control version is the same
# as in list.gd, so the pair also shows what the property buys).

func _init() -> void:
	row_css = "content-visibility: auto;"

func screen_name() -> String:
	return "list_cv"
