extends SceneTree

# Quits after a few frames so the engine shuts down normally; run.sh checks the exit code.
var frames := 0


func _process(_delta: float) -> bool:
	frames += 1
	return frames > 30
