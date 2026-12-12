extends Control
# One style sheet, several looks. The buttons along the top switch the theme variant and the root font size for the native Controls
# below and the HtmlView page beside them, in one call each.
#
#   godot --path . -- --cycle                    steps through every variant and size (what the video shows)
#   godot --headless --path . -- --selftest      checks the Controls and the page in every variant, exits 0 when they all followed

const SIZES: Array[float] = [1.0, 1.25, 1.5]  # the buttons
const CHECKED_SIZES: Array[float] = [1.0, 1.5, 2.0]  # what the check goes through

@onready var bar: HFlowContainer = $Scroll/Margin/Outer/Bar
@onready var hint: Label = $Scroll/Margin/Outer/Row/Native/VBox/Hint
@onready var page: HtmlView = $Scroll/Margin/Outer/Row/Page

func _ready() -> void:
	# The project starts in "light" (gui/theme/variant): the sheet's :root, with the pages and the Controls both light. The others
	# are what the style sheet has blocks for.
	var variants := ["light"]
	variants.append_array(ThemeDB.get_theme_variants())
	for variant in variants:
		_add_button(variant, func(): ThemeDB.set_theme_variant(variant))
	for size in SIZES:
		_add_button("text %d%%" % roundi(size * 100.0), func(): ThemeDB.set_root_font_scale(size))
	# No variant, and the operating system's dark mode picks "dark" or "light" (where the platform tells the engine).
	_add_button("follow the OS", func():
		ThemeDB.set_theme_variant("")
		ThemeDB.set_follow_os_color_scheme(true))
	ThemeDB.theme_variant_changed.connect(func(_v): _show())
	ThemeDB.root_font_scale_changed.connect(func(_s): _show())
	_show()

	var args := OS.get_cmdline_user_args()
	if "--cycle" in args:
		_cycle.call_deferred()
	if "--selftest" in args:
		_selftest.call_deferred()

func _add_button(text: String, action: Callable) -> void:
	var button := Button.new()
	button.text = text
	button.pressed.connect(action)
	bar.add_child(button)

func _show() -> void:
	var variant := ThemeDB.get_effective_theme_variant()
	hint.text = "Variant: %s, text size %d%%" % ["none" if variant == "" else variant, roundi(ThemeDB.root_font_scale * 100.0)]

func _cycle() -> void:
	await get_tree().create_timer(0.8).timeout
	var variants := ["light", "dark", "high-contrast", "colour-blind", "light"]
	for variant in variants:
		ThemeDB.set_theme_variant(variant)
		await get_tree().create_timer(1.4).timeout
	for size in [1.25, 1.5, 1.0]:
		ThemeDB.set_root_font_scale(size)
		await get_tree().create_timer(1.4).timeout
	ThemeDB.set_theme_variant("dark")
	ThemeDB.set_root_font_scale(1.5)
	await get_tree().create_timer(1.6).timeout

# ---- The check the run uses ----

var failures := 0

func _expect(name: String, ok: bool, detail: String = "") -> void:
	print("[TV-TEST] ", "ok   " if ok else "FAIL ", name, "  ", detail)
	if not ok:
		failures += 1

func _near(a: Color, b: Color) -> bool:
	return absf(a.r - b.r) < 0.01 and absf(a.g - b.g) < 0.01 and absf(a.b - b.b) < 0.01

func _css(c: Color) -> String:
	return "rgb(%d, %d, %d)" % [roundi(c.r * 255.0), roundi(c.g * 255.0), roundi(c.b * 255.0)]

# What each variant makes of the accent and the background, as the style sheet says.
const LOOKS := {
	"light": [Color("#2660d6"), Color("#e9edf4")],
	"dark": [Color("#5b92ff"), Color("#14161c")],
	"high-contrast": [Color("#ffe600"), Color("#000000")],
	"colour-blind": [Color("#0072b2"), Color("#e9edf4")],
}

func _selftest() -> void:
	var theme := ThemeDB.get_project_theme()
	_expect("the sheet's variants are listed", ThemeDB.get_theme_variants() == PackedStringArray(["colour-blind", "dark", "high-contrast"]), str(ThemeDB.get_theme_variants()))
	for variant in LOOKS:
		ThemeDB.set_theme_variant(variant)
		await get_tree().process_frame
		await get_tree().process_frame
		var accent: Color = LOOKS[variant][0]
		var bg: Color = LOOKS[variant][1]
		var tag := "'%s'" % variant
		_expect("%s theme variable --accent" % tag, _near(theme.get_stylesheet_variable("--accent"), accent))
		_expect("%s title Label (native)" % tag, _near($Scroll/Margin/Outer/Row/Native/VBox/Title.get_theme_color("font_color"), accent))
		_expect("%s background ColorRect (linked to --bg)" % tag, _near($Background.color, bg))
		var h2 := page.get_element_by_id("note")
		_expect("%s page border colour (var(--accent))" % tag, h2.get_computed_style("border-left-color") == _css(accent), h2.get_computed_style("border-left-color"))
		var danger_rim := $Scroll/Margin/Outer/Row/Native/VBox/Buttons/Danger.get_theme_stylebox("normal") as StyleBoxFlat
		_expect("%s danger button rim (a cue that is not a colour)" % tag, danger_rim != null and (danger_rim.border_width_left >= 3) == (variant in ["high-contrast", "colour-blind"]), str(danger_rim.border_width_left))
	ThemeDB.set_theme_variant("light")
	for size in CHECKED_SIZES:
		ThemeDB.set_root_font_scale(size)
		await get_tree().process_frame
		await get_tree().process_frame
		var tag := "text %d%%" % roundi(size * 100.0)
		_expect("%s native title size" % tag, $Scroll/Margin/Outer/Row/Native/VBox/Title.get_theme_font_size("font_size") == roundi(24.0 * size), str($Scroll/Margin/Outer/Row/Native/VBox/Title.get_theme_font_size("font_size")))
		_expect("%s native Button size" % tag, $Scroll/Margin/Outer/Row/Native/VBox/Buttons/Plain.get_theme_font_size("font_size") == roundi(16.0 * size))
		_expect("%s page heading size" % tag, roundi(page.get_element_by_id("note").get_computed_style("font-size").to_float()) == roundi(15.0 * size), page.get_element_by_id("note").get_computed_style("font-size"))
	ThemeDB.set_root_font_scale(1.0)
	print("[TV-TEST] ", "PASS" if failures == 0 else "FAILED (%d)" % failures)
	get_tree().quit(1 if failures else 0)
