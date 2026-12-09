extends SceneTree
# Writes res://res: SCENES scenes, each with TEXTURES external textures of its own (in built-in materials, as a
# streamed level section has them) and one texture every scene shares.
const SCENES := 8
const TEXTURES := 6

func _tex(seed_v: int) -> ImageTexture:
	var img := Image.create(16, 16, false, Image.FORMAT_RGBA8)
	img.fill(Color8(seed_v % 256, (seed_v * 7) % 256, (seed_v * 13) % 256))
	return ImageTexture.create_from_image(img)

func _init() -> void:
	DirAccess.make_dir_recursive_absolute("res://res")
	ResourceSaver.save(_tex(999), "res://res/shared.res")
	var shared: Texture2D = load("res://res/shared.res")
	for s in SCENES:
		var root := Node3D.new()
		root.name = "Scene%d" % s
		for t in TEXTURES:
			var path := "res://res/s%d_t%d.res" % [s, t]
			ResourceSaver.save(_tex(s * 100 + t), path)
			var mat := StandardMaterial3D.new()
			mat.albedo_texture = load(path)
			mat.normal_enabled = true
			mat.normal_texture = shared
			var mi := MeshInstance3D.new()
			mi.name = "M%d" % t
			mi.mesh = BoxMesh.new()
			mi.material_override = mat
			root.add_child(mi)
			mi.owner = root
		var ps := PackedScene.new()
		ps.pack(root)
		ResourceSaver.save(ps, "res://res/scene_%d.scn" % s)
		root.free()
	quit()
