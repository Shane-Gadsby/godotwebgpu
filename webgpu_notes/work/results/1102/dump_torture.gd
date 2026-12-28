extends SceneTree
# Writes torture.json, leaf.png and bump_n.png: the thin-detail scene of aa-image/scripts/aa_bench.gd (build_torture),
# same RNG seed and call order, so the other engine draws the same geometry. args: <outdir>
const T := Vector3(20, 0, 0)
var objs: Array = []

func add(mesh: String, mat: String, pos: Vector3, b: Basis, group := "") -> void:
	objs.append({mesh = mesh, mat = mat, pos = [pos.x, pos.y, pos.z], group = group,
			basis = [[b.x.x, b.x.y, b.x.z], [b.y.x, b.y.y, b.y.z], [b.z.x, b.z.y, b.z.z]]})

# Scale along the mesh's own axes.
func sc(b: Basis, s: Vector3) -> Basis:
	return b * Basis.from_scale(s)

func leaf_image() -> Image:
	var img := Image.create(256, 256, false, Image.FORMAT_RGBA8)
	for y in 256:
		for x in 256:
			var u := (x + 0.5) / 128.0 - 1.0
			var v := (y + 0.5) / 128.0 - 1.0
			var w := 0.42 * (1.0 - pow(absf(u), 1.6)) + 0.025 * sin(u * 48.0)
			var a := 1.0 if absf(v) < w and absf(u) < 0.97 else 0.0
			var vein := 0.75 + 0.25 * smoothstep(0.0, 0.04, absf(v))
			img.set_pixel(x, y, Color(0.16 * vein + 0.05 * u, 0.42 * vein, 0.08, a))
	return img

func _initialize() -> void:
	var out := OS.get_cmdline_user_args()[0]
	leaf_image().save_png(out.path_join("leaf.png"))
	var noise := FastNoiseLite.new()
	noise.frequency = 0.09
	var n := noise.get_seamless_image(512, 512)
	n.convert(Image.FORMAT_RGBA8)
	n.bump_map_to_normal_map(10.0)
	n.save_png(out.path_join("bump_n.png"))
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	add("plane", "ground", T + Vector3(0, -0.001, -8), Basis.from_scale(Vector3(40, 1, 40)))
	for i in 4200:
		var p := Vector3(rng.randfn(), rng.randfn(), rng.randfn()).normalized() * pow(rng.randf(), 0.4) * 0.8
		var b := Basis.from_euler(Vector3(rng.randf() * TAU, rng.randf() * TAU, rng.randf() * TAU))
		var q := b.scaled(Vector3.ONE * rng.randf_range(0.6, 1.3))
		# QuadMesh lies in XY; the unit plane lies in XZ with its normal on +Y.
		add("plane", "leaf", T + Vector3(-1.35, 0.95, 0) + p, Basis(q.x * 0.11, q.z, -q.y * 0.11))
	for i in 14:
		var r := 0.0012 + 0.0002 * (i % 4)
		var b := Basis.from_euler(Vector3(0, 0, deg_to_rad(90.0 + (i - 6) * 1.7)))
		add("cylinder", "wire", T + Vector3(0.55, 1.45 + i * 0.06, 0.4), sc(b, Vector3(r * 2, 2.6, r * 2)))
	for i in 1300:
		add("cube", "bar", T + Vector3(1.75 - i * 0.0012, 0.5, 2.0 - i * 0.013), Basis.from_scale(Vector3(0.004, 1.0, 0.004)))
	add("sphere", "metal", T + Vector3(0.45, 0.42, 0.6), Basis.from_scale(Vector3.ONE * 0.84))
	add("plane", "metal2", T + Vector3(-0.2, 0.002, -5.0), Basis.from_scale(Vector3(1.6, 1, 14.0)))
	# The moving pole, parked under the ground until it is wanted.
	add("cube", "pole", T + Vector3(0, -20, 2), Basis.from_scale(Vector3(0.03, 2.6, 0.03)), "pole")
	var f := FileAccess.open(out.path_join("torture.json"), FileAccess.WRITE)
	f.store_string(JSON.stringify({objects = objs}))
	f.close()
	print("DUMPED ", objs.size())
	quit()
