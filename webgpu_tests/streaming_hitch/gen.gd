extends SceneTree
# godot --headless --path . -s gen.gd -- sections=24 size=2048
const SECTION_LEN := 250.0
var dir := "sections"
var shadows := true
var props := 80

func _init() -> void:
	var n := 24
	var first := 0
	var size := 2048
	for a in OS.get_cmdline_user_args():
		if a.begins_with("sections="): n = int(a.substr(9))
		if a.begins_with("size="): size = int(a.substr(5))
		if a.begins_with("first="): first = int(a.substr(6))
		if a.begins_with("dir="): dir = a.substr(4)
		if a == "noshadow": shadows = false
		if a.begins_with("props="): props = int(a.substr(6))
	DirAccess.make_dir_recursive_absolute("res://" + dir)
	for s in range(first, first + n):
		_make_section(s, size)
		print("section ", s)
	quit()

func _tex(seed_v: int, size: int, normal: bool) -> ImageTexture:
	var nz := FastNoiseLite.new()
	nz.seed = seed_v
	nz.frequency = 0.01
	nz.fractal_octaves = 5
	var img := nz.get_image(size, size, false, false, normal)
	img.convert(Image.FORMAT_RGBA8)
	img.generate_mipmaps()
	img.compress(Image.COMPRESS_S3TC, Image.COMPRESS_SOURCE_GENERIC)
	return ImageTexture.create_from_image(img)

func _make_section(s: int, size: int) -> void:
	var root := Node3D.new()
	root.name = "Section%d" % s
	var rng := RandomNumberGenerator.new()
	rng.seed = 1000 + s
	var mats: Array[StandardMaterial3D] = []
	for m in 3:
		var mat := StandardMaterial3D.new()
		var ap := "res://" + dir + "/s%d_m%d_albedo.res" % [s, m]
		var np := "res://" + dir + "/s%d_m%d_normal.res" % [s, m]
		if not FileAccess.file_exists(ap):
			ResourceSaver.save(_tex(s * 100 + m * 3, size, false), ap)
			ResourceSaver.save(_tex(s * 100 + m * 3 + 1, size, true), np)
		mat.albedo_texture = load(ap)
		mat.normal_enabled = true
		mat.normal_texture = load(np)
		mat.roughness = 0.6
		mat.uv1_scale = Vector3(4, 4, 1)
		mats.append(mat)
	# Ground: hills grid.
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var gx := 80
	var gz := 100
	var noise := FastNoiseLite.new()
	noise.seed = 7
	noise.frequency = 0.004
	var w := 160.0
	var hts := PackedFloat32Array()
	for iz in gz + 1:
		for ix in gx + 1:
			var wx := (float(ix) / gx - 0.5) * w
			var wz := -float(iz) / gz * SECTION_LEN - s * SECTION_LEN
			hts.append(noise.get_noise_2d(wx, wz) * 40.0 - 30.0)
	for iz in gz:
		for ix in gx:
			for d in [Vector2i(0, 0), Vector2i(1, 0), Vector2i(0, 1), Vector2i(1, 0), Vector2i(1, 1), Vector2i(0, 1)]:
				var X: int = ix + d.x
				var Z: int = iz + d.y
				var wx := (float(X) / gx - 0.5) * w
				var wz := -float(Z) / gz * SECTION_LEN
				st.set_uv(Vector2(float(X) / gx, float(Z) / gz))
				st.add_vertex(Vector3(wx, hts[Z * (gx + 1) + X], wz))
	st.generate_normals()
	st.generate_tangents()
	var gm: ArrayMesh = st.commit()
	var gmi := MeshInstance3D.new()
	gmi.name = "Ground"
	gmi.mesh = gm
	gmi.material_override = mats[0]
	root.add_child(gmi)
	var body := StaticBody3D.new()
	body.name = "GroundBody"
	var cs := CollisionShape3D.new()
	cs.shape = gm.create_trimesh_shape()
	body.add_child(cs)
	root.add_child(body)
	# Props.
	var sph := SphereMesh.new()
	sph.radial_segments = 48
	sph.rings = 32
	var box := BoxMesh.new()
	for i in props:
		var mi := MeshInstance3D.new()
		mi.name = "Prop%d" % i
		mi.mesh = sph if i % 2 == 0 else box
		mi.material_override = mats[1 + (i % 2)]
		var sc := rng.randf_range(3.0, 14.0)
		mi.scale = Vector3(sc, sc * rng.randf_range(0.5, 3.0), sc)
		mi.position = Vector3(rng.randf_range(-70, 70), rng.randf_range(0, 60), -rng.randf_range(0, SECTION_LEN))
		root.add_child(mi)
		if i % 4 == 0:
			var sb := StaticBody3D.new()
			sb.name = "Body%d" % i
			var c := CollisionShape3D.new()
			c.shape = BoxShape3D.new()
			sb.add_child(c)
			sb.position = mi.position
			sb.scale = mi.scale
			root.add_child(sb)
	for i in 3:
		var l := OmniLight3D.new()
		l.name = "Light%d" % i
		l.omni_range = 80
		l.light_energy = 4
		l.shadow_enabled = shadows and i == 0
		l.position = Vector3(rng.randf_range(-40, 40), 40, -rng.randf_range(20, SECTION_LEN - 20))
		root.add_child(l)
	for c in root.get_children():
		c.owner = root
	var ps := PackedScene.new()
	ps.pack(root)
	ResourceSaver.save(ps, "res://" + dir + "/section_%d.scn" % s)
	root.free()
