extends Control
# Saves what it draws to $SHOT_OUT after a few frames and quits: the same scene, drawn with and without a theme.


func _ready() -> void:
	var out := OS.get_environment("SHOT_OUT")
	var tree: Tree = $Panel/Margin/Columns/Right/Tree
	var root := tree.create_item()
	tree.hide_root = true
	for label in ["Tree row one", "Tree row two"]:
		var item := tree.create_item(root)
		item.set_text(0, label)
		var child := tree.create_item(item)
		child.set_text(0, "a child")
	var menu: MenuButton = $Panel/Margin/Columns/Right/Menu
	menu.get_popup().add_item("An entry")
	for i in 12:
		await get_tree().process_frame
	await get_tree().create_timer(0.5).timeout
	if not out.is_empty():
		get_viewport().get_texture().get_image().save_png(out)
		print("[SCENE] saved ", out)
	get_tree().quit()
