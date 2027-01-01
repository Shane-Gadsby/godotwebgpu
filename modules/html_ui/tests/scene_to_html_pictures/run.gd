extends Control

# Scene against page, pixel for pixel (task 663). Each scene is drawn as a Control scene, converted by HtmlSceneConverter, and the page is
# drawn in the same window; the share of drawn pixels that differ by more than CHANNEL_TOLERANCE in some channel must stay under MAX_SHARE.
# What is left is the anti-aliasing of the text (the page and the controls rasterise a glyph on slightly different sub-pixel positions).
#
#   godot --path <this folder> --audio-driver Dummy -- [out=<folder for the pictures>] [only=<scene name>]
const CHANNEL_TOLERANCE := 16
const MAX_SHARE := 15.0 # percent of the drawn pixels
const SCENES := [
	"menu/menu", "menu/menu_custom", "settings/settings", "settings/settings_custom", "hud/hud", "hud/hud_custom",
]

var _out := ""
var _failed := false


func _ready() -> void:
	var only := ""
	for a in OS.get_cmdline_user_args():
		var kv := a.split("=", true, 1)
		if kv[0] == "out":
			_out = kv[1]
		elif kv[0] == "only":
			only = kv[1]
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	print("adapter: ", RenderingServer.get_video_adapter_name())
	for s: String in SCENES:
		if only != "" and not s.ends_with(only):
			continue
		await _case(s)
	print("scene_to_html_pictures: ", "FAIL" if _failed else "PASS")
	get_tree().quit(1 if _failed else 0)


func _shoot() -> Image:
	for i in 12:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	return img


func _case(p_name: String) -> void:
	var stem := p_name.get_file()
	var scene_node: Node = (load("res://%s.tscn" % p_name) as PackedScene).instantiate()
	add_child(scene_node)
	var scene_img: Image = await _shoot()
	scene_node.queue_free()
	await get_tree().process_frame

	var folder := "res://out_" + stem
	var result := HtmlSceneConverter.convert_scene("res://%s.tscn" % p_name, folder)
	if result["error"] != OK:
		print("FAIL ", stem, ": the scene did not convert (", result["error"], ")")
		_failed = true
		return
	var view: HtmlView = (load(result["script_path"]) as GDScript).new()
	add_child(view)
	view.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	var page_img: Image = await _shoot()
	view.queue_free()
	await get_tree().process_frame

	var share := _drawn_mismatch(scene_img, page_img)
	var ok: bool = share <= MAX_SHARE
	print("%s %s: %.2f%% of the drawn pixels differ by more than %d (limit %.1f%%)" % ["ok  " if ok else "FAIL", stem, share, CHANNEL_TOLERANCE, MAX_SHARE])
	if not ok:
		_failed = true
	if _out != "":
		DirAccess.make_dir_recursive_absolute(_out)
		scene_img.save_png(_out.path_join(stem + "_scene.png"))
		page_img.save_png(_out.path_join(stem + "_page.png"))


# The share of the pixels either picture draws differently from its background (the first pixel) that differ by more than the tolerance.
func _drawn_mismatch(p_a: Image, p_b: Image) -> float:
	if p_a.get_size() != p_b.get_size():
		return 100.0
	var a := p_a.get_data()
	var b := p_b.get_data()
	var bg := [a[0], a[1], a[2]]
	var drawn := 0
	var bad := 0
	var n := a.size()
	var i := 0
	while i < n:
		var da := 0
		var db := 0
		var dd := 0
		for c in 3:
			da = maxi(da, absi(a[i + c] - bg[c]))
			db = maxi(db, absi(b[i + c] - bg[c]))
			dd = maxi(dd, absi(a[i + c] - b[i + c]))
		if da > CHANNEL_TOLERANCE or db > CHANNEL_TOLERANCE:
			drawn += 1
			if dd > CHANNEL_TOLERANCE:
				bad += 1
		i += 4
	return 100.0 * bad / maxf(1.0, drawn)
