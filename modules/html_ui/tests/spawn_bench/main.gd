extends Node
# The cost of a view made while the game runs, as Tuckr's flying ghost makes it: a view of a few elements made in code (a document, a
# model, a size), added to the scene, and freed a moment later, one made every frame with at most eight alive (task 625).
# MODE: html (a new view each time, as a game does it), html_reuse (the same eight views loaded again: what a pool that only recycles
# the object would save), html_keep (the same views keep their page and take a new model: the most a pool that keeps the parsed page,
# the styles and the layout could save; the page is not reset, so its animation and old values leak: a measurement, not a feature),
# html_pool (HtmlView.from_pool() and release_to_pool(): the feature, with everything reset that makes a view equal a new one).
# NOSPAWN=1: the eight views are made once and nothing is spawned after, for the frame cost without spawning.
# Prints one `BENCH {...}` line: `spawn` (microseconds, from `HtmlView.new()` to `add_child()`), `frame` (microseconds of main thread CPU
# a frame, mean, median and 99th percentile) and `phases` (what the spawn is made of, mean microseconds).
const DIR := "user://spawn_bench"
const FRAMES := 400
var mode := OS.get_environment("MODE") if OS.get_environment("MODE") != "" else "html"
var nospawn := OS.get_environment("NOSPAWN") != ""
var warm := 140 if nospawn else 40
var live: Array = []
var spare: Array = []
var spawn_us: Array = []
var frame_cpu: Array = []
var phases := [0, 0, 0, 0, 0, 0]
var frames := 0
var last_cpu := 0
var page := ""

func write(file_name: String, text: String) -> void:
	var f := FileAccess.open(DIR.path_join(file_name), FileAccess.WRITE)
	f.store_string(text)

func cpu_us() -> int:
	var f := FileAccess.open("/proc/thread-self/schedstat", FileAccess.READ)
	return int(f.get_line().split(" ")[0].to_float() / 1000.0) if f else 0

func _ready() -> void:
	DirAccess.make_dir_recursive_absolute(DIR)
	var theme := "@font-face { font-family: \"Custombet\"; src: url(\"font.ttf\"); font-weight: 400; }\n@font-face { font-family: \"Custombet\"; src: url(\"font.ttf\"); font-weight: 700; }\nhtml {\n"
	for i in range(1, 43):
		theme += "\t--palette-%d: #%02x%02x%02x;\n" % [i, i * 5, 255 - i * 4, i * 3]
	theme += "}\nhtml {\n\t--game-font: \"Custombet\";\n\t--food-stroke: drop-shadow(1px 0 var(--palette-1)) drop-shadow(-1px 0 var(--palette-1)) drop-shadow(0 1px var(--palette-1)) drop-shadow(0 -1px var(--palette-1));\n}\nhtml, body { margin: 0; padding: 0; font-family: \"Custombet\"; }\n"
	write("theme.css", theme)
	write("ghost.css", ".ghost { display: flex; align-items: center; justify-content: center; height: 100vh; animation: ghost-fade 700ms linear forwards; }\n.ghost.held { opacity: 0.7; animation: none; }\n.ghost-food { position: relative; top: 0.1px; left: 0.1px; width: 35px; height: 35px; image-rendering: pixelated; filter: var(--food-stroke); }\n.ghost-money { color: var(--palette-21); font-family: var(--game-font); font-size: 32px; font-weight: bold; white-space: nowrap; filter: var(--food-stroke); }\n@keyframes ghost-fade { 0%, 85% { opacity: 0.7; } 100% { opacity: 0.2; } }\n")
	page = "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n<title>Ghost</title>\n<link rel=\"stylesheet\" href=\"theme.css\">\n<link rel=\"stylesheet\" href=\"ghost.css\">\n</head>\n<body>\n<div class=\"ghost\" bind:class.held=\"isHeld\">\n<img class=\"ghost-food\" bind:if=\"food\" bind:attr.src=\"food.texture.resource_path\" alt=\"\">\n<span class=\"ghost-money\" bind:if=\"not food\">+${{ money }}</span>\n</div>\n</body>\n</html>"
	write("ghost.html", page)
	var img := Image.create_empty(35, 35, false, Image.FORMAT_RGBA8)
	img.fill(Color(0.9, 0.5, 0.2))
	img.save_png(DIR.path_join("food.png"))
	DirAccess.copy_absolute("res://font.ttf", DIR.path_join("font.ttf"))
	var font := FontFile.new() # held for the whole run, as an exported project's imported fonts are
	font.load_dynamic_font(DIR.path_join("font.ttf"))
	font.take_over_path(DIR.path_join("font.ttf"))
	set_meta("font", font)
	last_cpu = cpu_us()

func make_ghost(food: bool) -> Node:
	var t0 := Time.get_ticks_usec()
	var view: HtmlView
	if mode == "html_pool":
		view = HtmlView.from_pool(DIR.path_join("ghost.html"))
	else:
		view = spare.pop_back() if mode != "html" and not spare.is_empty() else HtmlView.new()
	var t1 := Time.get_ticks_usec()
	if mode == "html_pool":
		pass
	elif mode != "html_keep" or not view.has_meta("used"):
		view.load_html_string(page, DIR.path_join("ghost.html"))
	if mode != "html_pool":
		view.set_meta("used", true) # (a view with metadata is not taken by the pool)
	var t2 := Time.get_ticks_usec()
	var model := {"money": 5, "isHeld": false, "food": null}
	view.set_model(model)
	view.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var t3 := Time.get_ticks_usec()
	view.size = Vector2(100, 45)
	var t4 := Time.get_ticks_usec()
	if food:
		model["food"] = {"texture": {"resource_path": DIR.path_join("food.png")}}
		view.notify_changed("food")
	var t5 := Time.get_ticks_usec()
	add_child(view)
	var t6 := Time.get_ticks_usec()
	if frames > warm:
		for i in 6:
			phases[i] += [t1 - t0, t2 - t1, t3 - t2, t4 - t3, t5 - t4, t6 - t5][i]
	return view

func _process(_delta: float) -> void:
	var cpu := cpu_us()
	if frames >= warm:
		frame_cpu.append(cpu - last_cpu)
	frames += 1
	if not (nospawn and frames > 8):
		var t0 := Time.get_ticks_usec()
		var view := make_ghost(frames % 2 == 0)
		if frames > warm:
			spawn_us.append(Time.get_ticks_usec() - t0)
		live.append(view)
		if live.size() > 8:
			var old: Node = live.pop_front()
			if mode == "html":
				old.queue_free()
			elif mode == "html_pool":
				remove_child(old)
				if not old.release_to_pool():
					push_error("the pool refused a view: " + old.get_pool_refusal())
					old.free()
			else:
				remove_child(old)
				spare.append(old)
	if frames >= warm + FRAMES:
		report()
		for view in live + spare:
			if is_instance_valid(view):
				view.free()
		HtmlView.clear_pool()
		get_tree().quit()
	last_cpu = cpu_us()

func pick(values: Array, share: float) -> int:
	if values.is_empty():
		return 0
	var sorted := values.duplicate()
	sorted.sort()
	return int(sorted[int(sorted.size() * share)])

func report() -> void:
	var sum := 0
	for x in frame_cpu:
		sum += x
	var names := ["new", "load", "model", "size", "notify", "add"]
	var parts := {}
	for i in 6:
		parts[names[i]] = int(phases[i] / float(FRAMES))
	print("BENCH ", JSON.stringify({"mode": mode, "spawn": {"p50": pick(spawn_us, 0.5), "p90": pick(spawn_us, 0.9)}, "frame": {"mean": sum / frame_cpu.size(), "p50": pick(frame_cpu, 0.5), "p99": pick(frame_cpu, 0.99)}, "phases": parts}))
