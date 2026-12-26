extends SceneTree
## Task 630: what each of five larger html_ui ideas would save, as counts and times on small reproducible scenes.
##
##   modules/html_ui/tests/perf_630/run.sh <mode> [out file]      (modes: a, b, d, e, kit; see below)
##
## Every mode prints lines `P630 {json}`; run.sh collects them. Counts (items recorded, boxes laid out, draw calls) need no quiet machine;
## the microsecond figures do (pb proc media-bench).
##   a    an incremental painter for boxes that come and go: tooltips, toasts and rows, against a change in place
##   b    ops, textures and materials shared across views: N small views against one view holding N copies (draw calls, items, memory)
##   d    one scheduler that ticks only the views with pending work: what N idle views cost a frame
##   e    the full-layout fallback of CSS counters: what pages with counters still lay out in full
##   kit  the kit's own screens: elements, boxes, items, first update, idle cost

var mode := ""
var warm := 6
var steps := 41


func _initialize() -> void:
	_run.call_deferred()


func _arg(name: String, fallback: String = "") -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--%s=" % name):
			return a.get_slice("=", 1)
	return fallback


func _run() -> void:
	mode = _arg("mode", "a")
	steps = int(_arg("steps", "41"))
	root.size = Vector2i(1280, 720)
	await _frames(3)
	match mode:
		"a":
			await _mode_a()
		"b":
			await _mode_b()
		"d":
			await _mode_d()
		"e":
			await _mode_e()
		"kit":
			await _mode_kit()
		"ebench":
			await _mode_ebench()
		"x":
			await _mode_x()
		"y":
			await _mode_y()
		"ebench789":
			await _mode_ebench789()
		"ebench620":
			await _mode_ebench620()
	quit()


func _frames(n: int) -> void:
	for i in n:
		await process_frame


func _emit(p_what: String, p_data: Dictionary) -> void:
	p_data["what"] = p_what
	print("P630 ", JSON.stringify(p_data))


func _median(p_values: Array) -> float:
	if p_values.is_empty():
		return 0.0
	var v := p_values.duplicate()
	v.sort()
	return float(v[v.size() / 2])


func _make_view(p_html: String, p_size := Vector2(1280, 720)) -> HtmlView:
	var view := HtmlView.new()
	view.size = p_size
	view.load_html_string(p_html)
	root.add_child(view)
	view.update_now()
	return view


# One update step: do p_change, update, and read what the update did.
func _step(p_view: HtmlView, p_change: Callable) -> Dictionary:
	p_change.call()
	var before: Dictionary = p_view.get_update_stats()
	p_view.update_now()
	var t: Dictionary = p_view.get_update_stats()
	var s: Dictionary = p_view.get_update_stats()
	var p: Dictionary = p_view.get_paint_stats()
	return {
		"total_us": t.sheets + t.style + t.layout + t.display_list + t.paint,
		"style_us": t.style,
		"layout_us": t.layout,
		"list_us": t.display_list,
		"paint_us": t.paint,
		"ops": s.display_ops,
		"boxes": s.boxes,
		"items": s.canvas_items,
		"recorded": p.created,
		"kept": p.kept,
		"freed": p.freed,
		"recycled": p.recycled,
		"rows_rewritten": p.rows_rewritten,
		"full_paint": 1 if p.full else 0,
		"restyled": s.restyled_elements,
		"relaid": s.relaid_boxes,
		"laid_out": 1 if s.laid_out else 0,
		"full_layout": 1 if s.full_layout else 0,
		"blocks": s.blocks_laid_out_total - before.blocks_laid_out_total,
		"chunks_patched": s.chunks_patched - before.chunks_patched,
		"painted": 1 if s.painted else 0,
	}


func _series(p_what: String, p_view: HtmlView, p_change: Callable, p_extra := {}) -> Dictionary:
	# warm-up steps (not counted), then `steps` measured ones
	for i in warm:
		_step(p_view, p_change.bind(i))
	var rows: Array[Dictionary] = []
	for i in steps:
		rows.append(_step(p_view, p_change.bind(i + warm)))
	var out := p_extra.duplicate()
	for k in rows[0]:
		var col: Array = []
		for r in rows:
			col.append(r[k])
		out[k] = snappedf(_median(col), 0.1)
		if k.ends_with("_us") or k in ["recorded", "freed", "blocks", "chunks_patched"]:
			var mx := 0.0
			for c in col:
				mx = maxf(mx, float(c))
			out[k + "_max"] = snappedf(mx, 0.1)
	out["steps"] = steps
	_emit(p_what, out)
	return out


# ---------------------------------------------------------------------------------------------------------------------------------
# a: boxes that come and go
# ---------------------------------------------------------------------------------------------------------------------------------

const TIP_CSS := """
body { margin: 0; background: #11151f; color: #dde; font: 16px sans-serif; }
#grid { display: grid; grid-template-columns: repeat(20, 88px); grid-auto-rows: 56px; gap: 10px 4px; margin: 20px 0 0 40px; }
.cell { width: 88px; height: 56px; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; padding: 14px 12px; font-size: 18px; }
.cell:hover { background: #3a4560; border-color: #ffb000; }
.cell.hot { background: #3a4560; border-color: #ffb000; }
.tip { display: none; position: absolute; margin: -14px 0 0 80px; z-index: 5; padding: 6px 8px; background: #000; border: 1px solid #ffb000; border-radius: 4px; width: 230px; box-shadow: 0 4px 12px #0008; }
.cell:hover .tip { display: block; }
.tip b { display: block; font-size: 16px; font-weight: normal; color: #ffb000; }
.tip span { display: block; font-size: 14px; color: #8a93a8; }
"""


func _tip_page(p_cells: int) -> String:
	var h := "<style>%s</style><div id='grid'>" % TIP_CSS
	for i in p_cells:
		h += "<div class='cell' id='c%d'>A%d<div class='tip'><b>Item A%d</b><span>Damage %d  Weight %d  Value %dg</span></div></div>" % [i, i, i, i % 40, i % 9, i * 3]
	return h + "</div>"


const TOAST_CSS := """
body { margin: 0; background: #11151f; color: #dde; font: 16px sans-serif; }
.hud { display: flex; gap: 8px; padding: 12px; }
.hud .slot { width: 64px; height: 64px; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; }
#toasts { position: absolute; right: 16px; top: 16px; width: 320px; display: flex; flex-direction: column; gap: 8px; }
.toast { padding: 10px 14px; background: #1c2233; border: 1px solid #ffb000; border-radius: 8px; box-shadow: 0 6px 16px #0009; }
.toast b { display: block; color: #ffb000; }
.toast span { color: #9aa3b8; font-size: 14px; }
.row { display: flex; gap: 12px; padding: 6px 12px; border-bottom: 1px solid #222a3c; }
.row i { width: 40px; font-style: normal; color: #ffb000; }
.row b { flex: 1; font-weight: normal; }
.row span { width: 80px; text-align: right; color: #9aa3b8; }
#list { margin: 90px 0 0 40px; width: 700px; height: 560px; overflow: auto; background: #151a28; border: 1px solid #333c52; border-radius: 8px; }
"""


func _list_page(p_rows: int) -> String:
	var h := "<style>%s</style><div class='hud'>" % TOAST_CSS
	for i in 8:
		h += "<div class='slot'></div>"
	h += "</div><div id='toasts'></div><div id='list'>"
	for i in p_rows:
		h += _row_html(i)
	return h + "</div>"


func _row_html(p_i: int) -> String:
	return "<div class='row' id='r%d'><i>%d</i><b>Player %d</b><span>%d</span></div>" % [p_i, p_i, p_i, 90000 - p_i * 7]


func _mode_a() -> void:
	# A1: a tooltip shows and hides (the pointer walks the cells): two boxes' worth of change per step, on a page of 300 and of 1,200 cells.
	for cells in [300, 1200]:
		var view := _make_view(_tip_page(cells))
		var els: Array = []
		for i in cells:
			els.append(view.get_element_by_id("c%d" % i))
		var hover := func(p_i: int) -> void:
			view.set_forced_state(els[p_i % cells], true, false, false)
		await _frames(2)
		_series("a.tooltip_hover", view, hover, {"cells": cells})
		# the same page, a change in place: one cell takes a class that changes colours only (the lower bound)
		var tint := func(p_i: int) -> void:
			els[p_i % cells].toggle_class("hot")
		view.set_forced_state(null, false, false, false)
		_series("a.cell_tint_in_place", view, tint, {"cells": cells})
		view.queue_free()
		await _frames(2)
	# A2: toasts come and go: one is added and the oldest removed once four stand (a stack on a HUD)
	for rows in [100, 400]:
		var view := _make_view(_list_page(rows))
		var toasts := view.get_element_by_id("toasts")
		var added: Array = []
		var toast := func(p_i: int) -> void:
			var e := view.create_element("div")
			e.add_class("toast")
			e.insert_adjacent_html("beforeend", "<b>Found a rusted key %d</b><span>Added to the inventory</span>" % p_i)
			toasts.append_child(e)
			added.append(e)
			if added.size() > 4:
				added.pop_front().remove()
		await _frames(2)
		_series("a.toast_stack", view, toast, {"page_rows": rows})
		# A3: a feed of rows: the newest row is added at the top of the list and the last one removed
		var list := view.get_element_by_id("list")
		var live: Array = []
		for i in rows:
			live.append(view.get_element_by_id("r%d" % i))
		var feed := func(p_i: int) -> void:
			var e := view.create_element("div")
			e.add_class("row")
			e.insert_adjacent_html("beforeend", "<i>%d</i><b>Player n%d</b><span>%d</span>" % [p_i, p_i, 70000 - p_i])
			list.insert_before(e, list.get_first_child())
			live.pop_back().remove()
			live.push_front(e)
		_series("a.list_feed", view, feed, {"page_rows": rows})
		# the lower bound for rows: the text of one row changes (the same boxes, other glyphs)
		var edit := func(p_i: int) -> void:
			live[(p_i * 7) % live.size()].get_last_child().set_attribute("title", str(p_i))
			live[(p_i * 7) % live.size()].toggle_class("hot")
		_series("a.row_class_in_place", view, edit, {"page_rows": rows})
		view.queue_free()
		await _frames(2)


# ---------------------------------------------------------------------------------------------------------------------------------
# b: many views
# ---------------------------------------------------------------------------------------------------------------------------------

const GHOST_CSS := """
body { margin: 0; }
.g { position: absolute; left: 4px; top: 4px; width: 88px; height: 88px; background: #e8e8ff; border: 2px solid #5560a0; border-radius: 44px 44px 8px 8px; box-shadow: 0 3px 8px #0006; }
.g i { position: absolute; left: 20px; top: 28px; width: 14px; height: 14px; border-radius: 7px; background: #112; }
.g i + i { left: 54px; }
.g b { position: absolute; left: 8px; top: 62px; width: 72px; text-align: center; font: 14px sans-serif; color: #223; font-weight: normal; }
"""


# The kinds of small page: a ghost (rounded box, shadow, two dots, a label), a chip (one plain rectangle) and a tag (a rounded
# rectangle with a border and a label, like a speech bubble or a name plate).
func _small_html(p_kind: String, p_i: int) -> String:
	match p_kind:
		"chip":
			return "<style>body{margin:0} .c{width:88px;height:30px;background:#38f}</style><div class='c'></div>"
		"tag":
			return "<style>body{margin:0} .t{margin:4px;width:80px;padding:6px;background:#223;border:2px solid #ffb000;border-radius:10px;color:#fff;font:14px sans-serif}</style><div class='t'>Tag %d</div>" % p_i
	return "<style>%s</style><div class='g'><i></i><i></i><b>Ghost %d</b></div>" % [GHOST_CSS, p_i]


func _small_in_one(p_kind: String, p_i: int) -> String:
	match p_kind:
		"chip":
			return "<div class='c' style='position:absolute;left:%dpx;top:%dpx'></div>" % [(p_i % 20) * 62, (p_i / 20) * 70]
		"tag":
			return "<div class='t' style='position:absolute;left:%dpx;top:%dpx'>Tag %d</div>" % [(p_i % 20) * 62, (p_i / 20) * 70, p_i]
	return "<div class='w' style='left:%dpx;top:%dpx'><div class='g'><i></i><i></i><b>Ghost %d</b></div></div>" % [(p_i % 20) * 62, (p_i / 20) * 70, p_i]


func _sample_frames(p_count: int, p_drive := Callable()) -> Dictionary:
	var vp := root.get_viewport_rid()
	var draws: Array = []
	var objs: Array = []
	var cpu: Array = []
	var proc: Array = []
	for i in p_count + 10:
		if p_drive.is_valid():
			p_drive.call(i)
		await process_frame
		if i >= 10:
			draws.append(RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_CANVAS, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME))
			objs.append(RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_CANVAS, RenderingServer.VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME))
			cpu.append(RenderingServer.viewport_get_measured_render_time_cpu(vp))
			proc.append(Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0)
	return {"draw_calls": _median(draws), "canvas_objects": _median(objs), "render_cpu_ms": snappedf(_median(cpu), 0.001), "process_ms": snappedf(_median(proc), 0.001)}


func _mode_b() -> void:
	var ctrl := Control.new()
	ctrl.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	root.add_child(ctrl)
	RenderingServer.viewport_set_measure_render_time(root.get_viewport_rid(), true)
	for kind in ["chip", "tag", "ghost"]:
		for n in [10, 50]:
			var mem0 := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED)
			var heap0 := HtmlView._get_malloc_memory_usage()
			# B1: N views of one small page each, like N ghosts or speech bubbles
			var views: Array[HtmlView] = []
			for i in n:
				var v := HtmlView.new()
				v.size = Vector2(96, 96)
				v.position = Vector2((i % 20) * 62, (i / 20) * 70)
				v.load_html_string(_small_html(kind, i))
				ctrl.add_child(v)
				views.append(v)
			await _frames(4)
			var items := 0
			var rows := 0
			for v in views:
				var p: Dictionary = v.get_paint_stats()
				items += int(p.items)
				rows += int(p.rows)
			var s: Dictionary = await _sample_frames(90)
			s["kind"] = kind
			s["views"] = n
			s["canvas_items"] = items
			s["data_texture_rows"] = rows
			s["video_mem_kb"] = (RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED) - mem0) / 1024
			s["heap_kb"] = (HtmlView._get_malloc_memory_usage() - heap0) / 1024
			_emit("b.separate_views", s)
			for v in views:
				v.queue_free()
			await _frames(3)
			# B2: one view holding the same N pictures (what perfect sharing would reach: one texture, one material, one canvas item tree)
			mem0 = RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED)
			heap0 = HtmlView._get_malloc_memory_usage()
			var h := "<style>%s .w{position:absolute;width:96px;height:96px} .c{width:88px;height:30px;background:#38f} .t{width:80px;padding:6px;background:#223;border:2px solid #ffb000;border-radius:10px;color:#fff;font:14px sans-serif}</style>" % GHOST_CSS
			for i in n:
				h += _small_in_one(kind, i)
			var one := HtmlView.new()
			one.size = Vector2(1280, 400)
			one.load_html_string(h)
			ctrl.add_child(one)
			await _frames(4)
			var s2: Dictionary = await _sample_frames(90)
			s2["kind"] = kind
			s2["views"] = 1
			s2["pictures"] = n
			s2["canvas_items"] = int(one.get_paint_stats().items)
			s2["data_texture_rows"] = int(one.get_paint_stats().rows)
			s2["video_mem_kb"] = (RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED) - mem0) / 1024
			s2["heap_kb"] = (HtmlView._get_malloc_memory_usage() - heap0) / 1024
			_emit("b.one_view_n_copies", s2)
			one.queue_free()
			await _frames(3)


# ---------------------------------------------------------------------------------------------------------------------------------
# d: idle views
# ---------------------------------------------------------------------------------------------------------------------------------

func _process_ms(p_frames: int) -> float:
	var vals: Array = []
	for i in p_frames + 20:
		await process_frame
		if i >= 20:
			vals.append(Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0)
	return _median(vals)


func _mode_d() -> void:
	var ctrl := Control.new()
	root.add_child(ctrl)
	await _frames(5)
	var base := 0.0
	for take in 3:
		base = minf(base if take > 0 else 1e9, await _process_ms(120))
	_emit("d.baseline_no_views", {"process_ms": snappedf(base, 0.0001)})
	for n in [1, 10, 50, 100, 200]:
		var views: Array[HtmlView] = []
		for i in n:
			var v := HtmlView.new()
			v.size = Vector2(96, 96)
			v.load_html_string(_small_html("ghost", i))
			ctrl.add_child(v)
			views.append(v)
		await _frames(6)
		var t := 1e9
		for take in 3:
			t = minf(t, await _process_ms(120))
		var per_us: float = (t - base) * 1000.0 / n
		# the same views, hidden: they flush no bindings and run no stages, but still tick
		for v in views:
			v.visible = false
		await _frames(4)
		var th := 1e9
		for take in 3:
			th = minf(th, await _process_ms(120))
		# a direct call of the frame step, without the tree's notification
		for v in views:
			v.visible = true
			v._set_manual_clock(true)
		await _frames(4)
		var t0 := Time.get_ticks_usec()
		for k in 200:
			for v in views:
				v._process_frame_for_test((0.016) * 1000.0)
		var direct_us: float = float(Time.get_ticks_usec() - t0) / (200.0 * n)
		_emit("d.idle_views", {"views": n, "process_ms": snappedf(t, 0.0001), "per_view_us": snappedf(per_us, 0.01), "hidden_process_ms": snappedf(th, 0.0001), "hidden_per_view_us": snappedf((th - base) * 1000.0 / n, 0.01), "direct_frame_step_us": snappedf(direct_us, 0.01)})
		for v in views:
			v.queue_free()
		await _frames(4)


# ---------------------------------------------------------------------------------------------------------------------------------
# e: counters
# ---------------------------------------------------------------------------------------------------------------------------------

const COUNTER_CSS := """
body { margin: 0; background: #11151f; color: #dde; font: 16px sans-serif; counter-reset: n; }
.item { counter-increment: n; display: block; height: 20px; padding: 0 10px; }
.item::before { content: counter(n) '. '; color: #ffb000; }
.plain { display: block; height: 20px; padding: 0 10px; }
.pitem { display: block; height: 20px; padding: 0 10px; }
.pitem::before { counter-increment: n; content: counter(n) '. '; color: #ffb000; }
#side { position: absolute; right: 10px; top: 10px; width: 200px; padding: 10px; background: #222a3c; }
.hot { color: #fff; background: #335; }
"""


func _counter_page(p_items: int, p_kind: String) -> String:
	var h := "<style>%s #hot ol{margin:0;padding:0;list-style:none} #hot li{height:20px}</style><div id='side'>side</div>" % COUNTER_CSS
	match p_kind:
		"ordered_list":
			h += "<ol id='list'>"
			for i in p_items:
				h += "<li id='i%d'>Row %d</li>" % [i, i]
			return h + "</ol>"
		"small_ol_on_big_page":
			# a page of plain rows (no counters) and a ten-item <ol> (a hotbar, a chat log) at the end of it
			h += "<div>"
			for i in p_items:
				h += "<div class='plain'>Plain %d</div>" % i
			h += "</div><div id='hot'><ol id='list'>"
			for i in 10:
				h += "<li id='i%d'>Slot %d</li>" % [i, i]
			return h + "</ol></div>"
	var cls := "pitem" if p_kind == "pseudo_counter" else "item"
	h += "<div id='list'>"
	for i in p_items:
		h += "<div class='%s' id='i%d'>Row %d</div>" % [cls, i, i]
	return h + "</div>"


func _mode_e() -> void:
	for items in [500, 2000]:
		for kind in ["counter", "pseudo_counter", "ordered_list", "bare_ol", "small_ol_on_big_page", "none"]:
			var html := _counter_page(items, "counter" if kind == "none" else ("ordered_list" if kind == "bare_ol" else kind))
			if kind == "bare_ol":
				html = html.replace("counter-reset: n;", "")
			if kind == "none":
				html = html.replace("counter-increment: n;", "").replace("content: counter(n) '. ';", "content: '- ';").replace("counter-reset: n;", "")
			var view := _make_view(html)
			var list := view.get_element_by_id("list")
			var side := view.get_element_by_id("side")
			var count: int = 10 if kind == "small_ol_on_big_page" else items
			var extra := {"rows": items, "page": kind}
			var cls := "item" if kind == "counter" or kind == "none" else ("pitem" if kind == "pseudo_counter" else "")
			var tag := "li" if kind == "ordered_list" or kind == "bare_ol" or kind == "small_ol_on_big_page" else "div"
			var first := list.get_first_child()
			var toggle := func(p_i: int) -> void:
				first.toggle_class("hot")
			_series("e.toggle_class_one_row", view, toggle, extra)
			var side_edit := func(p_i: int) -> void:
				side.toggle_class("hot")
			_series("e.toggle_class_outside_list", view, side_edit, extra)
			# a modal dialog in the top layer: the counters' partial layout is off while one stands
			if kind == "counter" or kind == "small_ol_on_big_page":
				view.get_body().insert_adjacent_html("beforeend", "<dialog id='dlg'>modal</dialog>")
				view.update_now()
				var dlg := view.get_element_by_id("dlg")
				dlg.show_modal()
				view.update_now()
				_series("e.toggle_class_one_row_modal_open", view, toggle, extra)
				dlg.close()
				dlg.remove()
				view.update_now()
			# one row changes its size, or its text gets longer (a score, a state), or the last row hides and shows again
			var mid := list.get_first_child().get_next_sibling().get_next_sibling().get_next_sibling()
			var resize := func(p_i: int) -> void:
				mid.set_style("height", "%dpx" % (20 + p_i % 5))
			_series("e.height_of_one_row", view, resize, extra)
			var longer := func(p_i: int) -> void:
				mid.text_content = "Row %d" % (p_i % 2 * 1000 + 7) if p_i % 3 else "Row with a rather longer text %d" % p_i
			_series("e.text_of_one_row", view, longer, extra)
			var make_row := func(p_i: int) -> HtmlElement:
				var e := view.create_element(tag)
				if not cls.is_empty():
					e.add_class(cls)
				e.insert_adjacent_html("beforeend", "New %d" % p_i)
				return e
			var append_row := func(p_i: int) -> void:
				list.append_child(make_row.call(p_i))
			_series("e.append_row_at_end", view, append_row, extra)
			var insert_row := func(p_i: int) -> void:
				list.insert_before(make_row.call(p_i), list.get_first_child().get_next_sibling().get_next_sibling())
			_series("e.insert_row_near_top", view, insert_row, extra)
			var remove_row := func(p_i: int) -> void:
				list.get_first_child().get_next_sibling().get_next_sibling().remove()
			_series("e.remove_row_near_top", view, remove_row, extra)
			view.queue_free()
			await _frames(2)


# ---------------------------------------------------------------------------------------------------------------------------------
# kit: the kit's screens
# ---------------------------------------------------------------------------------------------------------------------------------

func _mode_kit() -> void:
	var Kit := load("res://ui_kit/kit.gd")
	Kit.get_instance().settings.delete_file()
	Kit.get_instance().input.delete_file()
	var screens := {
		"main_menu": "res://ui_kit/screens/main_menu.gd",
		"pause_menu": "res://ui_kit/screens/pause_menu.gd",
		"hud": "res://ui_kit/screens/hud.gd",
		"inventory": "res://ui_kit/screens/inventory.gd",
		"settings": "res://ui_kit/screens/settings.gd",
		"shop": "res://ui_kit/screens/shop.gd",
		"save_slots": "res://ui_kit/screens/save_slots.gd",
		"leaderboard": "res://ui_kit/screens/leaderboard.gd",
		"credits": "res://ui_kit/screens/credits.gd",
		"loading": "res://ui_kit/screens/loading.gd",
		"game_over": "res://ui_kit/screens/game_over.gd",
		"dialogue": "res://ui_kit/screens/dialogue.gd",
	}
	var holder := Control.new()
	holder.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	root.add_child(holder)
	for name in screens:
		var s: HtmlView = load(screens[name]).new()
		s.size = Vector2(1280, 720)
		var t0 := Time.get_ticks_usec()
		holder.add_child(s)
		s.update_now()
		var first_us := Time.get_ticks_usec() - t0
		var first: Dictionary = s.get_update_stats()
		await _frames(8)
		var st: Dictionary = s.get_update_stats()
		var p: Dictionary = s.get_paint_stats()
		_emit("kit.screen", {"screen": name, "first_update_us": first_us, "first_style_us": first.style, "first_layout_us": first.layout, "first_list_us": first.display_list, "first_paint_us": first.paint, "elements": st.elements, "boxes": st.boxes, "ops": st.display_ops, "items": p.items, "rows": p.rows, "offscreen_passes": p.offscreen_passes})
		s.queue_free()
		await _frames(3)
	# the HUD's toast feed, as the game drives it (a bound list: rows come and go)
	var hud: HtmlView = load("res://ui_kit/screens/hud.gd").new()
	hud.size = Vector2(1280, 720)
	holder.add_child(hud)
	hud.update_now()
	await _frames(4)
	var toast := func(p_i: int) -> void:
		hud.notify("Found a rusted key %d" % p_i, "warning")
	_series("kit.hud_toast_added", hud, toast)
	hud.queue_free()


# For the build queue's A/B (task 630): the cases that the change in layout/box_tree.cpp moves, on 1,000-row pages, as one BENCH_RESULT line
# of medians in microseconds: a row that changes size and a row that comes at the end, in rows that count themselves (a counter on the row), in
# the items of an <ol> and in a page without counters.
func _mode_ebench() -> void:
	var res := {}
	for kind in ["counter", "ordered_list", "none"]:
		var html := _counter_page(1000, "counter" if kind == "none" else kind)
		if kind == "none":
			html = html.replace("counter-increment: n;", "").replace("content: counter(n) '. ';", "content: '- ';").replace("counter-reset: n;", "")
		var view := _make_view(html)
		var list := view.get_element_by_id("list")
		var mid := list.get_first_child().get_next_sibling().get_next_sibling().get_next_sibling()
		var tag := "li" if kind == "ordered_list" else "div"
		var resize := func(p_i: int) -> void:
			mid.set_style("height", "%dpx" % (20 + p_i % 5))
		var r1 := _series("ebench.height", view, resize, {"page": kind})
		var append_row := func(p_i: int) -> void:
			var e := view.create_element(tag)
			if tag == "div":
				e.add_class("item")
			e.insert_adjacent_html("beforeend", "New %d" % p_i)
			list.append_child(e)
		var r2 := _series("ebench.append", view, append_row, {"page": kind})
		res[kind + "_height_us"] = r1.total_us
		res[kind + "_append_us"] = r2.total_us
		view.queue_free()
		await _frames(2)
	print("BENCH_RESULT ", JSON.stringify({"e630": res}))


# Task 789: what rebuilding every row of a list costs, as a ground truth for what a counter renumbering can save: every row's font size
# changes at once (the texts stay, so their paragraphs are cached), on pages with counters of each kind and on one with none.
func _mode_x() -> void:
	for kind in ["none", "counter", "pseudo_counter", "ordered_list", "bare_ol"]:
		var html := _counter_page(2000, "counter" if kind == "none" else ("ordered_list" if kind == "bare_ol" else kind))
		if kind == "bare_ol":
			html = html.replace("counter-reset: n;", "")
		if kind == "none":
			html = html.replace("counter-increment: n;", "").replace("content: counter(n) '. ';", "content: '- ';").replace("counter-reset: n;", "")
		var view := _make_view(html)
		var list := view.get_element_by_id("list")
		var all := []
		var c := list.get_first_child()
		while c:
			all.append(c)
			c = c.get_next_sibling()
		var every_font := func(p_i: int) -> void:
			for e in all:
				e.set_style("font-size", "%.2fpx" % (16.0 + (p_i % 2)))
		_series("x.every_row_font_size", view, every_font, {"rows": 2000, "page": kind})
		view.queue_free()
		await _frames(2)


# Task 789: which earlier edit makes a row put in near the top lay out in full (the series of `e`, one kind at a time).
func _mode_y() -> void:
	for variant in ["none", "resize", "text", "append", "toggle", "all"]:
		var html := _counter_page(1000, "counter")
		var view := _make_view(html)
		var list := view.get_element_by_id("list")
		var mid := list.get_first_child().get_next_sibling().get_next_sibling().get_next_sibling()
		var first := list.get_first_child()
		if variant in ["resize", "all"]:
			_series("y.pre_resize", view, func(p_i: int) -> void: mid.set_style("height", "%dpx" % (20 + p_i % 5)), {"page": variant})
		if variant in ["text", "all"]:
			_series("y.pre_text", view, func(p_i: int) -> void: mid.text_content = "Row %d" % (p_i % 2 * 1000 + 7) if p_i % 3 else "Row with a rather longer text %d" % p_i, {"page": variant})
		if variant in ["append", "all"]:
			_series("y.pre_append", view, func(p_i: int) -> void:
				var e := view.create_element("div")
				e.add_class("item")
				e.insert_adjacent_html("beforeend", "New %d" % p_i)
				list.append_child(e), {"page": variant})
		if variant in ["toggle", "all"]:
			_series("y.pre_toggle", view, func(p_i: int) -> void: first.toggle_class("hot"), {"page": variant})
		var insert_row := func(p_i: int) -> void:
			var e := view.create_element("div")
			e.add_class("item")
			e.insert_adjacent_html("beforeend", "New %d" % p_i)
			list.insert_before(e, list.get_first_child().get_next_sibling().get_next_sibling())
		_series("y.insert_row_near_top", view, insert_row, {"rows": 1000, "page": variant})
		view.queue_free()
		await _frames(2)


# For the build queue's A/B (task 789): a row put in, hidden or taken out near the end, in the middle and near the top of a counted list, two rows in a
# frame, the items of a bare <ol>, and a small <ol> on a big page, as one BENCH_RESULT line of medians in microseconds (the control: no counters).
func _mode_ebench789() -> void:
	var res := {}
	var rows := 1000
	for kind in ["counter", "ordered_list", "bare_ol", "small_ol_on_big_page", "none"]:
		var html := _counter_page(rows, "counter" if kind == "none" else ("ordered_list" if kind == "bare_ol" else kind))
		if kind == "bare_ol":
			html = html.replace("counter-reset: n;", "")
		if kind == "none":
			html = html.replace("counter-increment: n;", "").replace("content: counter(n) '. ';", "content: '- ';").replace("counter-reset: n;", "")
		var view := _make_view(html)
		var list := view.get_element_by_id("list")
		var tag := "li" if kind == "ordered_list" or kind == "bare_ol" or kind == "small_ol_on_big_page" else "div"
		var cls := "item" if kind == "counter" or kind == "none" else ""
		var size := 10 if kind == "small_ol_on_big_page" else rows
		var make_row := func(p_i: int) -> HtmlElement:
			var e := view.create_element(tag)
			if not cls.is_empty():
				e.add_class(cls)
			e.insert_adjacent_html("beforeend", "New %d" % p_i)
			return e
		var nth := func(p_n: int) -> HtmlElement:
			var c := list.get_first_child()
			for k in p_n:
				c = c.get_next_sibling()
			return c
		# (the rows put in stay: the list grows by the steps, a few dozen)
		var put_in := func(p_at: int, p_i: int) -> void:
			list.insert_before(make_row.call(p_i), nth.call(p_at))
		var near_end := func(p_i: int) -> void:
			put_in.call(size - 6, p_i)
		var middle := func(p_i: int) -> void:
			put_in.call(size / 2, p_i)
		var top := func(p_i: int) -> void:
			put_in.call(2, p_i)
		var hide_end := func(p_i: int) -> void:
			nth.call(size - 8).set_style("display", "none" if p_i % 2 == 0 else "list-item" if tag == "li" else "block")
		var two := func(p_i: int) -> void:
			put_in.call(size - 14, p_i)
			put_in.call(size - 4, p_i)
		var append := func(p_i: int) -> void:
			list.append_child(make_row.call(p_i))
		var cases := {"insert_end": near_end, "insert_middle": middle, "insert_top": top, "hide_end": hide_end, "two_rows": two, "append": append}
		for name in cases:
			if kind == "small_ol_on_big_page" and name in ["insert_middle", "two_rows"]:
				continue
			var r := _series("ebench789." + name, view, cases[name], {"page": kind})
			res["%s_%s_us" % [kind, name]] = r.total_us
		view.queue_free()
		await _frames(2)
	print("BENCH_RESULT ", JSON.stringify({"e789": res}))


# Task 620: the paint rows, before and after the incremental paint bail-out reasons and the split of try_incremental_build() and
# _build_specs_chunks(): the display list and paint stages of a hover on a 1,200 cell page, a scroll step of a 800 row list, one row of
# it changed, and every row repainted (a class on the list that changes each row's background). `list_paint_us` of each is what decides.
func _mode_ebench620() -> void:
	var res := {}
	# hover: the highlight moves from one cell to the next
	var view := _make_view(_tip_page(1200))
	var prev := [-1]
	var hover := func(p_i: int) -> void:
		if prev[0] >= 0:
			view.get_element_by_id("c%d" % prev[0]).remove_class("hot")
		prev[0] = (p_i * 7) % 1200
		view.get_element_by_id("c%d" % prev[0]).add_class("hot")
	var r := _series("ebench620.hover", view, hover, {})
	res["hover_us"] = r.list_us + r.paint_us
	res["hover_list_us"] = r.list_us
	view.queue_free()
	await _frames(2)
	# a list in a scroller: a scroll step, one row changed, every row repainted
	view = _make_view(_list_page(800))
	var list := view.get_element_by_id("list")
	var scroll := func(p_i: int) -> void:
		list.scroll_to(Vector2(0, 40.0 * (p_i % 60)), 1)
	r = _series("ebench620.scroll", view, scroll, {})
	res["scroll_us"] = r.list_us + r.paint_us
	var one_row := func(p_i: int) -> void:
		view.get_element_by_id("r400").set_style("background", "#%02x2030" % (40 + p_i % 100))
	r = _series("ebench620.one_row", view, one_row, {})
	res["one_row_us"] = r.list_us + r.paint_us
	var all_rows := func(p_i: int) -> void:
		list.set_style("color", "#%02xe8f0" % (160 + p_i % 90))
	r = _series("ebench620.all_rows", view, all_rows, {})
	res["all_rows_us"] = r.list_us + r.paint_us
	view.queue_free()
	await _frames(2)
	print("BENCH_RESULT ", JSON.stringify({"e620": res}))
