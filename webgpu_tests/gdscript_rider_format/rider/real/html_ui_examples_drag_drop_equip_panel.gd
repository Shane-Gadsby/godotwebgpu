extends PanelContainer

## A normal Control that takes drops from the HTML page. Godot's drag and drop hands _can_drop_data and
## _drop_data the HtmlDataTransfer of the drag, so the Control reads the same data the page's own targets read.

signal equipped(item: Dictionary, source: HtmlElement)

@onready var _label: Label = $Label


func _can_drop_data(_at_position: Vector2, data: Variant) -> bool:
	var accepts: bool = data is HtmlDataTransfer and data.has_data("application/x-item") \
			and data.get_data("application/x-item").get("equippable", false)
	modulate = Color(0.7, 1.0, 0.75) if accepts else Color.WHITE
	return accepts


func _drop_data(_at_position: Vector2, data: Variant) -> void:
	modulate = Color.WHITE
	var item: Dictionary = data.get_data("application/x-item")
	_label.text = "Equipped: %s" % item["name"]
	equipped.emit(item, data.source)


func _notification(what: int) -> void:
	if what == NOTIFICATION_DRAG_END:
		modulate = Color.WHITE
