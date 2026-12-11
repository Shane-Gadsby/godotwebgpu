extends "res://screens/screen_base.gd"
## Inventory grid. The slots are generated from Game.inventory; click or Enter selects one.

@onready var _grid: HtmlElement = query_selector("#grid")
@onready var _detail_name: HtmlElement = query_selector("#detail-name")
@onready var _detail_desc: HtmlElement = query_selector("#detail-desc")

var _selected := -1
var _slot_elements: Array[HtmlElement] = []


func _ready() -> void:
	back_to = &"menu"
	_rebuild()
	focus_element(".slot")


func _rebuild() -> void:
	_grid.inner_html = ""  # drops the old slots (and their listeners) in one go
	_slot_elements.clear()
	for i in Game.inventory.size():
		var slot := create_element("div")
		slot.add_class("slot")
		slot.set_attribute("tabindex", "0")  # makes a div reachable by Tab, the D-pad and Enter
		var item := Game.inventory[i]
		if not item.is_empty():
			slot.add_class("rarity-" + item["rarity"])
			slot.inner_html = "<span class='icon' style='background-color:%s'></span><span class='count'>%s</span><div class='tip'><strong>%s</strong>%s</div>" % [
				item["color"],
				"" if item["count"] <= 1 else str(item["count"]),
				item["name"],
				item["desc"],
			]
		# bind() adds the slot number after the event argument: _on_slot_clicked(event, i).
		slot.add_event_listener("click", _on_slot_clicked.bind(i))
		_grid.append_child(slot)
		_slot_elements.append(slot)
	_select(_selected)


func _on_slot_clicked(_event: HtmlEvent, index: int) -> void:
	_select(index)


func _select(index: int) -> void:
	for slot in _slot_elements:
		slot.remove_class("selected")
	_selected = index
	if index < 0 or index >= _slot_elements.size() or Game.inventory[index].is_empty():
		_detail_name.text_content = "Nothing selected"
		_detail_desc.text_content = "Pick a slot to see what is in it."
		return
	_slot_elements[index].add_class("selected")
	var item := Game.inventory[index]
	_detail_name.text_content = item["name"]
	_detail_desc.text_content = item["desc"]


func _on_use() -> void:
	Game.use_item(_selected)
	_rebuild()


func _on_drop() -> void:
	Game.drop_item(_selected)
	_rebuild()
