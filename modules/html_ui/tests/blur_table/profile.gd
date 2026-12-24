# The profile of a blur, against Chrome's (task 749): each page of res://profile_fixtures (a black bar or a black 24 px square, blurred by
# 2 to 32 px, over white) is drawn at 400x300 in an HtmlView and saved as <name>.png, for profile.py to read.
#
#   godot --path tests/blur_table --rendering-driver <vulkan|opengl3> --rendering-method <forward_plus|mobile|gl_compatibility> \
#       --resolution 400x300 -s res://profile.gd -- <out folder>
extends SceneTree

const SIZE := Vector2i(400, 300)
const DIR := "res://profile_fixtures"

func _initialize() -> void:
	_run()

func _run() -> void:
	var args := OS.get_cmdline_user_args()
	if args.is_empty() or not ClassDB.class_exists("HtmlView"):
		printerr("profile: usage: -- <out folder> (and a build with HtmlView)")
		quit(2)
		return
	var out_dir: String = args[0]
	DirAccess.make_dir_recursive_absolute(out_dir)
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var names: PackedStringArray = []
	for f in DirAccess.get_files_at(DIR):
		if f.ends_with(".html"):
			names.append(f.get_basename())
	names.sort()
	for k in 12:
		await process_frame
	var failed := 0
	for n in names:
		var view: Control = ClassDB.instantiate("HtmlView")
		view.set("content_minimum_size", false)
		root.add_child(view)
		view.position = Vector2.ZERO
		view.size = Vector2(SIZE)
		var path := "%s/%s.html" % [DIR, n]
		view.call("load_html_string", FileAccess.get_file_as_string(path), path)
		view.call("update_now")
		for k in 8:
			await process_frame
		await RenderingServer.frame_post_draw
		var img := root.get_texture().get_image()
		if img == null or img.is_empty():
			printerr("profile: %s: no picture" % n)
			failed += 1
		else:
			img.convert(Image.FORMAT_RGBA8)
			img.save_png("%s/%s.png" % [out_dir, n])
		root.remove_child(view)
		view.free()
	print("profile: %d pages, %d failed" % [names.size(), failed])
	quit(1 if failed else 0)
