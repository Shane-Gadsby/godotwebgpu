extends "talk_base.gd"
## Template 1, the classic box with a portrait. Everything is in talk_base.gd: the page (talk.html) is bound to the runner, so this
## script only names the page. Copy it with talk.html to make your own box.
##
##   var box := preload("res://ui_kit/screens/talk.gd").new()
##   add_child(box)
##   box.play(preload("res://dialogue/marra.talk"), "start", [self])

func _init() -> void:
	super()
	_use_page(preload("talk.html"))
