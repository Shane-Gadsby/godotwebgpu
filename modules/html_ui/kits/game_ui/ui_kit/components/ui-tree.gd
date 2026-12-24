extends HtmlComponent
## <ui-tree>: a tree with columns, for lists too long to draw whole. It is the ARIA treegrid pattern on a bind:virtual list, so it builds only the
## rows in view, however many nodes there are, and a screen reader is told the real position, level and size of each row.
##
##   <ui-tree label="Inventory" bind:attr.nodes="items" bind:attr.columns="columns" checkboxes multiple></ui-tree>
##
## `nodes` is an Array of Dictionaries: {"id": 1, "name": "Weapons", "weight": 4, "children": [...], "expanded": true, "checked": false}.
## `id` should be unique (a node with none is given one); `children` and `expanded` are the node's own keys, and so is `checked`, which the
## tree writes. `columns` is an Array of Dictionaries: {"key": "name", "title": "Name", "width": 240, "min_width": 48, "editable": true,
## "sortable": true, "resizable": true}; the cell of a column shows str(node[key]), and the first column carries the twisty, indent and check box.
## With no columns there is one, "name". The header shows when a column has a title.
##
## Keyboard (the ARIA treegrid pattern): Up and Down move, Right opens a closed node or steps into it, Left closes an open node or steps out to its
## parent, Home and End, Page Up and Page Down, Enter activates, Space selects (or checks, with check boxes), F2 edits, `*` opens the siblings, letters
## jump to a node by name; with `multiple` Shift+arrows extends the selection, Ctrl+arrows moves without selecting, Ctrl+A selects all. Up from the first
## row goes to the header (Left and Right, Enter sorts, Ctrl+Left and Ctrl+Right resize, Down comes back).
##
## It is as tall as the element makes it (`ui-tree { height: 20rem }`), and a row is 32 px. Changing `nodes` or `columns` in place needs refresh().

signal selection_changed(ids: Array)
signal activated(id: Variant)
signal toggled(id: Variant, expanded: bool)
signal edited(id: Variant, key: String, old_value: Variant, new_value: Variant)
signal checked(id: Variant, state: int)
signal sorted(key: String, ascending: bool)
signal column_resized(key: String, width: float)

const ROW_HEIGHT := 32.0
const DEFAULT_WIDTH := 120.0
const FIRST_WIDTH := 240.0
const MIN_WIDTH := 40.0
const TYPE_AHEAD_MS := 800

@export var nodes: Array = []:
	set(value):
		nodes = value
		if _started:
			refresh()
@export var columns: Array = [{"key": "name"}]:
	set(value):
		columns = value if not value.is_empty() else [{"key": "name"}]
		if _started:
			_columns_changed()
## The accessible name of the tree.
@export var label := ""
## A check box in the first column. A node's `checked` is true or false; one with children shows what its children are (all, some, none).
@export var checkboxes := false
## More than one node may be selected.
@export var multiple := false
## A click on a column's title sorts by it (the column's own "sortable": false stops it).
@export var sortable := true
## A column's edge can be dragged (the column's own "resizable": false stops it).
@export var resizable := true

## The rows in view's data: one Dictionary a visible node, {"id", "node", "level", "pos", "size", "expandable", "expanded"}.
var rows: Array = []
## The selected ids (id -> true).
var selected := {}
## The id of the node that has the keyboard (null when there are no nodes).
var active: Variant = null
var edit_id: Variant = null
var edit_key := ""
## Whether the active node's row is built now. The body takes the tab stop when it is not, so Tab can still reach the tree.
var active_built := true

var _started := false
var _by_id := {} # id -> node
var _parent := {} # id -> parent node (null for a root)
var _row_of := {} # id -> index in rows
var _widths: Array[float] = []
var _check_cache := {}
var _sort_key := ""
var _sort_ascending := true
var _order_cache := {}
var _anchor: Variant = null
var _auto_id := 0
var _ids_made := false
var _grip_column := -1
var _grip_x := 0.0
var _grip_width := 0.0
var _typed := ""
var _typed_at := 0
var _edit_done := false


func _ready(_host_element: HtmlElement) -> void:
	_started = true
	_columns_changed()
	refresh()
	_name_the_grid()


func _attribute_changed(name: String, _old: String, _new: String) -> void:
	if _started:
		if name == "label":
			_name_the_grid()
		host.notify_changed("")


func _name_the_grid() -> void:
	var grid := host.query_selector(".ui-tree-grid")
	if grid:
		if label.is_empty():
			grid.remove_attribute("aria-label")
		else:
			grid.set_attribute("aria-label", tr(label))


# ---------------------------------------------------------------------------------------------------------------------
# What the page reads


func row_count() -> int:
	return rows.size() + (1 if show_header() else 0)


func row_offset() -> int:
	return 2 if show_header() else 1


func show_header() -> bool:
	for column in columns:
		if column.get("title", "") != "":
			return true
	return false


## Ids may be of any one type; `==` in a binding would fail on an int against a String, a method does not.
func row_tab(id: Variant) -> String:
	return "0" if active != null and typeof(id) == typeof(active) and id == active else "-1"


func is_editing(id: Variant, key: String) -> bool:
	return edit_id != null and typeof(id) == typeof(edit_id) and id == edit_id and key == edit_key


func cell_text(node: Dictionary, key: String) -> String:
	return str(node.get(key, ""))


func expanded_attr(row: Dictionary) -> Variant:
	if not row.expandable:
		return null
	return "true" if row.expanded else "false"


func sort_of(key: String) -> Variant:
	if key != _sort_key:
		return null
	return "ascending" if _sort_ascending else "descending"


func sort_mark(key: String) -> String:
	if key != _sort_key:
		return ""
	return "\u25B2" if _sort_ascending else "\u25BC"


## 0 unchecked, 1 checked, 2 mixed. A node with children shows what they are.
func check_state(node: Dictionary) -> int:
	var id: Variant = node["id"]
	if _check_cache.has(id):
		return _check_cache[id]
	var state := 0
	var kids: Array = node.get("children", [])
	if kids.is_empty():
		state = 1 if node.get("checked", false) else 0
	else:
		var on := 0
		var mixed := false
		for kid in kids:
			var s := check_state(kid)
			if s == 1:
				on += 1
			elif s == 2:
				mixed = true
		state = 1 if on == kids.size() else (2 if (on > 0 or mixed) else 0)
	_check_cache[id] = state
	return state


func check_attr(node: Dictionary) -> String:
	return ["false", "true", "mixed"][check_state(node)]


# ---------------------------------------------------------------------------------------------------------------------
# Public


## Reads `nodes` again: after an insert, a remove, an edit made to the data from outside.
func refresh() -> void:
	_index()
	_check_cache.clear()
	_order_cache.clear()
	for id in selected.keys():
		if not _by_id.has(id):
			selected.erase(id)
	_update(true)


func get_node_data(id: Variant) -> Dictionary:
	return _by_id.get(id, {})


func get_selected() -> Array:
	return selected.keys()


func is_expanded(id: Variant) -> bool:
	var node: Dictionary = _by_id.get(id, {})
	return node.get("expanded", false) and not node.get("children", []).is_empty()


func expand(id: Variant) -> void:
	_set_expanded(id, true)


func collapse(id: Variant) -> void:
	_set_expanded(id, false)


func toggle(id: Variant) -> void:
	_set_expanded(id, not is_expanded(id))


func expand_all() -> void:
	for id in _by_id:
		var node: Dictionary = _by_id[id]
		if not node.get("children", []).is_empty():
			node["expanded"] = true
	_data_changed()
	_update(true)


func collapse_all() -> void:
	for id in _by_id:
		_by_id[id]["expanded"] = false
	_data_changed()
	if active != null:
		var root: Variant = _root_of(active)
		if root != null:
			active = root
	_update(true)


## Selects a node (opening its ancestors and scrolling to it); `extend` adds it to the selection when `multiple`.
func select(id: Variant, extend := false) -> void:
	if not _by_id.has(id):
		return
	_show(id)
	if not (extend and multiple):
		selected.clear()
	selected[id] = true
	_anchor = id
	active = id
	_selection_changed()
	_scroll_to(id)


func scroll_to_node(id: Variant) -> void:
	_show(id)
	_scroll_to(id)


## Moves the keyboard (and the focus) to a node.
func focus_node(id: Variant) -> void:
	if not _by_id.has(id):
		return
	_show(id)
	_focus_row(id)


func set_checked(id: Variant, value: bool) -> void:
	var node: Dictionary = _by_id.get(id, {})
	if node.is_empty():
		return
	_set_checked_deep(node, value)
	_data_changed()
	_check_cache.clear()
	checked.emit(id, check_state(node))
	_fire("check")
	host.notify_changed("")


func sort_by(key: String, ascending := true) -> void:
	_sort_key = key
	_sort_ascending = ascending
	_order_cache.clear()
	_update(true)
	sorted.emit(key, ascending)
	_fire("sort")


func clear_sort() -> void:
	sort_by("")


## Starts editing a cell (a column that says "editable": true). Enter keeps the text, Escape drops it.
func begin_edit(id: Variant, key: String) -> bool:
	if not _by_id.has(id) or edit_id != null:
		return false
	var column := _column(key)
	if column.is_empty() or not column.get("editable", false):
		return false
	_show(id)
	active = id
	edit_id = id
	edit_key = key
	_edit_done = false
	host.notify_changed("")
	_scroll_to(id, false)
	var input := _edit_input()
	if input:
		input.set_attribute("aria-label", tr(str(column.get("title", key))))
		input.value = str(_by_id[id].get(key, ""))
		input.focus()
		input.set_selection_range(0, input.value.length())
	return true


func commit_edit() -> void:
	_finish_edit(true)


func cancel_edit() -> void:
	_finish_edit(false)


func get_column_width(index: int) -> float:
	return _widths[index] if index >= 0 and index < _widths.size() else 0.0


func set_column_width(index: int, width: float) -> void:
	if index < 0 or index >= _widths.size():
		return
	var minimum := float(columns[index].get("min_width", MIN_WIDTH))
	_widths[index] = maxf(width, minimum)
	_apply_widths()


# ---------------------------------------------------------------------------------------------------------------------
# Data


## The component writes into the nodes the game handed it (`expanded`, `checked`, an edited cell, an `id` it makes up). The page
## that bound `nodes` is told, so its other bindings (a count of checked items, a saved layout) see the change, and the debug
## build's check for a change nobody announced stays quiet. Games need to do nothing.
func _data_changed() -> void:
	host.notify_bound_changed("nodes")


func _index() -> void:
	_by_id.clear()
	_parent.clear()
	_ids_made = false
	_index_list(nodes, null)
	if _ids_made:
		_data_changed()


func _index_list(list: Array, parent: Variant) -> void:
	for node in list:
		if not node.has("id"):
			_auto_id -= 1
			node["id"] = _auto_id
			_ids_made = true
		_by_id[node["id"]] = node
		_parent[node["id"]] = parent
		_index_list(node.get("children", []), node)


func _ordered(list: Array, owner: Variant) -> Array:
	if _sort_key.is_empty():
		return list
	var cache_key: Variant = owner if owner != null else "<root>"
	if _order_cache.has(cache_key):
		return _order_cache[cache_key]
	var copy := list.duplicate()
	var key := _sort_key
	var up := _sort_ascending
	copy.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		var x: Variant = a.get(key, "")
		var y: Variant = b.get(key, "")
		var below: bool
		if (x is int or x is float) and (y is int or y is float):
			below = x < y
		else:
			below = str(x).naturalnocasecmp_to(str(y)) < 0
		return below if up else (not below and x != y))
	_order_cache[cache_key] = copy
	return copy


func _flatten() -> void:
	rows = []
	_row_of.clear()
	_walk(nodes, null, 0)
	for i in rows.size():
		_row_of[rows[i].id] = i


func _walk(list: Array, owner: Variant, level: int) -> void:
	var ordered := _ordered(list, owner)
	var size := ordered.size()
	for i in size:
		var node: Dictionary = ordered[i]
		var kids: Array = node.get("children", [])
		var expandable := not kids.is_empty()
		var open: bool = expandable and node.get("expanded", false)
		rows.append({"id": node["id"], "node": node, "level": level, "pos": i + 1, "size": size, "expandable": expandable, "expanded": open})
		if open:
			_walk(kids, node["id"], level + 1)


func _update(list_changed: bool) -> void:
	if list_changed:
		_flatten()
		if active == null or not _row_of.has(active):
			active = _visible_ancestor(active) if active != null else null
			if active == null and not rows.is_empty():
				active = rows[0].id
		host.notify_list_changed("rows")
	host.notify_changed("")
	_sync_scroll()


func _visible_ancestor(id: Variant) -> Variant:
	var node: Variant = _parent.get(id, null)
	while node != null:
		if _row_of.has(node["id"]):
			return node["id"]
		node = _parent.get(node["id"], null)
	return null


func _root_of(id: Variant) -> Variant:
	var current: Variant = id
	var node: Variant = _parent.get(current, null)
	while node != null:
		current = node["id"]
		node = _parent.get(current, null)
	return current


func _set_expanded(id: Variant, open: bool) -> void:
	var node: Dictionary = _by_id.get(id, {})
	if node.is_empty() or node.get("children", []).is_empty() or bool(node.get("expanded", false)) == open:
		return
	node["expanded"] = open
	_data_changed()
	_update(true)
	toggled.emit(id, open)
	_fire("toggle")


## Opens the ancestors of a node so that it has a row.
func _show(id: Variant) -> void:
	var changed := false
	var node: Variant = _parent.get(id, null)
	while node != null:
		if not node.get("expanded", false):
			node["expanded"] = true
			changed = true
		node = _parent.get(node["id"], null)
	if changed:
		_data_changed()
		_update(true)


func _set_checked_deep(node: Dictionary, value: bool) -> void:
	node["checked"] = value
	for kid in node.get("children", []):
		_set_checked_deep(kid, value)


func _column(key: String) -> Dictionary:
	for column in columns:
		if column.get("key", "") == key:
			return column
	return {}


func _fire(type: String) -> void:
	host.dispatch_event(HtmlEvent.create(type, true))


func _selection_changed() -> void:
	host.notify_changed("selected")
	host.notify_changed("")
	selection_changed.emit(selected.keys())
	_fire("select")


# ---------------------------------------------------------------------------------------------------------------------
# Columns


func _columns_changed() -> void:
	_widths.clear()
	for i in columns.size():
		_widths.append(float(columns[i].get("width", FIRST_WIDTH if i == 0 else DEFAULT_WIDTH)))
	_apply_widths()
	if not _sort_key.is_empty() and _column(_sort_key).is_empty():
		_sort_key = ""
	if _started:
		host.notify_changed("")


func _apply_widths() -> void:
	var parts: PackedStringArray = []
	var total := 0.0
	for i in _widths.size():
		total += _widths[i]
		if i == _widths.size() - 1:
			parts.append("minmax(%dpx, 1fr)" % roundi(_widths[i]))
		else:
			parts.append("%dpx" % roundi(_widths[i]))
	host.set_style("--tree-cols", " ".join(parts))
	host.set_style("--tree-min", "%dpx" % roundi(total))


func header_click(index: int) -> void:
	if index < 0 or index >= columns.size():
		return
	var column: Dictionary = columns[index]
	if not (sortable and column.get("sortable", true)):
		return
	var key: String = column["key"]
	if _sort_key != key:
		sort_by(key, true)
	elif _sort_ascending:
		sort_by(key, false)
	else:
		clear_sort()


func grip_down(index: int, event: HtmlEvent) -> void:
	_grip_column = index
	_grip_x = event.position.x
	_grip_width = _widths[index]
	event.current_target.set_pointer_capture(event.pointer_id)
	event.stop_propagation()


func grip_move(index: int, event: HtmlEvent) -> void:
	if _grip_column != index:
		return
	set_column_width(index, _grip_width + event.position.x - _grip_x)


func grip_up(index: int, event: HtmlEvent) -> void:
	if _grip_column != index:
		return
	_grip_column = -1
	event.current_target.release_pointer_capture(event.pointer_id)
	column_resized.emit(columns[index]["key"], _widths[index])
	_fire("resize")


func grip_click(event: HtmlEvent) -> void:
	event.stop_propagation() # the click that ends a drag is not a click on the title


func grip_reset(index: int) -> void:
	set_column_width(index, float(columns[index].get("width", FIRST_WIDTH if index == 0 else DEFAULT_WIDTH)))
	column_resized.emit(columns[index]["key"], _widths[index])
	_fire("resize")


# ---------------------------------------------------------------------------------------------------------------------
# Pointer


func row_click(id: Variant, event: HtmlEvent) -> void:
	if edit_id != null:
		return
	active = id
	if multiple and (event.ctrl_key or event.meta_key):
		if selected.has(id):
			selected.erase(id)
		else:
			selected[id] = true
		_anchor = id
	elif multiple and event.shift_key and _anchor != null:
		_select_range(_anchor, id)
	else:
		selected.clear()
		selected[id] = true
		_anchor = id
	_selection_changed()


func row_double_click(id: Variant, event: HtmlEvent) -> void:
	if edit_id != null:
		return
	var cell := event.target.closest(".ui-tree-cell") if event.target else null
	if cell and begin_edit(id, cell.get_attribute("data-key")):
		return
	activated.emit(id)
	_fire("activate")
	toggle(id)


func twisty_click(id: Variant, event: HtmlEvent) -> void:
	event.stop_propagation()
	active = id
	toggle(id)
	_focus_row(id)


func check_click(id: Variant, event: HtmlEvent) -> void:
	event.stop_propagation()
	active = id
	_toggle_check(id)
	_focus_row(id)


func stop(event: HtmlEvent) -> void:
	event.stop_propagation()


func _toggle_check(id: Variant) -> void:
	var node: Dictionary = _by_id.get(id, {})
	if node.is_empty():
		return
	set_checked(id, check_state(node) != 1)


func _select_range(from: Variant, to: Variant) -> void:
	if not (_row_of.has(from) and _row_of.has(to)):
		return
	var a: int = _row_of[from]
	var b: int = _row_of[to]
	selected.clear()
	for i in range(mini(a, b), maxi(a, b) + 1):
		selected[rows[i].id] = true


# ---------------------------------------------------------------------------------------------------------------------
# Keyboard


func key(event: HtmlEvent) -> void:
	if edit_id != null:
		return # the field has its own keys
	var header_cell := event.target.closest(".ui-tree-hcell") if event.target else null
	if header_cell:
		_header_key(event, int(header_cell.get_attribute("data-col")))
		return
	var pressed := " " if event.code == "Space" else event.key
	if event.ctrl_key and event.code == "KeyA":
		pressed = "ctrl-a"
	_navigate(pressed, event)


## The pad: the D-pad is the arrow keys, and accept selects the row (and activates one that is selected already). A handler for an action takes
## the key that made it, so the arrow keys and Space and Enter arrive here too.
func pad(name: String, event: HtmlEvent) -> void:
	if edit_id != null:
		return
	if name == "accept" and event.input_event is InputEventKey:
		# The keyboard's accept keys arrive as the action: Space and Enter keep their own meaning, which is the one a row's key has.
		name = " " if event.input_event.keycode == KEY_SPACE else "Enter"
	_navigate(name, event)


func focus_in(event: HtmlEvent) -> void:
	var row := event.target.closest(".ui-tree-row") if event.target else null
	if row == null or edit_id != null:
		return
	var index := int(row.get_attribute("data-index"))
	if index >= 0 and index < rows.size() and rows[index].id != active:
		active = rows[index].id # the focus moved some other way (a click, the pad's spatial move)
		host.notify_changed("")


func _navigate(pressed: String, event: HtmlEvent) -> void:
	if rows.is_empty():
		return
	if active == null or not _row_of.has(active):
		active = rows[0].id
	var index: int = _row_of[active]
	var extend := multiple and event.shift_key
	var move := multiple and event.ctrl_key
	var target := -1
	match pressed:
		"ArrowDown":
			target = mini(index + 1, rows.size() - 1)
		"ArrowUp":
			if index == 0 and show_header():
				_focus_header(0)
				event.prevent_default()
				return
			target = maxi(index - 1, 0)
		"Home":
			target = 0
		"End":
			target = rows.size() - 1
		"PageDown":
			target = mini(index + _page_rows(), rows.size() - 1)
		"PageUp":
			target = maxi(index - _page_rows(), 0)
		"ArrowRight":
			var row: Dictionary = rows[index]
			if row.expandable and not row.expanded:
				expand(active)
				_focus_row(active)
			elif row.expandable and row.expanded:
				target = index + 1
			else:
				event.prevent_default() # the pad's Right would move the focus out of the tree
				return
		"ArrowLeft":
			var row: Dictionary = rows[index]
			if row.expandable and row.expanded:
				collapse(active)
				_focus_row(active)
			else:
				var parent: Variant = _parent.get(active, null)
				if parent == null:
					event.prevent_default()
					return
				target = _row_of.get(parent["id"], -1)
				if target < 0:
					return
		"Enter":
			activated.emit(active)
			_fire("activate")
		"accept":
			if selected.has(active) and selected.size() == 1:
				activated.emit(active)
				_fire("activate")
			else:
				selected.clear()
				selected[active] = true
				_anchor = active
				_selection_changed()
		" ":
			if checkboxes:
				_toggle_check(active)
			elif multiple and event.ctrl_key:
				if selected.has(active):
					selected.erase(active)
				else:
					selected[active] = true
				_anchor = active
				_selection_changed()
			else:
				selected.clear()
				selected[active] = true
				_anchor = active
				_selection_changed()
		"F2":
			for column in columns:
				if column.get("editable", false):
					begin_edit(active, column["key"])
					break
		"*":
			var siblings: Array = _parent[active].get("children", []) if _parent.get(active, null) != null else nodes
			for sibling in siblings:
				if not sibling.get("children", []).is_empty():
					sibling["expanded"] = true
			_data_changed()
			_update(true)
		"ctrl-a":
			if multiple:
				selected.clear()
				for row in rows:
					selected[row.id] = true
				_selection_changed()
		_:
			if pressed.length() == 1 and not event.ctrl_key and not event.alt_key and not event.meta_key:
				_type_ahead(pressed)
				event.prevent_default()
			return
	event.prevent_default()
	if target >= 0:
		var id: Variant = rows[target].id
		if extend:
			_select_range(_anchor if _anchor != null else active, id)
			_selection_changed()
		elif not move:
			selected.clear()
			selected[id] = true
			_anchor = id
			_selection_changed()
		active = id
		_focus_row(id)


func _page_rows() -> int:
	var body := _body()
	return maxi(1, int(body.get_client_size().y / ROW_HEIGHT) - 1) if body else 10


func _type_ahead(letter: String) -> void:
	var now := Time.get_ticks_msec()
	if now - _typed_at > TYPE_AHEAD_MS:
		_typed = ""
	_typed_at = now
	_typed += letter.to_lower()
	var first_key: String = columns[0]["key"]
	var start: int = _row_of.get(active, 0)
	var wanted := _typed
	if _typed.length() == 1 or _typed == _typed[0].repeat(_typed.length()):
		wanted = _typed[0]
		start += 1 # one letter, or the same one again and again: the next node that starts with it. More letters narrow the same node.
	for step in rows.size():
		var i := (start + step) % rows.size()
		if str(rows[i].node.get(first_key, "")).to_lower().begins_with(wanted):
			selected.clear()
			selected[rows[i].id] = true
			_anchor = rows[i].id
			_selection_changed()
			active = rows[i].id
			_focus_row(rows[i].id)
			return


func _header_key(event: HtmlEvent, column: int) -> void:
	match " " if event.code == "Space" else event.key:
		"ArrowLeft":
			if event.ctrl_key:
				set_column_width(column, _widths[column] - 16.0)
			else:
				_focus_header(maxi(column - 1, 0))
		"ArrowRight":
			if event.ctrl_key:
				set_column_width(column, _widths[column] + 16.0)
			else:
				_focus_header(mini(column + 1, columns.size() - 1))
		"Home":
			_focus_header(0)
		"End":
			_focus_header(columns.size() - 1)
		"Enter", " ":
			header_click(column)
			_focus_header(column)
		"ArrowDown":
			if active != null:
				_focus_row(active)
		_:
			return
	event.prevent_default()


func _focus_header(column: int) -> void:
	var cells := host.query_selector_all(".ui-tree-hcell")
	if column >= 0 and column < cells.size():
		cells[column].focus()


# ---------------------------------------------------------------------------------------------------------------------
# Focus and scrolling


func _body() -> HtmlElement:
	return host.query_selector(".ui-tree-body")


func _scroll_to(id: Variant, notify := true) -> void:
	var body := _body()
	if body == null or not _row_of.has(id):
		return
	body.scroll_to_index(_row_of[id], "nearest")
	if notify:
		host.notify_changed("")


func _focus_row(id: Variant) -> void:
	if not _row_of.has(id):
		return
	active = id
	host.notify_changed("")
	var body := _body()
	if body == null:
		return
	body.scroll_to_index(_row_of[id], "nearest")
	host.get_bounding_rect() # runs the update that gives the row its new tabindex
	var row := body.get_virtual_row(_row_of[id])
	if row:
		row.focus()
	_sync_scroll()


func body_focus(event: HtmlEvent) -> void:
	if event.target == event.current_target and active != null:
		_focus_row(active)


func scrolled() -> void:
	_sync_scroll()


## The header follows the body sideways and keeps clear of its scroll bar; the body takes the tab stop while the active row is not built.
func _sync_scroll() -> void:
	var body := _body()
	var head := host.query_selector(".ui-tree-head")
	if body == null:
		return
	if head:
		head.set_style("transform", "translateX(%dpx)" % -roundi(body.get_scroll_position().x))
		var bar := body.get_bounding_rect().size.x - body.get_client_size().x
		head.set_style("padding-right", "%dpx" % roundi(maxf(bar, 0.0)))
	var range := body.get_virtual_range()
	var built: bool = active != null and _row_of.has(active) and _row_of[active] >= range.x and _row_of[active] < range.y
	if built != active_built:
		active_built = built
		host.notify_changed("active_built")


# ---------------------------------------------------------------------------------------------------------------------
# Editing


func _edit_input() -> HtmlElement:
	host.get_bounding_rect() # runs the update that makes the field
	var body := _body()
	if body == null or not _row_of.has(edit_id):
		return null
	var row := body.get_virtual_row(_row_of[edit_id])
	return row.query_selector(".ui-tree-edit") if row else null


func edit_key_down(event: HtmlEvent) -> void:
	match event.key:
		"Enter":
			event.stop_propagation()
			_finish_edit(true)
		"Escape":
			event.stop_propagation()
			_finish_edit(false)
		_:
			event.stop_propagation() # a letter typed in the field is not a jump to a node


func edit_blur() -> void:
	_finish_edit(true)


func _finish_edit(keep: bool) -> void:
	if edit_id == null or _edit_done:
		return
	_edit_done = true
	var id: Variant = edit_id
	var key := edit_key
	var input := _edit_input()
	var text := input.value if input else ""
	edit_id = null
	edit_key = ""
	if keep and input and _by_id.has(id):
		var node: Dictionary = _by_id[id]
		var old: Variant = node.get(key, "")
		var value: Variant = text
		if old is int:
			value = text.to_int() if text.is_valid_int() else old
		elif old is float:
			value = text.to_float() if text.is_valid_float() else old
		if value != old:
			node[key] = value
			_data_changed()
			if key == _sort_key:
				_order_cache.clear()
				_update(true)
			edited.emit(id, key, old, value)
			_fire("edit")
	host.notify_changed("")
	_focus_row(id)
