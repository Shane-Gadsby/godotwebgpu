extends Control
## Only here to add the scripted session (`-- --drive`) that the video of this example is made from; everything the example is
## about is in backpack.gd, menu.html and theme.css.


func _ready() -> void:
	if OS.get_cmdline_user_args().has("--drive"):
		add_child(preload("res://video_driver.gd").new())
