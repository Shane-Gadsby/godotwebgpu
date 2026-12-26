# A page a script changes every frame, for hundreds of frames, must look like the same page made in its last state: everything that writes
# a frame's change in place (styles, box ids, painter buckets, rows of the painter's data texture) is compared with a page that never
# changed, pixel for pixel. Run by run.sh.
extends SceneTree

const SIZE := Vector2i(800, 480)
const PAGE := """<style>
body { margin: 0; background: #14181f; color: #e8ecf2; font: 14px Inter; }
.row { display: flex; gap: 6px; margin: 4px; align-items: center; }
.cell { width: 86px; height: 34px; border: 1px solid #4a5a70; border-radius: 6px; background: #222c3a; position: relative; overflow: hidden; }
.fill { height: 100%; width: 50%; border-radius: 5px; background: linear-gradient(#58c08a, #2f7a57); }
.tag { position: absolute; left: 4px; top: 8px; }
.dot { position: absolute; width: 8px; height: 8px; border-radius: 50%; background: #ffb347; left: 10px; top: 12px; }
input { width: 160px; }
.plain .cell, .plain .fill { border-radius: 0; overflow: visible; }
.plain .fill { background: #2f7a57; }
.bars .cell { overflow: visible; }
.bars .fill { background: #2f7a57; overflow: hidden; white-space: nowrap; box-sizing: border-box; padding: 8px 0 0 8px; }
.bars .tag, .bars .dot { display: none; }
.bars.shown .fill { overflow: visible; }
</style><div id="root"></div>"""

const CELLS := 72

func _initialize() -> void:
	_run()

# A plain page has no rounded clips, so its boxes are drawn in buckets that are written over in place. A page of bars has one in every cell,
# whose rectangle is.
func _build(kind: String) -> Control:
	var view: Control = ClassDB.instantiate("HtmlView")
	view.size = SIZE
	var html := ""
	for i in CELLS:
		if i % 8 == 0:
			html += ("</div>" if i else "") + "<div class='row'>"
		html += "<div class='cell' id='c%d'><div class='fill' id='f%d'></div><span class='tag' id='t%d'>%d</span><i class='dot' id='d%d'></i></div>" % [i, i, i, 100 + i, i]
	html += "</div><div class='row'><input type='range' id='r' min='0' max='100' value='10'><progress id='p' max='100' value='10'></progress></div>"
	root.add_child(view)
	view.call("load_html_string", PAGE.replace("<div id=\"root\"></div>", "<div class='%s'>%s</div>" % [kind, html]), "res://live.html")
	return view

# The state of the page is a list of writes by key: the last of each is what a page that never changed is given.
func _apply(view: Control, key: String, value: String) -> void:
	var parts := key.split("/")
	var el: Object = view.call("query_selector", "#" + parts[0])
	match parts[1]:
		"text":
			el.set("text_content", value)
		"value":
			el.call("set_attribute", "value", value)
		_:
			el.call("set_style", parts[1], value)

func _shot(view: Control) -> Image:
	view.visible = true
	for i in 4:
		await process_frame
	await RenderingServer.frame_post_draw
	return root.get_texture().get_image()

func _run() -> void:
	root.size = SIZE
	await process_frame
	var rng := RandomNumberGenerator.new()
	var failures := 0
	for seed in 15:
		# Seed 14 is seed 13's writes on bars that clip nothing: boxes that share runs with their neighbours from the start.
		rng.seed = 14 if seed == 14 else seed + 1
		var state := {}
		var plain := seed >= 6
		var bars := seed >= 12
		var kind := "bars shown" if seed == 14 else ("bars" if bars else ("plain" if plain else ""))
		var live := _build(kind)
		# Few changes a frame (a part of the data texture is uploaded) and many (the whole of it).
		var per_frame: int = [1, 3, 8, 20, 60, 5, 1, 3, 8, 40, 1, 6, 2, 12, 12][seed]
		for frame in 120:
			for n in per_frame:
				var i := rng.randi() % CELLS
				var key := ""
				var value := ""
				# A plain page stays one: no cell is hidden or made a layer. Seeds 10 and 11 change colors alone, which never walks the whole list:
				# any other change would, and would put right what the short way got wrong.
				if bars:
					# Mostly wide enough to keep the label out of the corners, at times not (the clip needs its mask then).
					key = "f%d/%s" % [i, ["width", "text", "background-color"][rng.randi() % 3]]
					match key.get_slice("/", 1):
						"width": value = "%d%%" % (rng.randi_range(0, 20) if rng.randi() % 200 == 0 else rng.randi_range(40, 100))
						"text": value = str(rng.randi_range(0, 99))
						_: value = Color.from_hsv(rng.randf(), 0.6, 0.7).to_html(false).insert(0, "#")
					state[key] = value
					_apply(live, key, value)
					continue
				match 5 if seed >= 10 else rng.randi() % (6 if plain else 9):
					0, 1: key = "f%d/width" % i; value = "%d%%" % rng.randi_range(0, 100)
					2: key = "t%d/text" % i; value = str(rng.randi_range(100, 999))
					3: key = "t%d/text" % i; value = ["", "a", "longer text", "x y"][rng.randi() % 4]
					4: key = "d%d/left" % i; value = "%dpx" % rng.randi_range(0, 76)
					5: key = "f%d/background-color" % i; value = Color.from_hsv(rng.randf(), 0.6, 0.7).to_html(false).insert(0, "#")
					6: key = "c%d/opacity" % i; value = ["1", "0.5"][rng.randi() % 2]
					7: key = "c%d/display" % i; value = ["block", "none"][int(rng.randi() % 6 == 0)]
					8: key = "r/value" if rng.randi() % 2 else "p/value"; value = str(rng.randi_range(0, 100))
				state[key] = value
				_apply(live, key, value)
			await process_frame
		var a: Image = await _shot(live)
		live.queue_free()
		await process_frame
		var fresh := _build(kind)
		for key in state:
			_apply(fresh, key, state[key])
		var b: Image = await _shot(fresh)
		fresh.queue_free()
		await process_frame
		var off := 0
		var seen := {}
		for y in SIZE.y:
			for x in SIZE.x:
				var p := a.get_pixel(x, y)
				seen[p.to_rgba32()] = true
				if p != b.get_pixel(x, y):
					off += 1
		var ok: bool = off == 0 and seen.size() > 50
		failures += 0 if ok else 1
		print("live: seed %d, %d changes a frame: %d pixels off, %d colors %s" % [seed, per_frame, off, seen.size(), "PASS" if ok else "FAIL"])
		if not ok and OS.has_environment("OUT"):
			a.save_png(OS.get_environment("OUT").path_join("live_%d.png" % seed))
			b.save_png(OS.get_environment("OUT").path_join("fresh_%d.png" % seed))
	print("live: ", "FAIL" if failures else "PASS")
	quit(1 if failures else 0)
