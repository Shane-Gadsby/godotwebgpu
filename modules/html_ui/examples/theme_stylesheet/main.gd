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

	var bar: ProgressBar = $Margin/Row/Native/VBox/Progress
	var tween := create_tween().set_loops()
	tween.tween_property(bar, "value", 100.0, 3.0)
	tween.tween_property(bar, "value", 0.0, 3.0)
