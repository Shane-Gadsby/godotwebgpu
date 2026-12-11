extends Control
# Gate G3 (webgpu_notes/TASKS.md 2.92): 1,000 elements styled and laid out in under 2 ms in a single-threaded wasm export.
# Times a cold pass (a fresh document: style, layout, display list and canvas items), and edits, inside the engine, with
# HtmlView.update_now() and HtmlView.get_update_timings(), many repetitions, median. The same project runs natively
# (headless) and in a web export; run.sh in the folder above does both and prints one table.

const REPS := 40
const WARMUP := 6

var view: HtmlView

func game_css() -> String:
	return """
:root { --accent: #ffb000; --panel: #1d2330; --slot: #2b3243; --gap: 4px; --text: #e8ecf4; --hp: #d03a3a; }
* { box-sizing: border-box; }
body { margin: 0; font-size: 14px; color: var(--text); background: #0d1017; }
.hud { position: relative; display: flex; flex-direction: row; justify-content: space-between; align-items: center; width: 1280px; height: 64px; padding: 8px 16px; background: var(--panel); }
.hud .panel { display: flex; align-items: center; width: 220px; height: 40px; padding: 0 12px; border-radius: 6px; background: #151a24; border: 1px solid #333c52; }
.hud .panel .label { color: #8a93a8; margin-right: 8px; font-size: 12px; text-transform: uppercase; }
.hud .panel .value { font-weight: bold; color: var(--accent); }
.hud .bar { width: 220px; height: 16px; border-radius: 8px; background: #3a1f1f; overflow: hidden; }
.hud .bar .fill { width: 70%; height: 100%; background: var(--hp); transition: width 0.2s ease; }
.hud .bar.mana .fill { background: #3a6fd0; }
.hud .score { width: 260px; height: 40px; }
.hud .minimap { width: 48px; height: 48px; border: 2px solid var(--accent); border-radius: 24px; }
.wrap { display: flex; flex-direction: row; gap: 16px; padding: 16px; }
#inventory { display: grid; grid-template-columns: repeat(10, 56px); grid-auto-rows: 56px; gap: var(--gap); padding: 8px; background: var(--panel); border-radius: 8px; width: 620px; }
.slot { position: relative; width: 56px; height: 56px; background: var(--slot); border: 2px solid transparent; border-radius: 6px; overflow: hidden; transition: background-color 0.15s, border-color 0.15s; }
.slot:hover { background: #3a4560; border-color: var(--accent); }
.slot.selected { border-color: #fff; background: #4a5578; }
.slot.rare { border-color: #4a7bd0; }
.slot.epic { border-color: #a35bd6; }
.slot.legendary { border-color: var(--accent); }
.slot.locked { opacity: 0.4; }
.slot .icon { width: 40px; height: 40px; margin: 4px; border-radius: 4px; background: linear-gradient(#556, #334); }
.slot .count { position: absolute; right: 4px; bottom: 2px; font-size: 11px; font-weight: bold; text-shadow: 0 1px 0 #000; }
.slot .tooltip { display: none; position: absolute; left: 60px; top: 0; width: 160px; padding: 6px; background: #000; color: #fff; z-index: 5; }
.slot:hover .tooltip { display: block; }
#list { flex: 1 1 auto; display: flex; flex-direction: column; background: var(--panel); border-radius: 8px; padding: 8px; }
.row { display: flex; flex-direction: row; align-items: center; justify-content: space-between; height: 28px; padding: 0 8px; border-bottom: 1px solid #263044; }
.row:nth-child(odd) { background: #181e2b; }
.row:hover { background: #26304a; }
.row.flash { background: #702020; }
.row .name { flex: 1 1 auto; color: var(--text); }
.row .qty { width: 60px; text-align: right; color: var(--accent); }
.row .tag { color: #8a93a8; font-size: 11px; }
.row.active .name { color: var(--accent); font-weight: bold; }
.small { font-size: 11px; }
.title { font-size: 18px; font-weight: bold; margin: 0 0 8px 0; }
"""

func game_html() -> String:
	var h := "<div class='hud'>"
	h += "<div class='panel'><span class='label'>HP</span><span class='value' id='hpval'>100</span></div>"
	h += "<div class='bar'><div class='fill' id='hpfill'></div></div>"
	h += "<div class='bar mana'><div class='fill'></div></div>"
	h += "<div class='panel score'><span class='label'>Score</span><span class='value' id='score'>0</span></div>"
	h += "<div class='minimap'></div></div>"
	h += "<div class='wrap'><div id='inventory'>"
	var rarity := ["", " rare", " epic", " legendary", ""]
	for i in 200:
		h += "<div class='slot%s%s' id='s%d'><div class='icon'></div><span class='count'>%d</span><div class='tooltip'>Item %d of the set</div></div>" % [rarity[i % 5], " locked" if i % 17 == 0 else "", i, 1 + i % 99, i]
	h += "</div><div id='list'><div class='title'>Quests</div>"
	for i in 100:
		h += "<div class='row%s' id='r%d'><span class='name'>Quest number %d</span><span class='tag small'>lv %d</span><span class='qty'>%d</span></div>" % [" active" if i % 9 == 0 else "", i, i, 1 + i % 30, i * 3]
	h += "</div></div>"
	return h

func list_css() -> String:
	return """
:root { --accent: #ffb000; }
body { margin: 0; font-size: 14px; color: #e8ecf4; background: #0d1017; }
#board { list-style: none; margin: 0; padding: 8px; width: 600px; background: #1d2330; }
.entry { display: flex; flex-direction: row; align-items: center; height: 28px; padding: 0 8px; border-bottom: 1px solid #263044; }
.entry:nth-child(odd) { background: #181e2b; }
.entry:hover { background: #26304a; }
.entry.me { color: var(--accent); font-weight: bold; }
.entry:first-child { border-top: 1px solid #44506c; }
.rank { width: 48px; color: #8a93a8; }
.who { flex: 1 1 auto; }
.score { width: 80px; text-align: right; }
.badge { width: 16px; height: 16px; margin-left: 8px; background: #3a4560; border-radius: 8px; }
"""

func list_html(p_rows: int) -> String:
	var h := "<ul id='board'>"
	for i in p_rows:
		h += "<li class='entry%s' id='e%d' data-rank='%d'><span class='rank'>%d</span><span class='who'>Player %d</span><span class='score'>%d</span><span class='badge'>x</span></li>" % [" me" if i % 7 == 0 else "", i, i, i + 1, i, 100000 - i * 7]
	h += "</ul>"
	return h

func median(p_values: Array) -> float:
	var sorted := p_values.duplicate()
	sorted.sort()
	return float(sorted[sorted.size() / 2])

func count_elements(p_root: HtmlElement) -> int:
	var n := 1
	for c in p_root.get_children():
		n += count_elements(c)
	return n

# Median of each stage over p_reps runs of p_op, in milliseconds. p_op returns the update_now() wall time in microseconds.
func measure(p_op: Callable, p_prepare: Callable = Callable()) -> Dictionary:
	var totals := []
	var stages := {"sheets": [], "style": [], "layout": [], "display_list": [], "paint": [], "other": []}
	for i in WARMUP + REPS:
		if p_prepare.is_valid():
			p_prepare.call(i)
		var t: int = p_op.call(i)
		if i >= WARMUP:
			totals.append(t)
			var d := view.get_update_timings()
			var listed := 0
			for k in d:
				stages[k].append(d[k])
				listed += d[k]
			stages["other"].append(t - listed) # Minimum size, scroll offsets, slots, dirty scan.
	var out := {"total_ms": median(totals) / 1000.0}
	for k in stages:
		out[k + "_ms"] = median(stages[k]) / 1000.0
	return out

var cur_html := ""
var cur_css := ""
var flip := false
var edit_element: HtmlElement
var edit_class := ""

func timed_update() -> int:
	var t0 := Time.get_ticks_usec()
	view.update_now()
	return Time.get_ticks_usec() - t0

func load_current() -> void:
	view.clear_stylesheet_strings()
	view.load_html_string(cur_html)
	view.add_stylesheet_string(cur_css)

func op_update(_i: int) -> int:
	return timed_update()

func op_toggle(_i: int) -> int:
	edit_element.toggle_class(edit_class)
	return timed_update()

func prep_cold(_i: int) -> void:
	load_current() # A fresh document and its stylesheet text: parse, rule index, style, layout, display list, canvas items.

func prep_resize(_i: int) -> void:
	flip = not flip # A viewport change restyles and relays out everything (and rebuilds the rule index for the media environment).
	view.size = Vector2(1280, 720) if flip else Vector2(1281, 720)

func run_page(p_html: String, p_css: String, p_edits: Array) -> Dictionary:
	cur_html = p_html
	cur_css = p_css
	load_current()
	view.update_now()
	var r := {"elements": count_elements(view.get_document_element())}
	r["cold"] = measure(op_update, prep_cold)
	load_current()
	view.update_now()
	r["viewport_change"] = measure(op_update, prep_resize)
	for e in p_edits:
		edit_element = view.get_element_by_id(e[0])
		edit_class = e[1]
		r["edit " + e[0] + " " + e[1]] = measure(op_toggle)
	# The same without the control's minimum size: "other" above is mostly the second layout that measures it.
	view.content_minimum_size = false
	r["cold, no min size"] = measure(op_update, prep_cold)
	load_current()
	view.update_now()
	edit_element = view.get_element_by_id(p_edits[0][0])
	edit_class = p_edits[0][1]
	r["edit " + p_edits[0][0] + ", no min size"] = measure(op_toggle)
	view.content_minimum_size = true
	return r

func _ready() -> void:
	view = HtmlView.new()
	view.size = Vector2(1280, 720)
	add_child(view)
	# Two frames first: the engine, the font and the canvas are warm.
	await get_tree().process_frame
	await get_tree().process_frame
	var result := {"engine": Engine.get_version_info().get("string", ""), "os": OS.get_name(), "web": OS.has_feature("web")}
	result["game"] = run_page(game_html(), game_css(), [["s43", "selected"], ["r61", "flash"], ["hpval", "accent"]])
	result["list2000"] = run_page(list_html(2000), list_css(), [["e10", "me"]])
	var text := JSON.stringify(result)
	print("PERF_RESULT ", text)
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.PERF_RESULT = " + JSON.stringify(text) + "; window.PERF_DONE = true;")
	else:
		get_tree().quit()
