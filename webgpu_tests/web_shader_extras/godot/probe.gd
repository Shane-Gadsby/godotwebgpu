extends Node
# Test hooks: the shader counters at two points, printed for run.mjs.
var frames := 0
func _process(_d: float) -> void:
	frames += 1
	if frames == 20 or frames == 400:
		var s := str(JavaScriptBridge.eval("JSON.stringify({f: %d, sh: window.godotWebGPUShaderStats||null})" % frames))
		print("BENCH ", s)
