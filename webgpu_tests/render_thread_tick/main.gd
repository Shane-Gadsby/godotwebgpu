extends SceneTree
# A physics-interpolated MultiMesh under the Separate thread model (upstream godotengine/godot#125355). Interpolation
# advances in RenderingServer tick()/pre_draw(), which upload the MultiMesh's instance buffer; run.sh fails if that
# upload happens off the render thread.
var mmi: MultiMeshInstance3D
var frame := 0
var t := 0.0
func _initialize() -> void:
	var cam := Camera3D.new()
	cam.position = Vector3(0, 0, 12)
	root.add_child(cam)
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = BoxMesh.new()
	mm.physics_interpolation_quality = MultiMesh.INTERP_QUALITY_HIGH
	mm.instance_count = 400
	mmi = MultiMeshInstance3D.new()
	mmi.multimesh = mm
	root.add_child(mmi)
	physics_frame.connect(_phys)
func _phys() -> void:
	t += 1.0 / 30.0
	for i in mmi.multimesh.instance_count:
		mmi.multimesh.set_instance_transform(i, Transform3D(Basis().scaled(Vector3.ONE * 0.2), Vector3((i % 20) - 10 + sin(t + i), (i / 20) - 10, 0)))
func _process(_d: float) -> bool:
	frame += 1
	if frame > 300:
		print("FRAMES %d" % frame)
		return true
	return false
