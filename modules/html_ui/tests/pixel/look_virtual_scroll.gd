# Task 631: a bind:virtual list of 100,000 rows scrolling, for a video (behaviour over time). Wheel-like steps of 14 px a frame for two seconds, a fling
# of 90 px a frame, a jump to item 50000, then the end. The page shows the rows built and the node count under the list.
#   xvfb-run -a -s "-screen 0 1280x800x24" godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x600 -s res://look_virtual_scroll.gd
extends SceneTree

const SIZE := Vector2i(800, 600)
const CSS := "body{margin:0;font:15px sans-serif;background:#10141c;color:#e8ecf4} #l{width:760px;height:520px;margin:20px 20px 0;overflow:auto;border:1px solid #3a4560;border-radius:6px} #info{margin:6px 22px;color:#9aa7c2;font-size:13px} .row{height:48px;box-sizing:border-box;display:flex;align-items:center;gap:14px;padding:0 14px;border-bottom:1px solid #263047;background:#161c28} .row.alt{background:#1b2332} .row.hot{background:#3b1d24} .row b{width:90px;color:#ffd166} .row i{width:60px;font-style:normal;color:#8fd3ff} .row span{color:#9aa7c2;flex:1} .row button{background:#2b6cb0;color:#fff;border:0;border-radius:4px;padding:4px 10px}"
const BODY := "<div id='l'><template bind:for='r, i in rows' bind:key='r.id' bind:virtual='48px'><div class='row' bind:class.alt='i % 2 == 1' bind:class.hot='r.hp > 80'><b bind:text='r.name'></b><i bind:text='r.hp'></i><span>{{ r.tag }} at {{ i }}</span><button>Use</button></div></template></div><div id='info'></div>"

var view: Control
var list: Object
var frame := 0

func _initialize() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var rows := []
	for i in 100000:
		rows.append({"id": i, "name": "Row %d" % i, "hp": 10 + (i * 7) % 90, "tag": "t%d" % i})
	view = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	view.call("add_stylesheet_string", CSS)
	view.set("model", {"rows": rows})
	view.call("load_html_string", BODY)
	view.call("update_now")
	list = view.call("query_selector", "#l")

func _process(_delta: float) -> bool:
	frame += 1
	if frame < 30:
		return false # a second of the first screen
	var y: float = list.call("get_scroll_position").y
	var f := frame - 30
	if f < 60:
		list.call("scroll_to", Vector2(0, y + 14))
	elif f < 90:
		pass
	elif f < 150:
		list.call("scroll_to", Vector2(0, y + 90))
	elif f == 150:
		list.call("scroll_to_index", 50000, "center")
	elif f < 210:
		pass
	elif f == 210:
		list.call("scroll_to_index", 99999, "end")
	elif f > 260:
		quit()
	var range: Vector2i = list.call("get_virtual_range")
	view.call("query_selector", "#info").set("text_content", "rows built: %d to %d of 100,000 (%d rows, %d nodes)" % [range.x, range.y - 1, range.y - range.x, view.call("get_update_stats").get("boxes")])
	return false
