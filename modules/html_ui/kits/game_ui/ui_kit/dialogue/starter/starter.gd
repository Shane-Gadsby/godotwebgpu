extends "../../screens/talk_base.gd"
## The starter's script: it only names the page. Everything else (play, stop, the typewriter, accept and the number keys, the theme, Auto
## and Skip, a timed reply, the history) is talk_base.gd's. Copy this with the page; without a script at all, `view.model = runner` works too.
##
##   var talk := preload("res://ui_kit/dialogue/starter/starter.gd").new()
##   add_child(talk)
##   talk.dialogue_theme = "dark"
##   talk.play(preload("res://dialogue/marra.talk"), "start", [self])
##
## Add what is yours here: a signal for your game, a sound on `line_started`, a portrait that animates, or override `_on_line(line)`.

func _init() -> void:
	super()
	_use_page(preload("starter.html"))
