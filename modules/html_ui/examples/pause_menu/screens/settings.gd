extends HtmlView
## A screen pushed over the pause menu. Back (Escape, B, the back button) pops it and the pause menu gets its focus back.


func _init() -> void:
	document = preload("res://screens/settings.html")


func _on_reset() -> void:
	for box in query_selector_all("input[type=checkbox]"):
		box.checked = false
