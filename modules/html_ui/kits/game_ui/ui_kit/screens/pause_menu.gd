extends "ui_screen.gd"
## The pause menu. Back (Escape, the gamepad's east button, the Android back button) resumes, because the stack sends `ui_cancel` to
## the top screen and a screen with no handler is popped; `resume` is also emitted for it through `cancel`.

signal resume
signal settings_requested(tab: String)
signal quit_to_menu


func _init() -> void:
	super()
	document = preload("pause_menu.html")


func _ready() -> void:
	# A cancel with nothing open on the page (a modal dialog takes it first) resumes the game; preventing it keeps the stack from popping.
	get_document_element().add_event_listener("cancel", func(e: HtmlEvent):
		e.prevent_default()
		resume.emit())


func _on_resume() -> void:
	resume.emit()


func _on_settings() -> void:
	settings_requested.emit("video")


func _on_controls() -> void:
	settings_requested.emit("controls")


func _ask_quit() -> void:
	el("confirm").show_modal()


func _stay() -> void:
	el("confirm").close("stay")


func _quit() -> void:
	el("confirm").close("quit")
	quit_to_menu.emit()


func set_location(text: String) -> void:
	el("where").text_content = text
