extends Node

# The game: runs for a second, so the reload messages arrive while it does.
static var started := 0

func _ready() -> void:
	started += 1
	await get_tree().create_timer(1.2).timeout
	print("[GAME] done, started=%d" % started)
	get_tree().quit()
