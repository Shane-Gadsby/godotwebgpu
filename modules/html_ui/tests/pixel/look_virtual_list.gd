# Task 631: a bind:virtual list against the same rows made by a plain bind:for, in a real window (Vulkan Forward+, Xvfb). For each scroll offset
# the plain list (3,000 rows) and the virtual one are drawn and their pictures compared pixel by pixel; then a list of 100,000 is drawn at
# its top, at item 50000 and at its end. Pictures go to results/virtual_list/.
#   xvfb-run -a -s "-screen 0 1280x800x24" godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x600 -s res://look_virtual_list.gd
extends SceneTree

const SIZE := Vector2i(800, 600)
const CSS := "body{margin:0;font:15px sans-serif;background:#10141c;color:#e8ecf4} #l{width:760px;height:560px;margin:20px;overflow:auto;border:1px solid #3a4560;border-radius:6px} .row{height:48px;box-sizing:border-box;display:flex;align-items:center;gap:14px;padding:0 14px;border-bottom:1px solid #263047;background:#161c28} .row.alt{background:#1b2332} .row.hot{background:#3b1d24} .row b{width:90px;color:#ffd166} .row i{width:60px;font-style:normal;color:#8fd3ff} .row span{color:#9aa7c2;flex:1} .row button{background:#2b6cb0;color:#fff;border:0;border-radius:4px;padding:4px 10px}"

func body(virtual: bool) -> String:
	var attrs := " bind:virtual='48px'" if virtual else ""
	return "<div id='l'><template bind:for='r, i in rows' bind:key='r.id'" + attrs + "><div class='row' bind:class.alt='i % 2 == 1' bind:class.hot='r.hp > 80' bind:attr.title='r.tag'><b bind:text='r.name'></b><i bind:text='r.hp'></i><span>{{ r.tag }} at {{ i }}</span><button>Use</button></div></template></div>"

func make_rows(count: int) -> Array:
	var rows := []
	for i in count:
		rows.append({"id": i, "name": "Row %d" % i, "hp": 10 + (i * 7) % 90, "tag": "t%d" % i})
	return rows

func make_view(virtual: bool, rows: Array) -> Control:
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	view.call("add_stylesheet_string", CSS)
	view.set("model", {"rows": rows})
	view.call("load_html_string", body(virtual))
	view.call("update_now")
	return view

func shot(name: String) -> Image:
	for k in 6:
		await process_frame
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	img.save_png("res://results/virtual_list/%s.png" % name)
	return img

# Pixels whose colour differs by more than `tolerance` levels in a channel. Far down a list (140,000 px) a float holds a row's place to 1/64 px, so the
# 1 px line between rows can differ by one level between a plain list (rows added one by one) and a virtual one (the same place from a spacer).
func differing(a: Image, b: Image, tolerance: int = 0) -> int:
	var da := a.get_data()
	var db := b.get_data()
	if da.size() != db.size():
		return -1
	var n := 0
	for p in range(0, da.size(), 4):
		if absi(da[p] - db[p]) > tolerance or absi(da[p + 1] - db[p + 1]) > tolerance or absi(da[p + 2] - db[p + 2]) > tolerance:
			n += 1
	return n

func _initialize() -> void:
	_run()

func _run() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://results/virtual_list"))
	var rows := make_rows(3000)
	var failures := 0
	var offsets := {"top": 0.0, "row7": 48.0 * 7 + 13.0, "mid": 48.0 * 1500, "mid47": 48.0 * 1500 + 47.0, "end": 1.0e9}
	for key in offsets:
		var pair := []
		for virtual in [false, true]:
			var view := make_view(virtual, rows)
			view.call("query_selector", "#l").call("scroll_to", Vector2(0, offsets[key]))
			view.call("update_now")
			pair.append(await shot("%s_%s" % [key, "virtual" if virtual else "plain"]))
			view.queue_free()
			await process_frame
		var exact := differing(pair[0], pair[1])
		var diff := differing(pair[0], pair[1], 2)
		print("PIXELDIFF %s plain against virtual: %d pixels differ, %d by more than 2 levels" % [key, exact, diff])
		if diff != 0:
			failures += 1
	# 100,000 rows.
	var big := make_rows(100000)
	var view := make_view(true, big)
	var list: Object = view.call("query_selector", "#l")
	await shot("big_top")
	list.call("scroll_to_index", 50000, "center")
	await shot("big_50000")
	list.call("scroll_to_index", 99999, "end")
	await shot("big_end")
	print("BIG range at the end: ", list.call("get_virtual_range"), " scroll size ", list.call("get_scroll_size"), " nodes ", view.call("get_update_stats").get("boxes"))
	print("RESULT %s" % ("PASS" if failures == 0 else "FAIL %d" % failures))
	quit()
