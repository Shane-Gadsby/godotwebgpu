extends Control
# One variable, --accent, drives everything on screen. Press the button (or let --cycle do it) and the native Controls, the HtmlView
# page, the 2D sprites, the particles, the 3D material and the light all take the new colour in the same call.
#
#   godot --path . -- --cycle      changes the accent every second (what the video shows)
#   godot --headless --path . -- --selftest      sets it and checks every target, exits 0 when they all followed

const PALETTE: Array[Color] = [
	Color("#4f8cff"), Color("#ff7a45"), Color("#2fbf71"), Color("#c860ff"), Color("#ffd23f"),
]

var index := 0

@onready var readout: Label = $Margin/Row/Native/VBox/Readout
@onready var page: HtmlView = $Margin/Row/Page

func _ready() -> void:
	$Margin/Row/Native/VBox/Cycle.pressed.connect(cycle)
	# A link made from script. The ones in main.tscn were made in the inspector; both are the same metadata.
	ThemeDB.link_property($Margin/Row/Native/VBox/Hint, "theme_override_colors/font_color", "--accent")
	# One signal for every change, wherever it came from (a script, a Theme's own value, a reload of the style sheet).
	ThemeDB.style_variable_changed.connect(_on_variable_changed)
	_show()

	var args := OS.get_cmdline_user_args()
	if "--cycle" in args:
		var timer := Timer.new()
		timer.wait_time = 1.0
		timer.autostart = true
		timer.timeout.connect(cycle)
		add_child(timer)
	if "--selftest" in args:
		_selftest.call_deferred()

func cycle() -> void:
	index = (index + 1) % PALETTE.size()
	ThemeDB.set_style_variable("--accent", PALETTE[index])

func _on_variable_changed(variable: String, _theme: Theme) -> void:
	if variable == "--accent":
		_show()

func _show() -> void:
	var accent: Color = ThemeDB.get_style_variable("--accent")
	readout.text = "--accent: #" + accent.to_html(false)

# ---- The check the run uses ----

var failures := 0

func _expect(name: String, ok: bool, detail: String = "") -> void:
	print("[SV-TEST] ", "ok   " if ok else "FAIL ", name, "  ", detail)
	if not ok:
		failures += 1

func _near(a: Color, b: Color) -> bool:
	return absf(a.r - b.r) < 0.01 and absf(a.g - b.g) < 0.01 and absf(a.b - b.b) < 0.01

func _css(c: Color) -> String:
	return "rgb(%d, %d, %d)" % [roundi(c.r * 255.0), roundi(c.g * 255.0), roundi(c.b * 255.0)]

func _selftest() -> void:
	for step in 2:
		var want: Color = PALETTE[(step + 1) % PALETTE.size()]
		ThemeDB.set_style_variable("--accent", want)
		await get_tree().process_frame
		await get_tree().process_frame
		var tag := "#" + want.to_html(false)
		var fill := $Margin/Row/Native/VBox/Progress.get_theme_stylebox("fill") as StyleBoxFlat
		_expect("%s theme item (ProgressBar fill)" % tag, fill != null and _near(fill.bg_color, want))
		_expect("%s theme variable" % tag, _near(ThemeDB.get_project_theme().get_stylesheet_variable("--accent"), want))
		_expect("%s Label link (font_color)" % tag, _near($Margin/Row/Native/VBox/Hint.get_theme_color("font_color"), want))
		_expect("%s HtmlView bar" % tag, page.get_element_by_id("bar").get_computed_style("background-color") == _css(want), page.get_element_by_id("bar").get_computed_style("background-color"))
		_expect("%s HtmlView text" % tag, page.get_element_by_id("outline").get_computed_style("color") == _css(want))
		_expect("%s HtmlView element with its own --accent stays" % tag, page.get_element_by_id("own").get_computed_style("border-left-color") == "rgb(136, 136, 136)")
		_expect("%s Sprite2D modulate" % tag, _near($World/Sprite.modulate, want))
		_expect("%s shader uniform" % tag, _near($World/Shaded.material.get_shader_parameter("tint"), want))
		_expect("%s CPUParticles2D color" % tag, _near($World/Particles.color, want))
		_expect("%s StandardMaterial3D albedo" % tag, _near($Margin/Row/Right/View/Viewport/Ball.material_override.albedo_color, want))
		_expect("%s OmniLight3D" % tag, _near($Margin/Row/Right/View/Viewport/Light.light_color, want))
	_expect("the links are the scene's metadata", ThemeDB.get_property_link($World/Sprite, "modulate") == "--accent")
	ThemeDB.clear_style_variable("--accent")
	await get_tree().process_frame
	_expect("cleared: the sheet's own value is back", _near($World/Sprite.modulate, PALETTE[0]))
	print("[SV-TEST] ", "PASS" if failures == 0 else "FAILED (%d)" % failures)
	get_tree().quit(1 if failures else 0)
