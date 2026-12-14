extends HtmlView
## A screen pushed over the pause menu. Back (Escape, B, the back button) pops it and the pause menu gets its focus back.


func _init() -> void:
	document = preload("res://screens/settings.html")


func _on_reset() -> void:
	for box in query_selector_all("input[type=checkbox]"):
		box.checked = false


## The interface volume slider is the UI bus's volume: the sounds the HTML makes play on the "UI" bus (html_ui/audio/bus).
func _on_interface_volume(event: HtmlEvent) -> void:
	var bus := AudioServer.get_bus_index(get_ui_sound_bus())
	var level := float(event.current_target.value) / 100.0
	AudioServer.set_bus_volume_db(bus, linear_to_db(level))


## A blocked submit (the name is required) never gets here: it sounds -godot-sound-error and shows the validation bubble.
func _on_save_profile(event: HtmlEvent) -> void:
	event.prevent_default()
