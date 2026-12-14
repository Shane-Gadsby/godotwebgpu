extends SceneTree
# Native Buttons and an HtmlView's <button>s styled by the same sheet, side by side in one window: prints each button's rectangle
# ("RECTS" JSON, window coordinates) and saves the window's picture (button_centre.sh measures where the text sits in each box).
const NAMES := ["Button", "Accent", "Danger", "Disabled"]
const VARIATIONS := ["", "accent", "danger", ""]

func _initialize() -> void:
	_run()

func _run() -> void:
	var out: String = OS.get_cmdline_user_args()[0]
	var background := ColorRect.new()
	background.color = Color("#14161c")
	background.size = Vector2(640, 200)
	root.add_child(background)

	var row := HBoxContainer.new()
	row.position = Vector2(20, 20)
	root.add_child(row)
	var natives: Array[Button] = []
	for i in NAMES.size():
		var b := Button.new()
		b.text = NAMES[i]
		b.theme_type_variation = VARIATIONS[i]
		b.disabled = NAMES[i] == "Disabled"
		row.add_child(b)
		natives.append(b)

	var view := HtmlView.new()
	view.position = Vector2(0, 100)
	view.size = Vector2(640, 100)
	root.add_child(view)
	view.load_html_string("<!DOCTYPE html><html><head><link rel='stylesheet' href='style.css'><style>body{margin:0;background:#14161c}.page{padding:20px}.row{display:flex;gap:8px}.page button{font:inherit}</style></head><body><div class='page'><div class='row'><button>Button</button><button class='accent'>Accent</button><button class='danger'>Danger</button><button disabled>Disabled</button></div></div></body></html>", "res://page.html")
	for i in 30:
		await process_frame
	view.update_now()
	await create_timer(0.5).timeout

	var rects := {"native": [], "html": []}
	for b in natives:
		var r := b.get_global_rect()
		rects["native"].append([b.text, r.position.x, r.position.y, r.size.x, r.size.y])
	for e in view.query_selector_all("button"):
		var r: Rect2 = e.get_bounding_rect()
		rects["html"].append([e.text_content, r.position.x + view.position.x, r.position.y + view.position.y, r.size.x, r.size.y])
	print("RECTS ", JSON.stringify(rects))
	root.get_texture().get_image().save_png(out)
	quit()
