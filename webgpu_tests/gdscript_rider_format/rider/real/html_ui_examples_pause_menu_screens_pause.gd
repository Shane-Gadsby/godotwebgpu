extends HtmlView

## The pause menu. The buttons name their handlers with on:click in pause.html. Going back needs no handler here: the
## stack sends ui_cancel to the top screen, which closes a modal dialog if one is open, and pops the screen otherwise.

signal resume
signal open_settings


func _init() -> void:
	document = preload("res://screens/pause.html")


func _on_resume() -> void:
	resume.emit()


func _on_settings() -> void:
	open_settings.emit()


## The hold-to-confirm button: `holdcomplete` fires after -godot-hold-duration, and the element is clicked then.
func _on_restart() -> void:
	var note := get_element_by_id("note")
	note.text_content = "Restarted the run."


## Quit asks first: a modal dialog makes the menu inert, traps focus in the dialog and gives it back on close.
func _on_quit() -> void:
	get_element_by_id("confirm").show_modal()


func _on_confirm_yes() -> void:
	get_element_by_id("confirm").close("quit")
	get_tree().quit()


func _on_confirm_no() -> void:
	get_element_by_id("confirm").close("cancel")
