extends "ui_screen.gd"
## The main menu. Set the game's name with `set_title()`, say whether there is a save with `has_save`, and listen for the signals.

signal continue_requested
signal new_game_requested
signal settings_requested
signal quit_requested

var has_save := true:
	set(value):
		has_save = value
		_sync_continue()


func _init() -> void:
	super()
	document = preload("main_menu.html")


func _ready() -> void:
	el("continue").add_event_listener("click", func(_e): continue_requested.emit())
	el("new-game").add_event_listener("click", func(_e): new_game_requested.emit())
	el("settings").add_event_listener("click", func(_e): settings_requested.emit())
	el("quit").add_event_listener("click", func(_e): el("confirm").show_modal())
	el("confirm-no").add_event_listener("click", func(_e): el("confirm").close("stay"))
	el("confirm-yes").add_event_listener("click", func(_e):
		el("confirm").close("quit")
		quit_requested.emit())
	_sync_continue()
	# The web has no desktop to quit to.
	if OS.has_feature("web"):
		el("quit").remove()


func set_title(title: String, tagline: String = "", eyebrow: String = "") -> void:
	el("game-title").text_content = title
	el("tagline").text_content = tagline
	if not eyebrow.is_empty():
		el("eyebrow").text_content = eyebrow


func set_version(text: String) -> void:
	el("version").text_content = text


func _sync_continue() -> void:
	var button := el("continue") if is_inside_tree() or document != null else null
	if button == null:
		return
	if has_save:
		button.remove_attribute("disabled")
	else:
		button.set_attribute("disabled", "")
		el("new-game").focus()
