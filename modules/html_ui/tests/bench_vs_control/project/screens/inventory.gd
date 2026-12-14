extends "res://screens/base.gd"
# A 500 slot inventory grid: each slot has a border by rarity, an icon and a count. Five counts change per frame and the
# highlighted slot moves.

const SLOTS := 500
const COLS := 36
const RARITY_BORDER := [Color(0, 0, 0, 0), Color("#4a7bd0"), Color("#a35bd6"), Color("#ffb000"), Color(0, 0, 0, 0)]
const RARITY_CLASS := ["", " rare", " epic", " legendary", ""]

var styles: Array[StyleBoxFlat] = []
var sel_style: StyleBoxFlat
var slots: Array[Panel] = []
var counts: Array[Label] = []
var selected := -1
var e_slots: Array[HtmlElement] = []
var e_counts: Array[HtmlElement] = []

func screen_name() -> String:
	return "inventory"

func _icon_color(p_i: int) -> Color:
	return Color.from_hsv(fmod(p_i * 0.0618, 1.0), 0.45, 0.62)

func build_control(p_root: Control) -> void:
	background(p_root)
	for b in RARITY_BORDER:
		styles.append(flat(SLOT, 6, b if b.a > 0 else Color(0, 0, 0, 0), 2))
	sel_style = flat(Color("#4a5578"), 6, Color.WHITE, 2)
	var grid := GridContainer.new()
	grid.columns = COLS
	grid.position = Vector2(24, 24)
	grid.add_theme_constant_override("h_separation", 4)
	grid.add_theme_constant_override("v_separation", 4)
	p_root.add_child(grid)
	for i in SLOTS:
		var s := Panel.new()
		s.custom_minimum_size = Vector2(48, 48)
		s.add_theme_stylebox_override("panel", styles[i % 5])
		var icon := ColorRect.new()
		icon.color = _icon_color(i)
		icon.position = Vector2(6, 6)
		icon.size = Vector2(36, 36)
		icon.mouse_filter = Control.MOUSE_FILTER_IGNORE
		s.add_child(icon)
		var c := Label.new()
		c.text = str(1 + i % 99)
		c.add_theme_font_size_override("font_size", 11)
		c.position = Vector2(26, 28)
		c.mouse_filter = Control.MOUSE_FILTER_IGNORE
		s.add_child(c)
		if i % 17 == 0:
			# A locked slot fades as one picture, like CSS `opacity` on the HtmlView side: the panel inside a CanvasGroup
			# faded through its self_modulate (a GridContainer only lays out Controls, so a plain Control holds the group).
			var holder := Control.new()
			holder.custom_minimum_size = s.custom_minimum_size
			holder.mouse_filter = Control.MOUSE_FILTER_IGNORE
			var g := CanvasGroup.new()
			g.self_modulate.a = 0.4
			s.size = s.custom_minimum_size
			g.add_child(s)
			holder.add_child(g)
			grid.add_child(holder)
		else:
			grid.add_child(s)
		slots.append(s)
		counts.append(c)
		if i == 10:
			click_control = s
			s.gui_input.connect(_on_slot_input)
	var theme := make_theme()
	grid.theme = theme
	label(p_root, "Inventory: 500 slots", 20, ACCENT, Vector2(24, 800))
	slots[10].mouse_filter = Control.MOUSE_FILTER_STOP

func _on_slot_input(p_event: InputEvent) -> void:
	if p_event is InputEventMouseButton and not p_event.pressed and p_event.button_index == MOUSE_BUTTON_LEFT:
		_select(10)
		clicked.emit()

func _select(p_i: int) -> void:
	if selected >= 0:
		slots[selected].add_theme_stylebox_override("panel", styles[selected % 5])
	selected = p_i
	slots[p_i].add_theme_stylebox_override("panel", sel_style)

func build_html(p_root: Control) -> void:
	var css := """
	#grid { margin: 24px 0 0 24px; display: grid; grid-template-columns: repeat(36, 48px); grid-auto-rows: 48px; gap: 4px; }
	.slot { display: grid; width: 48px; height: 48px; background: #2b3243; border: 2px solid transparent; border-radius: 6px; }
	.slot.rare { border-color: #4a7bd0; }
	.slot.epic { border-color: #a35bd6; }
	.slot.legendary { border-color: #ffb000; }
	.slot.locked { opacity: 0.4; }
	.slot.sel { background: #4a5578; border-color: #ffffff; }
	.icon { grid-area: 1 / 1; margin: 4px; width: 36px; height: 36px; }
	.count { grid-area: 1 / 1; margin: 22px 0 0 22px; font-size: 11px; }
	.cap { position: absolute; left: 24px; top: 800px; font-size: 20px; color: #ffb000; }
	"""
	var h := "<div id='grid'>"
	for i in SLOTS:
		var c := _icon_color(i)
		h += "<div class='slot%s%s' id='s%d'><div class='icon' style='background:#%s'></div><span class='count' id='n%d'>%d</span></div>" % [RARITY_CLASS[i % 5], " locked" if i % 17 == 0 else "", i, c.to_html(false), i, 1 + i % 99]
	h += "</div><div class='cap'>Inventory: 500 slots</div>"
	make_view(p_root, css, h)
	for i in SLOTS:
		e_slots.append(view.get_element_by_id("s%d" % i))
		e_counts.append(view.get_element_by_id("n%d" % i))
	click_element = e_slots[10]
	click_element.add_event_listener("click", func(): _select_html(10); clicked.emit())

func _select_html(p_i: int) -> void:
	if selected >= 0:
		e_slots[selected].remove_class("sel")
	selected = p_i
	e_slots[p_i].add_class("sel")

func step(p_impl: String, p_frame: int, _delta: float) -> void:
	var sel := (p_frame * 7) % SLOTS
	if p_impl == "control":
		for k in 5:
			var i := (p_frame * 13 + k * 97) % SLOTS
			counts[i].text = str((p_frame + k) % 99 + 1)
		_select(sel)
		return
	for k in 5:
		var i := (p_frame * 13 + k * 97) % SLOTS
		e_counts[i].text_content = str((p_frame + k) % 99 + 1)
	_select_html(sel)
