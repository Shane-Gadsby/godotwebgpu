## A box lit by four shadowed omni lights and an area light. Once it has been drawn for a while the area light moves
## away, so the box needs a program that has not been built, and the one with the area light stands in. Its tables'
## texture units must not hold two of the lamps' shadow cube maps by then, or the draw fails and the box is gone. On
## the web it prints the darkest centre pixel of the frames after the move and sets window.__ready.
extends Node3D


func _ready() -> void:
	var camera := Camera3D.new()
	camera.position = Vector3(0, 0, 4)
	add_child(camera)
	var mesh := MeshInstance3D.new()
	mesh.mesh = BoxMesh.new()
	mesh.scale = Vector3(2, 2, 1)
	add_child(mesh)
	for i in 4:
		var omni := OmniLight3D.new()
		omni.position = Vector3(-1.5 + i, 1.0, 2.0)
		omni.omni_range = 8.0
		omni.light_energy = 0.4
		omni.shadow_enabled = true
		add_child(omni)
	var area := AreaLight3D.new()
	area.position = Vector3(0, -1.0, 2.0)
	add_child(area)
	for i in 120:
		await RenderingServer.frame_post_draw
	var lit := _centre()
	area.position = Vector3(100, 0, 0)
	var darkest := 255
	for i in 30:
		await RenderingServer.frame_post_draw
		darkest = mini(darkest, _centre())
	print("AREA lit=%d darkest=%d" % [lit, darkest])
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.__area = {lit: %d, darkest: %d}" % [lit, darkest], true)
		JavaScriptBridge.eval("window.__ready = true", true)


func _centre() -> int:
	var image := get_viewport().get_texture().get_image()
	return image.get_pixelv(image.get_size() / 2).r8
