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
var _category := ""
var _selected := ""


func _init() -> void:
	super()
	document = preload("inventory.html")


func _ready() -> void:
	for tab in query_selector_all("[role=tab]"):
		tab.add_event_listener("click", _on_category.bind(tab.get_attribute("data-category")))
	el("use").add_event_listener("click", func(_e): _act("use"))
	el("equip").add_event_listener("click", func(_e): _act("equip"))
	el("drop").add_event_listener("click", func(_e): _act("drop"))
	_rebuild()


func set_items(list: Array) -> void:
	items.clear()
	for entry in list:
		items.append(entry)
	if not _selected.is_empty() and _find(_selected).is_empty():
		_selected = ""
	_rebuild()


func set_gold(amount: int) -> void:
	gold = amount
	el("gold").text_content = str(amount)


func get_selected_id() -> String:
	return _selected


func select(id: String) -> void:
	_selected = id
	_show_details()
	for slot in query_selector_all(".ui-slot[data-id]"):
		slot.toggle_class("-selected", not id.is_empty() and slot.get_attribute("data-id") == id)


func _input(event: InputEvent) -> void:
	if not is_visible_in_tree():
		return
	if event.is_action_pressed("ui_kit_tab_next"):
		_step_category(1)
		get_viewport().set_input_as_handled()
	elif event.is_action_pressed("ui_kit_tab_prev"):
		_step_category(-1)
		get_viewport().set_input_as_handled()


func _step_category(delta: int) -> void:
	_category = CATEGORIES[wrapi(CATEGORIES.find(_category) + delta, 0, CATEGORIES.size())]
	_rebuild()


func _on_category(_event: HtmlEvent, category: String) -> void:
	_category = category
	_rebuild()


func _visible_items() -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for item in items:
		if _category.is_empty() or item.get("category", "") == _category:
			out.append(item)
	return out


func _rebuild() -> void:
	if not is_node_ready() and el("slots") == null:
		return
	for tab in query_selector_all("[role=tab]"):
		tab.set_attribute("aria-selected", "true" if tab.get_attribute("data-category") == _category else "false")
	var shown := _visible_items()
	var total := maxi(MIN_SLOTS, int(ceil(shown.size() / 6.0)) * 6)
	var html := ""
	for i in total:
		if i < shown.size():
			var item: Dictionary = shown[i]
			var rarity := String(item.get("rarity", "common"))
			var count := int(item.get("count", 1))
			var icon := String(item.get("icon", ""))
			var glyph := "<img src=\"%s\" alt=\"\">" % icon.xml_escape(true) if icon.contains("/") else icon.xml_escape() if not icon.is_empty() else String(item.name).left(1).xml_escape()
			html += "<li role=\"option\"><button class=\"ui-slot %s\" data-id=\"%s\" aria-label=\"%s\"><span class=\"icon\">%s</span>%s</button></li>" % [
				rarity, String(item.id).xml_escape(true), ("%s x%d" % [item.name, count]).xml_escape(true), glyph,
				"<span class=\"count\">%d</span>" % count if count > 1 else ""]
		else:
			html += "<li role=\"presentation\"><span class=\"ui-slot -empty\" aria-hidden=\"true\"></span></li>"
	el("slots").inner_html = html
	for slot in query_selector_all(".ui-slot[data-id]"):
		var id := slot.get_attribute("data-id")
		slot.add_event_listener("focus", func(_e): select(id))
		slot.add_event_listener("click", func(_e): select(id))
	el("slots-used").text_content = "%d / %d" % [items.size(), maxi(capacity, MIN_SLOTS)] if capacity > 0 else tr("%d items") % items.size()
	if shown.is_empty():
		el("empty").remove_attribute("hidden")
	else:
		el("empty").set_attribute("hidden", "")
	if _find(_selected).is_empty() or not shown.any(func(i): return i.id == _selected):
		_selected = shown[0].id if not shown.is_empty() else ""
	select(_selected)


func _find(id: String) -> Dictionary:
	for item in items:
		if item.id == id:
			return item
	return {}


func _show_details() -> void:
	var item := _find(_selected)
	var has := not item.is_empty()
	el("item-name").text_content = String(item.get("name", "")) if has else tr("No item selected")
	var rarity := el("item-rarity")
	rarity.set_attribute("class", "ui-badge " + String(item.get("rarity", "common")))
	rarity.text_content = String(item.get("rarity", "")).capitalize() if has else ""
	el("item-desc").text_content = String(item.get("description", ""))
	var stats := ""
	if has and item.has("stats"):
		for key in item.stats:
			stats += "<li><span>%s</span><b>%s</b></li>" % [str(key).xml_escape(), str(item.stats[key]).xml_escape()]
	el("item-stats").inner_html = stats
	_set_enabled("use", has and item.get("usable", false))
	_set_enabled("equip", has and item.get("equippable", false))
	_set_enabled("drop", has and item.get("droppable", true))


func _set_enabled(id: String, enabled: bool) -> void:
	if enabled:
		el(id).remove_attribute("disabled")
	else:
		el(id).set_attribute("disabled", "")


func _act(what: String) -> void:
	if _selected.is_empty():
		return
	match what:
		"use": item_used.emit(_selected)
		"equip": item_equipped.emit(_selected)
		"drop": item_dropped.emit(_selected)
