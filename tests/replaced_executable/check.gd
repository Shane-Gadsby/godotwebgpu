extends SceneTree
# Run by run.sh: waits until this process's own executable has been replaced, then starts it again as the editor's play button does.


func _init() -> void:
	var args := OS.get_cmdline_user_args()
	if args.has("--child"):
		quit(7)
		return
	print("READY")
	while not FileAccess.file_exists(args[0]):
		OS.delay_msec(20)
	var path := OS.get_executable_path()
	print("PATH ", path)
	var pid := OS.create_process(path, ["--headless", "--path", ProjectSettings.globalize_path("res://"), "-s", "check.gd", "--", "--child"])
	for i in 500:
		if not OS.is_process_running(pid):
			break
		OS.delay_msec(20)
	print("CHILD ", OS.get_process_exit_code(pid))
	quit()
