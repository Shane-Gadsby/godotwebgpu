# Framework compatibility, Godot half: loads each set of vendored framework CSS (fixtures/frameworks/) into an 800x600 HtmlView through
# <link> tags, and writes everything the engine drops (HtmlView.get_css_warnings()) to <out>/<set>.json for frameworks_report.mjs.
#
#   godot --headless --path modules/html_ui/tests/parity -s res://frameworks_report.gd -- [set ...] [--out <dir>]
extends SceneTree

const DIR := "res://fixtures/frameworks/"
# The sets, in the order of the report: name -> style sheets, loaded in this order.
const SETS := {
	"tailwind": ["tailwind.css"],
	"tailwind-wide": ["tailwind-wide.css"],
	"openprops": ["open-props.css", "open-props-normalize.css", "open-props-buttons.css", "open-props-components.css"],
	"pico": ["pico.css"],
	"daisyui": ["daisyui.css"],
	"daisyui-full": ["daisyui-full.css", "daisyui-themes.css"],
}

func _initialize() -> void:
	var names: PackedStringArray = []
	var out_dir := ProjectSettings.globalize_path("res://results/frameworks")
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		if args[i] == "--out" and i + 1 < args.size():
			i += 1
			out_dir = args[i]
		else:
			names.append(args[i])
		i += 1
	if not ClassDB.class_exists("HtmlView"):
		printerr("frameworks_report: this build has no HtmlView class")
		quit(2)
		return
	if names.is_empty():
		names = PackedStringArray(SETS.keys())
	DirAccess.make_dir_recursive_absolute(out_dir)
	var failed := 0
	for n in names:
		if not SETS.has(n):
			printerr("frameworks_report: no set %s" % n)
			failed += 1
			continue
		var html := "<!DOCTYPE html><html><head>"
		for sheet in SETS[n]:
			html += "<link rel=\"stylesheet\" href=\"frameworks/%s\">" % sheet
		html += "</head><body><p>x</p></body></html>"
		var view: Control = ClassDB.instantiate("HtmlView")
		view.set("content_minimum_size", false)
		root.add_child(view)
		view.size = Vector2(800, 600)
		view.call("load_html_string", html, "res://fixtures/set_%s.html" % n)
		view.call("update_now")
		var warnings: Array = view.call("get_css_warnings")
		var f := FileAccess.open("%s/%s.json" % [out_dir, n], FileAccess.WRITE)
		f.store_string(JSON.stringify({"set": n, "sheets": SETS[n], "warnings": warnings}))
		f.close()
		print("frameworks_report: %s: %d warnings" % [n, warnings.size()])
		view.queue_free()
	quit(1 if failed > 0 else 0)
