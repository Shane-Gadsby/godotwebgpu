extends "res://screens/base.gd"

# A tooltip storm: 300 cells and a pointer that moves to the next cell every frame (a snake path), so every frame one cell
# loses hover and one gains it and its tooltip shows. HtmlView: pure CSS (:hover .tip { display: block }). Control: mouse_entered
# and mouse_exited signals driving one shared tooltip panel (the usual script approach; the engine's tooltip has a delay and a
# window of its own).

const COLS := 20
const ROWS := 15
const CELL := Vector2(88, 56)
const ORIGIN := Vector2(40, 60)
const PITCH := Vector2(92, 66)

var cells: Array[Panel] = []
var tip: PanelContainer
var tip_title: Label
var tip_body: Label
var normal: StyleBoxFlat
var hover: StyleBoxFlat
var e_cells: Array[HtmlElement] = []
var selected := -1

func screen_name() -> String:
	return "tooltips"

func _cell_pos(p_i: int) -> Vector2:
	return ORIGIN + Vector2((p_i % COLS) * PITCH.x, (p_i / COLS) * PITCH.y)

# The snake: row by row, left to right then right to left.
func _snake(p_k: int) -> int:
	var n := p_k % (COLS * ROWS)
	var r := n / COLS
	var c := n % COLS
	return r * COLS + (c if r % 2 == 0 else COLS - 1 - c)

func build_control(p_root: Control) -> void:
	background(p_root)
	theme_ = make_theme()
	p_root.theme = theme_
	normal = flat(SLOT, 6, BORDER, 1)
	hover = flat(SLOT_HOVER, 6, ACCENT, 1)
	for i in COLS * ROWS:
		var c := Panel.new()
		c.position = _cell_pos(i)
		c.size = CELL
		c.add_theme_stylebox_override("panel", normal)
		label(c, "A%d" % i, 18, TEXT, Vector2(12, 14)).mouse_filter = Control.MOUSE_FILTER_IGNORE
		c.mouse_entered.connect(_enter.bind(i))
		c.mouse_exited.connect(_exit.bind(i))
		c.gui_input.connect(_cell_input.bind(i))
		p_root.add_child(c)
		cells.append(c)
	click_control = cells[0]
	tip = PanelContainer.new()
	tip.visible = false
	tip.z_index = 5
	tip.mouse_filter = Control.MOUSE_FILTER_IGNORE
	tip.add_theme_stylebox_override("panel", flat(Color.BLACK, 4, ACCENT, 1, Vector4(8, 6, 8, 6)))
	var v := VBoxContainer.new()
	v.mouse_filter = Control.MOUSE_FILTER_IGNORE
	tip.add_child(v)
	tip_title = label(v, "", 16, ACCENT)
	tip_body = label(v, "", 14, MUTED)
	p_root.add_child(tip)

func _enter(p_i: int) -> void:
	cells[p_i].add_theme_stylebox_override("panel", hover)
	tip_title.text = "Item A%d" % p_i
	tip_body.text = "Damage %d  Weight %d  Value %dg" % [p_i % 40, p_i % 9, p_i * 3]
	tip.position = _cell_pos(p_i) + Vector2(CELL.x + 4, 0)
	tip.size = Vector2.ZERO
	tip.visible = true

func _exit(p_i: int) -> void:
	cells[p_i].add_theme_stylebox_override("panel", normal)
	tip.visible = false

func _cell_input(p_event: InputEvent, p_i: int) -> void:
	if p_i == 0 and p_event is InputEventMouseButton and not p_event.pressed and p_event.button_index == MOUSE_BUTTON_LEFT:
		clicked.emit()

func build_html(p_root: Control) -> void:
	var css := """
	#grid { display: grid; grid-template-columns: repeat(20, 88px); grid-auto-rows: 56px; gap: 10px 4px; margin: 60px 0 0 40px; }
	.cell { width: 88px; height: 56px; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; padding: 14px 12px; font-size: 18px; }
	.cell:hover { background: #3a4560; border-color: #ffb000; }
	.tip { display: none; position: absolute; margin: -14px 0 0 80px; z-index: 5; padding: 6px 8px; background: #000; border: 1px solid #ffb000; border-radius: 4px; width: 230px; }
	.cell:hover .tip { display: block; }
	.tip b { display: block; font-size: 16px; font-weight: normal; color: #ffb000; }
	.tip span { display: block; font-size: 14px; color: #8a93a8; }
	"""
	var h := "<div id='grid'>"
	for i in COLS * ROWS:
		h += "<div class='cell' id='c%d'>A%d<div class='tip'><b>Item A%d</b><span>Damage %d  Weight %d  Value %dg</span></div></div>" % [
			i, i, i, i % 40, i % 9, i * 3]
	h += "</div>"
	make_view(p_root, css, h)
	click_element = view.get_element_by_id("c0")
	click_element.add_event_listener("click", func(): clicked.emit())

func step(_impl: String, p_frame: int, _delta: float) -> void:
	var i := _snake(p_frame)
	var pos := _cell_pos(i) + CELL * 0.5
	inject_motion(pos, Vector2(PITCH.x, 0))
