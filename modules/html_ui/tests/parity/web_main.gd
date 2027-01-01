# The half of the parity run that an exported project runs (run_web.mjs): dumps every fixture and hands each dump to the page. A
# native release template beside the same pack writes them to the folder in PARITY_OUT (the names in PARITY_FIXTURES), to tell
# what the web build does from what any build without an editor's fonts does.
extends Node

const ParityView := preload("res://parity_view.gd")

func _ready() -> void:
	var web := OS.has_feature("web")
	var window: JavaScriptObject = JavaScriptBridge.get_interface("window") if web else null
	var list: String = str(window.parityFixtures) if web else OS.get_environment("PARITY_FIXTURES")
	await get_tree().process_frame
	for n in list.split(",", false):
		var path := "res://fixtures/%s.html" % n
		var dump: Variant = await ParityView.dump(self, n, path, FileAccess.get_file_as_string(path))
		if typeof(dump) != TYPE_DICTIONARY or not dump.has("boxes"):
			continue
		dump["fixture"] = n
		var json := JSON.stringify(dump, " ") + "\n"
		if web:
			window.parityResult(n, json)
		else:
			FileAccess.open(OS.get_environment("PARITY_OUT").path_join(n + ".json"), FileAccess.WRITE).store_string(json)
	if web:
		window.parityDone()
	else:
		get_tree().quit()
