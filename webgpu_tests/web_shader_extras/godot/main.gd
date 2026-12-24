extends Node
# With #3d in the page's address, makes a 3D scene at run time out of class names built from pieces, so the exporter's scan
# finds no sign of 3D (the shaders for it are then in the deferred extras, with TAA turned on the same way). Without it the
# game stays a project that draws nothing in 3D, and its page must never download the extras.
var frames := 0
var cam: Node
func _ready() -> void:
	print("MAIN ready")
func _make(a: String, b: String) -> Object:
	return ClassDB.instantiate(a + b)
func _build() -> void:
	var d := "3" + "D"
	cam = _make("Camera", d)
	cam.set("position", Vector3(0, 1.2, 3.2))
	cam.set("rotation_degrees", Vector3(-12, 0, 0))
	cam.set("current", true)
	add_child(cam)
	var light := _make("DirectionalLight", d)
	light.set("rotation_degrees", Vector3(-50, -30, 0))
	light.set("shadow_enabled", true)
	add_child(light)
	var omni := _make("OmniLight", d)
	omni.set("position", Vector3(-1.5, 1.5, 1.0))
	omni.set("light_color", Color(1.0, 0.6, 0.3))
	omni.set("omni_range", 6.0)
	add_child(omni)
	var floor_mesh := _make("Plane", "Mesh")
	floor_mesh.set("size", Vector2(8, 8))
	var floor_mat := _make("Standard" + "Material", d)
	floor_mat.set("albedo_color", Color(0.6, 0.6, 0.65))
	floor_mat.set("roughness", 0.8)
	floor_mesh.set("material", floor_mat)
	var floor_node := _make("MeshInstance", d)
	floor_node.set("mesh", floor_mesh)
	add_child(floor_node)
	var box := _make("Box", "Mesh")
	var mat := _make("Standard" + "Material", d)
	mat.set("albedo_color", Color(0.9, 0.15, 0.1))
	mat.set("metallic", 0.4)
	mat.set("roughness", 0.35)
	box.set("material", mat)
	var node := _make("MeshInstance", d)
	node.set("mesh", box)
	node.set("position", Vector3(0, 0.5, 0))
	node.set("rotation_degrees", Vector3(0, 35, 0))
	add_child(node)
	var sphere := _make("Sphere", "Mesh")
	var mat2 := _make("Standard" + "Material", d)
	mat2.set("albedo_color", Color(0.1, 0.5, 0.9))
	mat2.set("metallic", 0.0)
	mat2.set("roughness", 0.2)
	sphere.set("material", mat2)
	var node2 := _make("MeshInstance", d)
	node2.set("mesh", sphere)
	node2.set("position", Vector3(1.4, 0.5, 0.4))
	add_child(node2)
	# Turn on a feature the exporter cannot see (names built from pieces): its shaders are in the deferred extras.
	get_viewport().set("use_" + "ta" + "a", true)
	print("MAIN built")
func _process(_d: float) -> void:
	frames += 1
	if frames == 30 and str(JavaScriptBridge.eval("location.hash")) == "#3d":
		_build()
	if frames == 400:
		print("MAIN done")
