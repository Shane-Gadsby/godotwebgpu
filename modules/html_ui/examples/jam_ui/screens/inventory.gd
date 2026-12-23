extends "res://screens/screen_base.gd"
## Inventory grid. The page binds to this script (model = self): `slots` is one entry per cell, built from Game.inventory,
## and `selected` is the number of the chosen cell. A click or Enter on a slot calls _on_slot_clicked(slot.id).

var slots: Array[Dictionary] = []
var selected := -1
var detail_name := "Nothing selected"
var detail_desc := "Pick a slot to see what is in it."
var has_selection := false


func _init() -> void:
	model = self


func _ready() -> void:
	back_to = &"menu"
	_rebuild()
	focus_element("inventory-slot")


func _rebuild() -> void:
	slots = []
	for i in Game.inventory.size():
		var item := Game.inventory[i]
		# An empty cell has an empty name: <inventory-slot> draws it as empty.
		slots.append({
			"id": i, "name": item.get("name", ""), "desc": item.get("desc", ""), "color": item.get("color", ""),
			"rarity": item.get("rarity", ""), "count": item.get("count", 0),
			"label": item["name"] if not item.is_empty() else "Empty slot",
		})
	notify_list_changed("slots")
	_select(selected)


func _on_slot_clicked(index: int) -> void:
	_select(index)


func _select(index: int) -> void:
	selected = index
	has_selection = index >= 0 and index < Game.inventory.size() and not Game.inventory[index].is_empty()
	if has_selection:
		detail_name = Game.inventory[index]["name"]
		detail_desc = Game.inventory[index]["desc"]
	else:
		detail_name = "Nothing selected"
		detail_desc = "Pick a slot to see what is in it."
	notify_changed("selected")
	notify_changed("detail_name")
	notify_changed("detail_desc")
	notify_changed("has_selection")


func _on_use() -> void:
	Game.use_item(selected)
	_rebuild()


func _on_drop() -> void:
	Game.drop_item(selected)
	_rebuild()
