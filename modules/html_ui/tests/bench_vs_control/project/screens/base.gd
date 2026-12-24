extends RefCounted
# What every benchmark screen shares: the palette, a Theme for the Control version, a page for the HtmlView version, and the
# few hooks the harness (bench.gd) calls. A screen builds the same screen twice, once from Control nodes styled by a Theme
# (build_control) and once from HTML and CSS in an HtmlView (build_html), with the same palette, fonts sizes and rectangles.

const BG := Color("#0d1017")
const PANEL := Color("#1d2330")
const SLOT := Color("#2b3243")
const SLOT_HOVER := Color("#3a4560")
const BORDER := Color("#333c52")
const TEXT := Color("#e8ecf4")
const MUTED := Color("#8a93a8")
const ACCENT := Color("#ffb000")
const HP := Color("#d03a3a")
const MANA := Color("#3a6fd0")
const SIZE := Vector2(1920, 1080)

# Emitted by the screen's click target when the scripted click arrives (the harness times it).
signal clicked

var holder: Control # The node the screen builds under (full size).
var view: HtmlView # Set by build_html().
var theme_: Theme
var click_control: Control # The click target of each version, for the harness to aim at.
var click_element: HtmlElement
var step_count := 0

func screen_name() -> String:
	return ""

func build_control(_root: Control) -> void:
	pass

func build_html(_root: Control) -> void:
	pass

# Per-frame work (a HUD's values, a list's scrolling, the mouse of a tooltip storm). p_delta is the frame time in seconds.
func step(_impl: String, _frame: int, _delta: float) -> void:
	pass

# Whether step() drives anything: a static screen is only measured idle.
func is_static() -> bool:
	return false

# Some screens have a click target in one version only: the harness skips the clicks of the other. Without this check
# click_position() calls a method on null, which a release template does not catch: it crashes.
func has_click_target(p_impl: String) -> bool:
	return click_control != null if p_impl == "control" else click_element != null

func click_position(p_impl: String) -> Vector2:
	if p_impl == "control":
		return click_control.get_global_rect().get_center()
	return click_element.get_bounding_rect().get_center()

func extra_stats(_impl: String) -> Dictionary:
	return {}

# ---- shared helpers ----

static func flat(p_color: Color, p_radius := 0, p_border := Color(0, 0, 0, 0), p_border_w := 0, p_pad := Vector4(0, 0, 0, 0)) -> StyleBoxFlat:
	var sb := StyleBoxFlat.new()
	sb.bg_color = p_color
	sb.set_corner_radius_all(p_radius)
	sb.border_color = p_border
	sb.set_border_width_all(p_border_w)
	sb.content_margin_left = p_pad.x
	sb.content_margin_top = p_pad.y
	sb.content_margin_right = p_pad.z
	sb.content_margin_bottom = p_pad.w
	sb.anti_aliasing = true
	return sb

func make_theme() -> Theme:
	var t := Theme.new()
	t.default_font_size = 16
	t.set_color("font_color", "Label", TEXT)
	t.set_stylebox("normal", "Button", flat(SLOT, 6, BORDER, 1, Vector4(16, 8, 16, 8)))
	t.set_stylebox("hover", "Button", flat(SLOT_HOVER, 6, ACCENT, 1, Vector4(16, 8, 16, 8)))
	t.set_stylebox("pressed", "Button", flat(Color("#4a5578"), 6, ACCENT, 1, Vector4(16, 8, 16, 8)))
	t.set_stylebox("focus", "Button", StyleBoxEmpty.new())
	t.set_color("font_color", "Button", TEXT)
	t.set_color("font_hover_color", "Button", TEXT)
	t.set_color("font_pressed_color", "Button", TEXT)
	t.set_stylebox("panel", "PanelContainer", flat(PANEL, 8, BORDER, 1, Vector4(12, 12, 12, 12)))
	t.set_stylebox("panel", "Panel", flat(PANEL, 8, BORDER, 1))
	t.set_stylebox("normal", "LineEdit", flat(Color("#151a24"), 4, BORDER, 1, Vector4(8, 4, 8, 4)))
	t.set_stylebox("focus", "LineEdit", flat(Color("#151a24"), 4, ACCENT, 1, Vector4(8, 4, 8, 4)))
	t.set_color("font_color", "LineEdit", TEXT)
	t.set_color("font_color", "CheckBox", TEXT)
	t.set_color("font_hover_color", "CheckBox", TEXT)
	t.set_color("font_pressed_color", "CheckBox", TEXT)
	t.set_color("font_color", "OptionButton", TEXT)
	t.set_stylebox("normal", "OptionButton", flat(SLOT, 6, BORDER, 1, Vector4(12, 6, 12, 6)))
	t.set_stylebox("hover", "OptionButton", flat(SLOT_HOVER, 6, ACCENT, 1, Vector4(12, 6, 12, 6)))
	t.set_stylebox("pressed", "OptionButton", flat(SLOT_HOVER, 6, ACCENT, 1, Vector4(12, 6, 12, 6)))
	t.set_stylebox("focus", "OptionButton", StyleBoxEmpty.new())
	t.set_stylebox("slider", "HSlider", flat(Color("#151a24"), 3, BORDER, 0, Vector4(0, 3, 0, 3)))
	t.set_stylebox("grabber_area", "HSlider", flat(ACCENT, 3))
	t.set_stylebox("grabber_area_highlight", "HSlider", flat(ACCENT, 3))
	return t

func background(p_root: Control) -> void:
	var bg := ColorRect.new()
	bg.color = BG
	bg.size = SIZE
	p_root.add_child(bg)

func label(p_parent: Node, p_text: String, p_size := 16, p_color := TEXT, p_pos := Vector2.ZERO, p_min := Vector2.ZERO, p_align := HORIZONTAL_ALIGNMENT_LEFT) -> Label:
	var l := Label.new()
	l.text = p_text
	if p_size != 16:
		l.add_theme_font_size_override("font_size", p_size)
	if p_color != TEXT:
		l.add_theme_color_override("font_color", p_color)
	l.position = p_pos
	l.custom_minimum_size = p_min
	l.horizontal_alignment = p_align
	p_parent.add_child(l)
	return l

func panel(p_parent: Node, p_pos: Vector2, p_size: Vector2, p_style: StyleBox) -> Panel:
	var p := Panel.new()
	p.position = p_pos
	p.size = p_size
	p.add_theme_stylebox_override("panel", p_style)
	p_parent.add_child(p)
	return p

func rect(p_parent: Node, p_pos: Vector2, p_size: Vector2, p_color: Color) -> ColorRect:
	var r := ColorRect.new()
	r.position = p_pos
	r.size = p_size
	r.color = p_color
	p_parent.add_child(r)
	return r

# A page in an HtmlView of the design size. p_css is added to a reset every screen shares.
func make_view(p_root: Control, p_css: String, p_body: String) -> HtmlView:
	view = HtmlView.new()
	view.size = SIZE
	view.content_minimum_size = false # The view is not in a container: skip the second layout that measures a minimum size.
	p_root.add_child(view)
	view.add_stylesheet_string("* { box-sizing: border-box; } body { margin: 0; font-size: 16px; } button, input, select { font-size: 16px; } body { color: #e8ecf4; background: #0d1017; } " + p_css)
	view.load_html_string(p_body)
	return view

# Input goes in as local viewport coordinates (push_input with p_local_coords), so the window size and the stretch do not matter.
static var vp: Viewport

static func inject_motion(p_pos: Vector2, p_relative := Vector2.ZERO) -> void:
	var e := InputEventMouseMotion.new()
	e.position = p_pos
	e.global_position = p_pos
	e.relative = p_relative
	vp.push_input(e, true)

static func inject_wheel(p_pos: Vector2, p_button: int) -> void:
	var e := InputEventMouseButton.new()
	e.position = p_pos
	e.global_position = p_pos
	e.button_index = p_button
	e.pressed = true
	e.factor = 1.0
	vp.push_input(e, true)
	var up := e.duplicate() as InputEventMouseButton
	up.pressed = false
	vp.push_input(up, true)
