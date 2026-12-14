extends Control
# The first frames of an HtmlView (task 203): a page that makes the painter build every one of its shaders (the full and the
# simple shader, rounded clips, a mask layer, a filter, a backdrop filter, a blend, a projection), and the time of each of the
# first frames. A shader that is not in the export's bake is compiled from GLSL when the first frame needs it, in wasm: that frame
# is hundreds of milliseconds long, and the engine's verbose log says "Shader cache miss" for it. The result goes to
# window.BAKE_RESULT (a web export) or stdout.

const FRAMES := 14

const PAGE := """
<style>
body { margin: 0; background: #202838; color: #fff; font: 16px sans-serif; }
.box { position: absolute; width: 180px; height: 110px; padding: 8px; box-sizing: border-box; }
#a { left: 10px; top: 10px; background: #345; }
#b { left: 210px; top: 10px; border: 3px dashed #fc0; background: #543; box-shadow: 4px 6px 8px #000; }
#c { left: 410px; top: 10px; overflow: hidden; border-radius: 24px; background: #264; }
#c div { width: 300px; height: 40px; background: #f80; }
#d { left: 610px; top: 10px; background: linear-gradient(#f0a, #0af); -webkit-mask-image: linear-gradient(#000, transparent); mask-image: linear-gradient(#000, transparent); }
#e { left: 10px; top: 150px; background: #a33; filter: blur(3px); }
#f { left: 210px; top: 150px; background: rgba(255, 255, 255, 0.2); backdrop-filter: blur(6px); }
#g { left: 410px; top: 150px; background: #3a6; mix-blend-mode: multiply; }
#h { left: 610px; top: 150px; background: #66d; transform: perspective(300px) rotateY(35deg); }
#bg { position: absolute; left: 390px; top: 130px; width: 440px; height: 140px; background: linear-gradient(90deg, #fa0, #0af); }
</style>
<div id="bg"></div>
<div class="box" id="a">plain text</div>
<div class="box" id="b">border and shadow</div>
<div class="box" id="c">rounded clip<div>child</div></div>
<div class="box" id="d">mask layer</div>
<div class="box" id="e">filter</div>
<div class="box" id="f">backdrop</div>
<div class="box" id="g">blend</div>
<div class="box" id="h">projection</div>
"""

var view: HtmlView
var stamps: Array[int] = []

func _ready() -> void:
	view = HtmlView.new()
	view.size = Vector2(1280, 720)
	add_child(view)
	# The engine, the font and the canvas are warm after two frames; the page is loaded at the third.
	await get_tree().process_frame
	await get_tree().process_frame
	stamps.append(Time.get_ticks_usec())
	view.load_html_string(PAGE)

func _process(_delta: float) -> void:
	if stamps.is_empty():
		return
	stamps.append(Time.get_ticks_usec())
	if stamps.size() > FRAMES:
		set_process(false)
		var frames: Array = []
		for i in range(1, stamps.size()):
			frames.append(snappedf((stamps[i] - stamps[i - 1]) / 1000.0, 0.1))
		var text := JSON.stringify({"frame_ms": frames, "web": OS.has_feature("web")})
		print("BAKE_RESULT ", text)
		if OS.has_feature("web"):
			JavaScriptBridge.eval("window.BAKE_RESULT = " + JSON.stringify(text) + "; window.BAKE_DONE = true;")
		else:
			get_tree().quit()
