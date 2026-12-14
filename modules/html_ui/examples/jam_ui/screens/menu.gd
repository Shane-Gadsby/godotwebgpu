extends "res://screens/screen_base.gd"
## Main menu. Every button in menu.html names one of the handlers below with on:click.


func _ready() -> void:
	back_to = &""  # nowhere to go back to from the menu
	focus_element("#play")


func _on_play() -> void:
	navigate.emit(&"hud")


func _on_inventory() -> void:
	navigate.emit(&"inventory")


func _on_leaderboard() -> void:
	navigate.emit(&"leaderboard")


func _on_options() -> void:
	navigate.emit(&"options")


func _on_quit() -> void:
	get_tree().quit()
