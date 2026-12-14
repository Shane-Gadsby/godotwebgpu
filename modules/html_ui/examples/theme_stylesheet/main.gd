extends Control
# Native Controls (left) and an HtmlView (right), styled by the same style sheet through the project theme (theme.tres).

func _ready() -> void:
	# A per-Control override that follows a custom property of the style sheet: edit --accent in style.css and it moves.
	var title: Label = $Margin/Row/Native/VBox/Title
	title.set_theme_override_link(Theme.DATA_TYPE_COLOR, "font_color", "var(--accent)")

	var theme := ThemeDB.get_project_theme()
	if theme:
		for warning in theme.get_stylesheet_warnings():
			print("theme stylesheet: ", warning)
		print("linked: Button/normal = ", theme.is_theme_item_linked(Theme.DATA_TYPE_STYLEBOX, "normal", "Button"))
		print("--accent = ", theme.get_stylesheet_variable("--accent"))

	if theme:
		# What an edit of style.css does to a running game: the theme is told, and so is everything that reads it.
		theme.changed.connect(func(): print("[GAME] theme changed, --accent = ", theme.get_stylesheet_variable("--accent")))

	# The page's read-out names the value each --theme-* property holds (the page itself only paints them).
	var page: HtmlView = $Margin/Row/Page
	var probe := Button.new()
	add_child(probe)
	page.get_element_by_id("v-font").text_content = "--theme-Button-font_color  #" + probe.get_theme_color("font_color").to_html(false)
	page.get_element_by_id("v-hover").text_content = "--theme-Button-font_hover_color  #" + probe.get_theme_color("font_hover_color").to_html(false)
	page.get_element_by_id("v-sep").text_content = "--theme-VBoxContainer-separation  %d px" % $Margin/Row/Native/VBox.get_theme_constant("separation")
	probe.queue_free()

	var bar: ProgressBar = $Margin/Row/Native/VBox/Progress
	var tween := create_tween().set_loops()
	tween.tween_property(bar, "value", 100.0, 3.0)
	tween.tween_property(bar, "value", 0.0, 3.0)
