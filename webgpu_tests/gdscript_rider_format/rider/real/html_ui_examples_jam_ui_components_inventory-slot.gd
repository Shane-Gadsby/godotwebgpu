extends HtmlComponent

## One cell of the inventory grid, built from the attributes on the <inventory-slot> element:
## item-name, desc, color, rarity and count. No item-name means an empty slot.
## The engine calls _ready once the template is in place and _attribute_changed when set_attribute() changes one.

var _rarity := ""


func _ready(el: HtmlElement) -> void:
	el.set_attribute("tabindex", "0")  # makes the slot reachable by Tab, the D-pad and Enter
	_refresh(el)


func _attribute_changed(_name: String, _old_value: String, _new_value: String) -> void:
	_refresh(host)


func _refresh(el: HtmlElement) -> void:
	var item_name := el.get_attribute("item-name")
	el.toggle_class("empty", item_name.is_empty())
	if not _rarity.is_empty():
		el.remove_class("rarity-" + _rarity)
	_rarity = el.get_attribute("rarity")
	if not _rarity.is_empty():
		el.add_class("rarity-" + _rarity)

	el.query_selector(".icon").set_style("background-color", el.get_attribute("color"))
	var count := el.get_attribute("count").to_int()
	el.query_selector(".count").text_content = "" if count <= 1 else str(count)
	el.query_selector(".name").text_content = item_name
	el.query_selector(".desc").text_content = el.get_attribute("desc")
