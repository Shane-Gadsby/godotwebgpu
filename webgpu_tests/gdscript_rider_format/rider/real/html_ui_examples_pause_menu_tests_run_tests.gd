extends SceneTree

## Runs the pause menu's tests with no test framework, for a build server:
##
##   godot --headless --path modules/html_ui/examples/pause_menu -s res://tests/run_tests.gd
##   xvfb-run -a godot --path modules/html_ui/examples/pause_menu --rendering-driver vulkan -s res://tests/run_tests.gd -- --pictures
##   ... -- --update-goldens     writes tests/golden/*.png from what the window shows (look at them, then commit)
##
## Without --pictures the picture tests are skipped, so the same command runs on a machine with no GPU. The exit code is the
## number of failed tests (capped at 255), so a CI job fails when any test does. tests/README.md says how to run this in CI.
##
## The tests are in test_pause_menu.gd; each is a function named test_*, which may await. They need nothing but the
## HtmlUITester API, so moving them to GUT or GdUnit means swapping this runner for the framework's own: the calls return
## booleans (assert_true(ui.click("#resume"))) and ui.get_failures() has the reasons.

const TestSuite := preload("res://tests/test_pause_menu.gd")


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	root.size = Vector2i(1280, 720)
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var args := OS.get_cmdline_user_args()
	var pictures := args.has("--pictures") or args.has("--update-goldens")
	var failed := 0
	var ran := 0
	var skipped := 0
	var suite := TestSuite.new()
	for method in suite.get_method_list():
		var name: String = method["name"]
		if not name.begins_with("test_"):
			continue
		if name.begins_with("test_picture_") and not pictures:
			print("SKIP  %s (needs a window: --pictures)" % name)
			skipped += 1
			continue
		# A fresh game for every test.
		var game: Control = load("res://main.tscn").instantiate()
		root.add_child(game)
		await process_frame
		await process_frame
		suite.setup(game, args.has("--update-goldens"))
		await suite.call(name)
		ran += 1
		if suite.failures.is_empty():
			print("PASS  %s" % name)
		else:
			failed += 1
			print("FAIL  %s" % name)
			for f in suite.failures:
				print("        " + f.replace("\n", "\n        "))
		suite.teardown()
		root.remove_child(game)
		game.queue_free()
		await process_frame
	print("%d run, %d failed, %d skipped" % [ran, failed, skipped])
	quit(mini(failed, 255))
