@tool
extends EditorScenePostImport
# Run by run.sh's export section. Holds the imported mesh a second time, in a MultiMesh (a mesh of this scene that is not only a
# MeshInstance3D's: it is saved without its arrays, and the web pack has no page file to read them from).
func _post_import(scene: Node) -> Object:
	var mi: MeshInstance3D = null
	for c in scene.get_children():
		if c is MeshInstance3D:
			mi = c
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = mi.mesh
	mm.instance_count = 1
	var mmi := MultiMeshInstance3D.new()
	mmi.name = "Copies"
	mmi.multimesh = mm
	scene.add_child(mmi)
	mmi.owner = scene
	return scene
