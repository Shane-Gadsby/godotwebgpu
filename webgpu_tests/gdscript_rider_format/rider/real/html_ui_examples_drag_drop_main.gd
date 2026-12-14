extends Control

## Drag and drop, pointer capture and gestures with html_ui:
##  - inventory items drag between slots (a drop target accepts by cancelling dragover) and onto a Godot Control;
##  - the quest list reorders by dragging;
##  - the map zooms with a pinch (two touches, or a trackpad) and pans with a captured pointer.
## The same handlers serve the mouse, a touch (hold, or touch-action: none) and a gamepad (pick up, move, put down).

@onready var _page: HtmlView = $Row/Page
@onready var _equip: Control = $Row/Equip

var _map: HtmlElement
var _frame: HtmlElement
var _zoom_label: HtmlElement
var _zoom := 1.0
var _offset := Vector2.ZERO
var _panning := false
var _last := Vector2.ZERO


func _ready() -> void:
	for item in _page.query_selector_all(".item"):
		item.add_event_listener("dragstart", _on_item_dragstart)
	for slot in _page.query_selector_all(".slot"):
		slot.add_event_listener("dragover", _on_slot_dragover)
		slot.add_event_listener("drop", _on_slot_drop)
	for quest in _page.query_selector_all("#quests li"):
		quest.add_event_listener("dragstart", _on_quest_dragstart)
		quest.add_event_listener("dragover", _on_quest_dragover)
		quest.add_event_listener("drop", _on_quest_drop)
	_map = _page.get_element_by_id("map")
	_frame = _page.get_element_by_id("map-frame")
	_zoom_label = _page.get_element_by_id("zoom-label")
	_frame.add_event_listener("-godot-pinch", _on_map_pinch)
	_frame.add_event_listener("wheel", _on_map_wheel)
	_frame.add_event_listener("pointerdown", _on_map_down)
	_frame.add_event_listener("pointermove", _on_map_move)
	_frame.add_event_listener("pointerup", _on_map_up)
	_equip.equipped.connect(_on_equipped)
	if "--demo" in OS.get_cmdline_user_args():
		var demo: Node = load("res://demo.gd").new()
		add_child(demo)
		demo.run(_page)


# ---- Inventory ----

func _on_item_dragstart(event: HtmlEvent) -> void:
	var item: HtmlElement = event.target
	# The data is any Variant, a Dictionary here; a Control reads it back from the HtmlDataTransfer.
	event.data_transfer.set_data("application/x-item", {
		"name": item.get_attribute("data-name"),
		"equippable": item.get_attribute("data-equippable") == "true",
	})
	event.data_transfer.effect_allowed = "move"


func _on_slot_dragover(event: HtmlEvent) -> void:
	if event.data_transfer.has_data("application/x-item"):
		event.prevent_default()  # a target accepts a drop by cancelling dragover


func _on_slot_drop(event: HtmlEvent) -> void:
	var slot: HtmlElement = event.current_target
	var item: HtmlElement = event.data_transfer.source
	if item == null or slot == item.get_parent():
		return
	var old_slot := item.get_parent()
	var occupant := slot.get_first_child()
	if occupant != null:
		old_slot.append_child(occupant)  # swap
	slot.append_child(item)


func _on_equipped(_item: Dictionary, source: HtmlElement) -> void:
	source.remove()


# ---- Quest list ----

func _on_quest_dragstart(event: HtmlEvent) -> void:
	event.data_transfer.set_data("application/x-quest", true)
	event.data_transfer.effect_allowed = "move"


func _on_quest_dragover(event: HtmlEvent) -> void:
	if event.data_transfer.has_data("application/x-quest"):
		event.prevent_default()


func _on_quest_drop(event: HtmlEvent) -> void:
	var target: HtmlElement = event.current_target
	var dragged: HtmlElement = event.data_transfer.source
	if dragged == null or dragged.is_same(target):
		return
	# Above the middle of the row it goes before it, below the middle after it.
	if event.position.y < target.get_bounding_rect().get_center().y:
		target.get_parent().insert_before(dragged, target)
	else:
		target.get_parent().insert_before(dragged, target.get_next_sibling())


# ---- Map ----

func _apply_map() -> void:
	_map.set_style("transform", "translate(%spx, %spx) scale(%s)" % [_offset.x, _offset.y, _zoom])
	_zoom_label.text_content = "zoom %.2fx" % _zoom


func _zoom_about(center: Vector2, factor: float) -> void:
	# Keep the point under the fingers where it is: offset moves with the zoom.
	var new_zoom := clampf(_zoom * factor, 0.5, 4.0)
	var applied := new_zoom / _zoom
	_offset = center - (center - _offset) * applied
	_zoom = new_zoom
	_apply_map()


func _on_map_pinch(event: HtmlEvent) -> void:
	_zoom_about(event.position - _frame.get_bounding_rect().position, event.scale_delta)
	event.prevent_default()


func _on_map_wheel(event: HtmlEvent) -> void:
	_zoom_about(event.position - _frame.get_bounding_rect().position, 0.9 if event.delta.y > 0.0 else 1.1)
	event.prevent_default()


func _on_map_down(event: HtmlEvent) -> void:
	_panning = true
	_last = event.position
	event.current_target.set_pointer_capture(event.pointer_id)  # moves go to the map even outside it


func _on_map_move(event: HtmlEvent) -> void:
	if _panning and event.buttons != 0:
		_offset += event.position - _last
		_last = event.position
		_apply_map()


func _on_map_up(_event: HtmlEvent) -> void:
	_panning = false
