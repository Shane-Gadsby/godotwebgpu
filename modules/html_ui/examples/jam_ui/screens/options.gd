extends "res://screens/screen_base.gd"
## Options. The DOM is only a view of Game.options: the classes are written from it on entry and read back on click.


func _ready() -> void:
	back_to = &"menu"
	# On/off switches: data-option names the key, the "on" class is the state.
	for button in query_selector_all("[data-option].toggle"):
		var on: bool = Game.options[button.get_attribute("data-option")]
		_show_toggle(button, on)
	# Choice groups: the child whose data-value matches gets "on".
	for group in query_selector_all(".choices"):
		var current: String = Game.options[group.get_attribute("data-option")]
		for choice in group.query_selector_all("[data-value]"):
			choice.toggle_class("on", choice.get_attribute("data-value") == current)
	focus_element(".toggle")


func _on_toggle(event: HtmlEvent) -> void:
	var button := event.current_target  # the element that carries the on:click, not whatever was hit inside it
	var key := button.get_attribute("data-option")
	Game.options[key] = not Game.options[key]
	_show_toggle(button, Game.options[key])
	Game.apply_options()


func _on_choice(event: HtmlEvent) -> void:
	var picked := event.current_target
	var group := picked.get_parent()
	var value := picked.get_attribute("data-value")
	for choice in group.query_selector_all("[data-value]"):
		# Compare by attribute: two HtmlElement handles for the same node are different objects, so == would say false.
		choice.toggle_class("on", choice.get_attribute("data-value") == value)
	Game.options[group.get_attribute("data-option")] = value
	Game.apply_options()


func _show_toggle(button: HtmlElement, on: bool) -> void:
	button.toggle_class("on", on)
	button.text_content = "On" if on else "Off"
