extends SceneTree
## What one small edit of a page costs, by kind of edit and by state of the page: the source of the performance table in
## docs/HTML-UI-Agent-Guide.md. Headless, a few seconds, no project needed beyond an empty one:
##   godot --headless --path <empty project> --quit-after 5000 -s <this file> [-- --cells=1000]
## Each line: the mean cost of edit + update in microseconds, then the stages of the last update.

const EDITS := 40
const WARM_UP := 5

var cells := 1000


func _initialize() -> void:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--cells="):
			cells = int(arg.trim_prefix("--cells="))
	_run.call_deferred()


func _run() -> void:
	_measure("warm-up", "text")
	for edit: String in ["text", "same text", "paint class", "transform class", "scale class, scale kept", "inline transform", "width", "text of all", "write and read x10", "write x10, read x10"]:
		_measure("fixed cells", edit)
		_measure("content-sized cells", edit)
	for state: String in ["closed popover", "open popover", "open dialog", "title tooltip", "one anchored box", "inline style per cell", "same inline style", "sibling-index per cell", "page that fits", "page 200 px taller than the view", "page 300 px taller than the view", "edited cell out of view"]:
		_measure(state, "text")
	quit()


func _measure(p_state: String, p_edit: String) -> void:
	var rows := ""
	for i in cells:
		var style := ""
		match p_state:
			"inline style per cell":
				style = " style='--i:%d'" % i
			"same inline style":
				style = " style='background: #345; margin: 0 1px'"
		rows += "<div class=c title=tip%s><span>%d</span></div>" % [style, i]
	var after := ""
	match p_state:
		"closed popover", "open popover":
			after = "<div id=pop popover>x</div>"
		"open dialog":
			after = "<dialog id=dialog><button>ok</button></dialog>"
		"one anchored box":
			after = "<div style='anchor-name: --a'>a</div><div style='position: absolute; position-anchor: --a; position-area: bottom'>b</div>"
	var view := HtmlView.new()
	view.content_minimum_size = false
	var page_height := ceili(cells / 25.0) * 22
	var taller := {"page 200 px taller than the view": 200, "page 300 px taller than the view": 300}
	view.size = Vector2(1280, page_height - taller[p_state] if p_state in taller else page_height + 100)
	if p_state == "edited cell out of view":
		view.size.y = 100
	root.add_child(view)
	view.load_html_string("""<!DOCTYPE html><style>
		body { margin: 0 }
		#grid { display: grid; grid-template-columns: repeat(25, auto); gap: 2px; justify-content: start }
		.c { %s background: #333 }
		%s
		.paint { background: #f80 } .move { transform: translateX(4px) } .keep { scale: 1 } .grow { scale: 1.1 } .wide { padding-left: 3px }
		</style><div id=grid>%s</div>%s""" % ["" if p_state == "content-sized cells" else "width: 44px; height: 20px;", ".c { padding-left: calc(sibling-index() * 0.01px) }" if p_state == "sibling-index per cell" else "", rows, after])
	var start := Time.get_ticks_usec()
	view.update_now()
	var first := Time.get_ticks_usec() - start
	match p_state:
		"open popover":
			view.get_element_by_id("pop").show_popover()
		"open dialog":
			view.get_element_by_id("dialog").show_modal()
		"title tooltip":
			var ui := HtmlUITester.create(view)
			ui.hover(".c")
			ui.advance(2000)
	var all := view.query_selector_all(".c")
	var cell: HtmlElement = all[cells / 2]
	var label: HtmlElement = cell.get_first_child()
	if p_edit == "scale class, scale kept":
		cell.add_class("keep")
	view.update_now()
	for i in EDITS + WARM_UP:
		if i == WARM_UP:
			start = Time.get_ticks_usec()
		match p_edit:
			"text":
				label.text_content = str(100 + i)
			"same text":
				label.text_content = label.text_content
			"paint class":
				cell.toggle_class("paint")
			"transform class":
				cell.toggle_class("move")
			"scale class, scale kept":
				cell.toggle_class("grow")
			"inline transform":
				cell.set_style("transform", "translateX(%dpx)" % (i % 9))
			"width":
				cell.set_style("width", "%dpx" % (40 + i % 9))
			"text of all":
				for c: HtmlElement in all:
					c.get_first_child().text_content = str(100 + i)
			"write and read x10":
				for c: HtmlElement in all.slice(0, 10):
					c.toggle_class("wide")
					c.get_bounding_rect()
			"write x10, read x10":
				for c: HtmlElement in all.slice(0, 10):
					c.toggle_class("wide")
				for c: HtmlElement in all.slice(0, 10):
					c.get_bounding_rect()
		view.update_now()
	var mean := (Time.get_ticks_usec() - start) / EDITS
	var stats := view.get_update_stats()
	if p_state != "warm-up":
		print("%-34s %-24s %6d us | style %d layout %d display list %d paint %d | full %s, boxes %d, first %d us, styles %.2f MB" % [p_state, p_edit, mean,
				stats.style, stats.layout, stats.display_list, stats.paint, stats.full_layout, stats.relaid_boxes, first, stats.style_bytes / 1048576.0])
	view.free()
