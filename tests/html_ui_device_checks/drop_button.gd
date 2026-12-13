extends Button
## The Godot Button slot under the page: takes a card dragged out of the HTML page (the page hands Godot's drag and drop the
## HtmlDataTransfer, so this reads what the page's own targets read) and shows "dropped: <name>".

signal dropped(card_name: String)

const IDLE_TEXT := "Godot Button slot: drop a card here"


func _ready() -> void:
	text = IDLE_TEXT


func _can_drop_data(_at_position: Vector2, data: Variant) -> bool:
	var accepts: bool = data is HtmlDataTransfer and data.has_data("application/x-card")
	modulate = Color(0.7, 1.0, 0.75) if accepts else Color.WHITE
	return accepts


func _drop_data(_at_position: Vector2, data: Variant) -> void:
	modulate = Color.WHITE
	var card: Dictionary = data.get_data("application/x-card")
	text = "dropped: %s" % card.get("name", "?")
	dropped.emit(card.get("name", "?"))


func _notification(what: int) -> void:
	if what == NOTIFICATION_DRAG_END:
		modulate = Color.WHITE


func reset() -> void:
	text = IDLE_TEXT
