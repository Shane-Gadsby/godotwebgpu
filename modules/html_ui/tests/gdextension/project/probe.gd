extends SceneTree
# Runs the extension's HtmlProbe (every check is C++ calling HtmlView through godot-cpp) and exits with its failure count.


func _initialize() -> void:
	var probe := HtmlProbe.new()
	root.add_child(probe)
	var failures: int = probe.run()
	print("HTML_UI_PROBE_FAILURES=", failures)
	quit(1 if failures > 0 else 0)
