# The Control at child index 0 of an HtmlView must draw over the page's own backgrounds, like every later child.
# Reads the pixels of the window's viewport after a few frames. Prints "RESULT ..." lines; exit code 0 on a pass.
extends SceneTree

const HTML := """<!DOCTYPE html><html><head><style>
html, body { margin: 0; background: #ff0000 }
.page { position: relative; width: 400px; height: 200px; background: #ff0000 }
godot-slot { position: absolute; top: 20px; width: 60px; height: 60px }
#a { left: 20px } #b { left: 120px }
.marker { position: absolute; left: 220px; top: 20px; width: 60px; height: 60px; background: #333333 }
.marker > div { position: absolute; left: 10px; top: 10px; width: 20px; height: 20px; background: #00ff00 }
</style></head><body><div class="page">
<godot-slot id="a" name="a"></godot-slot><godot-slot id="b" name="b"></godot-slot>
<div class="marker"><div></div></div>
</div></body></html>"""

var _view: HtmlView
var _frames := 0


func _initialize() -> void:
	_view = HtmlView.new()
	_view.size = Vector2(400, 200)
	# Child 0 is added BEFORE any other child: this is the one that used to draw under the page.
	var a := ColorRect.new()
	a.name = "a"
	a.color = Color(0, 0, 1)
	_view.add_child(a)
	var b := ColorRect.new()
	b.name = "b"
	b.color = Color(0, 0, 1)
	_view.add_child(b)
	root.add_child(_view)
	_view.load_html_string(HTML)
	root.size = Vector2i(400, 200)


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames < 8:
		return false
	var image := root.get_texture().get_image()
	var ok := true
	var probes := {
		"child 0 over the page": [Vector2i(50, 50), Color(0, 0, 1)],
		"child 1 over the page": [Vector2i(150, 50), Color(0, 0, 1)],
		"page itself": [Vector2i(350, 150), Color(1, 0, 0)],
		"abs child of a plain relative parent": [Vector2i(240, 40), Color(0, 1, 0)],
		"relative parent behind it": [Vector2i(225, 25), Color(0.2, 0.2, 0.2)],
	}
	for key in probes:
		var p: Vector2i = probes[key][0]
		var want: Color = probes[key][1]
		var got := image.get_pixelv(p)
		var passed := absf(got.r - want.r) < 0.03 and absf(got.g - want.g) < 0.03 and absf(got.b - want.b) < 0.03
		print("RESULT ", "PASS " if passed else "FAIL ", key, " at ", p, " got ", got.to_html(false), " want ",
				want.to_html(false))
		ok = ok and passed
	quit(0 if ok else 1)
	return true
