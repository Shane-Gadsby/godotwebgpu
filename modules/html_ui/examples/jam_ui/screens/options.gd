extends "res://screens/screen_base.gd"
## Options. The page binds to this script (model = self): `options` is the Game autoload's own dictionary, and each button's
## bind:class.on says whether it is the chosen one. A click changes the dictionary and says it changed; the page redraws itself.

var options: Dictionary = Game.options


func _init() -> void:
	model = self


func _ready() -> void:
	back_to = &"menu"
	focus_element(".toggle")


## The text of an on/off switch, for {{ on_off('fullscreen') }}.
func on_off(key: String) -> String:
	return "On" if options[key] else "Off"


func _on_toggle(key: String) -> void:
	options[key] = not options[key]
	_changed()


func _on_choice(key: String, value: String) -> void:
	options[key] = value
	_changed()


func _changed() -> void:
	notify_changed("options")
	Game.apply_options()
