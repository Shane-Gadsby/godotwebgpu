extends "res://screens/base.gd"
# Menus nested deep (task 627): a page the flat screens cannot see. On the left a stack of 40 panels one inside the other (a settings
# screen built from groups of groups), on the right a menu written row, card, row, six levels down (HtmlView: display: flex with a block
# between each level; Control: HBoxContainer and PanelContainer nested). The innermost value of each changes every frame, with a width
# that changes with it, so the change has to climb out of the nest. A cost that doubles with each level (the nested flex of task 621) or
# that follows the depth of the page shows in the update time here and nowhere else.

const DEPTH := 40
const LEVELS := 6

var deep_l: Label
var flex_l: Label
var e_deep: HtmlElement
var e_flex: HtmlElement

func screen_name() -> String:
	return "deep_nesting"

func _value(p_frame: int) -> String:
	return "%d" % (p_frame * 7919 % (10 ** (1 + p_frame % 5)))

func _plain_label(p_text: String, p_size: int, p_color: Color) -> Label:
	var l := Label.new()
	l.text = p_text
	l.add_theme_font_size_override("font_size", p_size)
	l.add_theme_color_override("font_color", p_color)
	return l

func build_control(p_root: Control) -> void:
	background(p_root)
	theme_ = make_theme()
	p_root.theme = theme_
	var parent: Control = p_root
	var inner := flat(PANEL, 2, BORDER, 1, Vector4(2, 2, 2, 2))
	for i in DEPTH:
		var p := PanelContainer.new()
		p.add_theme_stylebox_override("panel", inner)
		if i == 0:
			p.position = Vector2(40, 40)
		parent.add_child(p)
		parent = p
	deep_l = label(parent, "0", 24, ACCENT)
	# Row, card, row, six levels: an HBoxContainer of two cards, the first holding the next level.
	var leaf := _plain_label("0", 24, ACCENT)
	flex_l = leaf
	var inner_node: Control = leaf
	for i in LEVELS:
		var row := HBoxContainer.new()
		var card := PanelContainer.new()
		card.add_theme_stylebox_override("panel", flat(PANEL, 4, BORDER, 1, Vector4(6, 6, 6, 6)))
		card.add_child(inner_node)
		row.add_child(card)
		var side := PanelContainer.new()
		side.add_theme_stylebox_override("panel", flat(SLOT, 4, BORDER, 1, Vector4(6, 6, 6, 6)))
		side.add_child(_plain_label("b", 16, MUTED))
		row.add_child(side)
		inner_node = row
	inner_node.position = Vector2(900, 40)
	p_root.add_child(inner_node)

func build_html(p_root: Control) -> void:
	var css := """
	.nest { padding: 2px; background: #1d2330; border: 1px solid #333c52; border-radius: 2px; }
	#deep { position: absolute; left: 40px; top: 40px; }
	#flex { position: absolute; left: 900px; top: 40px; }
	.row { display: flex; }
	.card { padding: 6px; background: #1d2330; border: 1px solid #333c52; border-radius: 4px; }
	.side { padding: 6px; background: #2b3243; border: 1px solid #333c52; border-radius: 4px; font-size: 16px; color: #8a93a8; }
	.v { font-size: 24px; color: #ffb000; }
	"""
	var deep := "<span class='v' id='dv'>0</span>"
	for i in DEPTH:
		deep = "<div class='nest'>%s</div>" % deep
	var flex := "<span class='v' id='fv'>0</span>"
	for i in LEVELS:
		flex = "<div class='row'><div class='card'>%s</div><div class='side'>b</div></div>" % flex
	make_view(p_root, css, "<div id='deep'>%s</div><div id='flex'>%s</div>" % [deep, flex])
	e_deep = view.get_element_by_id("dv")
	e_flex = view.get_element_by_id("fv")
	click_element = e_flex
	click_element.add_event_listener("click", func(): clicked.emit())

func step(p_impl: String, p_frame: int, _delta: float) -> void:
	var v := _value(p_frame)
	if p_impl == "control":
		deep_l.text = v
		flex_l.text = v
		return
	e_deep.text_content = v
	e_flex.text_content = v
