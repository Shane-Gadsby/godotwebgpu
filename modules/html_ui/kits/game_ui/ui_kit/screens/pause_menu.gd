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
	el("resume").add_event_listener("click", func(_e): resume.emit())
	el("settings").add_event_listener("click", func(_e): settings_requested.emit("video"))
	el("controls").add_event_listener("click", func(_e): settings_requested.emit("controls"))
	el("menu").add_event_listener("click", func(_e): el("confirm").show_modal())
	el("confirm-no").add_event_listener("click", func(_e): el("confirm").close("stay"))
	el("confirm-yes").add_event_listener("click", func(_e):
		el("confirm").close("quit")
		quit_to_menu.emit())
	# A cancel with nothing open on the page (a modal dialog takes it first) resumes the game; preventing it keeps the stack from popping.
	get_document_element().add_event_listener("cancel", func(e: HtmlEvent):
		e.prevent_default()
		resume.emit())


func set_location(text: String) -> void:
	el("where").text_content = text
