extends HtmlComponent
## One cell of the inventory grid. Its exported variables are the attributes of the <inventory-slot> element: item-name, desc, color,
## rarity and count (set by hand, or bound with bind:attr.<name>). No item-name means an empty slot.
## The engine calls _ready once the template is in place, and _attribute_changed after an attribute (and so its variable) changes.

@export var item_name := ""
@export var desc := ""
@export var color := ""
@export var rarity := ""
@export var count := 0

var _rarity := ""


func _ready(el: HtmlElement) -> void:
	el.set_attribute("tabindex", "0")  # makes the slot reachable by Tab, the D-pad and Enter
	_refresh(el)


func _attribute_changed(_name: String, _old_value: String, _new_value: String) -> void:
	_refresh(host)


func _refresh(el: HtmlElement) -> void:
	el.toggle_class("empty", item_name.is_empty())
	if not _rarity.is_empty():
		el.remove_class("rarity-" + _rarity)
	_rarity = rarity
	if not _rarity.is_empty():
		el.add_class("rarity-" + _rarity)

	el.query_selector(".icon").set_style("background-color", color)
	el.query_selector(".count").text_content = "" if count <= 1 else str(count)
	el.query_selector(".name").text_content = item_name
	el.query_selector(".desc").text_content = desc
