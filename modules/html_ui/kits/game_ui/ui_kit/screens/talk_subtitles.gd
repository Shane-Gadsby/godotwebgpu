extends "talk_base.gd"
## Template 5, subtitles and a cinematic bar: barks and cutscenes. Lines go on by themselves once read (`auto`), accept skips one, and a
## conversation that does ask something shows the replies in a row, with a timer when `choice_timeout` is set.
##
##   var subs := preload("res://ui_kit/screens/talk_subtitles.gd").new()
##   add_child(subs)
##   subs.play(preload("res://dialogue/harbour_barks.talk"), "dockhand_passing", [self])     # a pool: one line, then it ends
##   subs.choice_timeout = 8.0                                                               # a timed choice; the [fallback] reply (or the first) when it runs out

func _init() -> void:
	super()
	_use_page(preload("talk_subtitles.html"))
	types_text = false
	auto = true
	auto_base = 1.4
	auto_per_character = 0.05
