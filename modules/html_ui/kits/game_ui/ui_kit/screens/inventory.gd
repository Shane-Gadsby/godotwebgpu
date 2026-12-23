extends "ui_screen.gd"
## The inventory: a grid of slots, categories, and a panel with the selected item. Hand it items and listen for what the player does.
##
##   inventory.set_items([
##       {"id": "sword", "name": "Iron sword", "description": "...", "category": "weapon", "rarity": "common",
##        "count": 1, "icon": "res://icons/sword.png", "stats": {"Damage": 12}, "usable": false, "equippable": true},
##   ])
##   inventory.set_gold(120)
##   inventory.item_used.connect(func(id): ...)       # also item_equipped(id), item_dropped(id)
##
## `icon` is an image path, or a short text (a letter) when the game has no art yet. The slot under the focus is the selected one, so a
## gamepad browses the details by moving; the buttons act on it.

signal item_used(id: String)
signal item_equipped(id: String)
signal item_dropped(id: String)
signal closed

const CATEGORIES := ["", "weapon", "consumable", "material"]
const MIN_SLOTS := 24

var items: Array[Dictionary] = []
var capacity := 0
var gold := 0
# What the page shows, read by its bindings: the grid's slots (filled and empty), the selected item and the counter.
var slot_rows: Array[Dictionary] = []
var selected_id := ""
var detail := {}
var slots_used := ""
var has_items := false
var _category := ""


func _init() -> void:
	super()
	document = preload("inventory.html")
	model = self
	_show_details()


func _ready() -> void:
	_rebuild()


func set_items(list: Array) -> void:
	items.clear()
	for entry in list:
		items.append(entry)
	if not selected_id.is_empty() and _find(selected_id).is_empty():
		selected_id = ""
	_rebuild()


func set_gold(amount: int) -> void:
	gold = amount
	notify_changed("gold")


func get_selected_id() -> String:
	return selected_id


func select(id: String) -> void:
	selected_id = id
	_show_details()
	notify_changed("selected_id")


## Right from the last item goes on to the item's actions (the tab list keeps the arrows for itself, so this is the way over to the details).
func _on_slots_right(event: HtmlEvent) -> void:
	var slots := query_selector_all(".ui-slot[data-id]")
	if slots.is_empty() or event.target != slots.back():
		return
	for id in ["use", "equip", "drop"]:
		if not el(id).has_attribute("disabled"):
			el(id).focus()
			event.stop_propagation()
			return


# The tab list is the engine's (arrows, shoulder buttons, aria-selected); the screen only filters by the tab that is opening.
func _on_category(event: HtmlEvent) -> void:
	_category = event.related_target.get_attribute("data-category")
	_rebuild()


func _visible_items() -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for item in items:
		if _category.is_empty() or item.get("category", "") == _category:
			out.append(item)
	return out


func _rebuild() -> void:
	var shown := _visible_items()
	var total := maxi(MIN_SLOTS, int(ceil(shown.size() / 6.0)) * 6)
	slot_rows = []
	for i in total:
		if i < shown.size():
			var item: Dictionary = shown[i]
			var count := int(item.get("count", 1))
			var icon := String(item.get("icon", ""))
			var is_image := icon.contains("/")
			slot_rows.append({
				"key": String(item.id), "empty": false, "id": String(item.id), "rarity": String(item.get("rarity", "common")), "count": count,
				"label": "%s x%d" % [item.name, count], "is_image": is_image, "icon": icon if is_image else "",
				"glyph": "" if is_image else (icon if not icon.is_empty() else String(item.name).left(1)),
			})
		else:
			# Every row has every key, so the bindings of the part that is out of the page (bind:if) read something.
			slot_rows.append({"key": "empty-%d" % i, "empty": true, "id": "", "rarity": "", "count": 0, "label": "", "is_image": false, "icon": "", "glyph": ""})
	has_items = not shown.is_empty()
	slots_used = "%d / %d" % [items.size(), maxi(capacity, MIN_SLOTS)] if capacity > 0 else tr("%d items") % items.size()
	if _find(selected_id).is_empty() or not shown.any(func(i): return i.id == selected_id):
		selected_id = shown[0].id if not shown.is_empty() else ""
	_show_details()
	notify_changed("")


func _find(id: String) -> Dictionary:
	for item in items:
		if item.id == id:
			return item
	return {}


func _show_details() -> void:
	var item := _find(selected_id)
	var has := not item.is_empty()
	var stats: Array[Dictionary] = []
	if has and item.has("stats"):
		for key in item.stats:
			stats.append({"name": str(key), "value": str(item.stats[key])})
	detail = {
		"name": String(item.get("name", "")) if has else tr("No item selected"),
		"rarity": String(item.get("rarity", "common")),
		"rarity_text": String(item.get("rarity", "")).capitalize() if has else "",
		"description": String(item.get("description", "")),
		"stats": stats,
		"usable": has and item.get("usable", false),
		"equippable": has and item.get("equippable", false),
		"droppable": has and item.get("droppable", true),
	}
	notify_changed("detail")


func _act(what: String) -> void:
	if selected_id.is_empty():
		return
	match what:
		"use": item_used.emit(selected_id)
		"equip": item_equipped.emit(selected_id)
		"drop": item_dropped.emit(selected_id)
