extends SceneTree
# A box of known density floats at draft = height * density / water density (Archimedes), in hull and volume mode, on a
# flat WaterSurface3D and on the flat fallback plane. Run on every physics engine.
const C = preload("res://common.gd")

var cases: Array = []
var ticks := 0
const TOTAL := 1500  # 25 s at 60 Hz
const MEASURE_FROM := 1200
var ok := true


func _initialize() -> void:
	C.make_water(root, true)
	var x := 0.0
	for density in [200.0, 500.0, 800.0]:
		for mode in [Buoyancy3D.MODE_HULL, Buoyancy3D.MODE_VOLUME]:
			for flat_node in [true, false]:
				var size := Vector3(2.0, 1.0, 1.5)
				var wp: NodePath = ^"" if flat_node else ^"/root/NoSuchSea"
				var made := C.make_box(root, size, density, Vector3(x, 0.0, 0.0), mode, wp)
				cases.append({"body": made[0], "buoy": made[1], "density": density, "mode": mode, "flat_node": flat_node, "size": size, "draft": []})
				x += 8.0


func _physics_process(_delta: float) -> bool:
	ticks += 1
	if ticks >= MEASURE_FROM:
		for c in cases:
			var body: RigidBody3D = c["body"]
			c["draft"].append(0.0 - (body.global_position.y - c["size"].y * 0.5))
	if ticks < TOTAL:
		return false
	var worst := 0.0
	for c in cases:
		var expected: float = c["size"].y * c["density"] / 1025.0
		var draft: float = C.mean(c["draft"])
		var err: float = absf(draft - expected) / c["size"].y
		worst = maxf(worst, err)
		var tilt: float = maxf(absf(C.roll_deg(c["body"])), absf(C.pitch_deg(c["body"])))
		var label: String = "%s_%d_%s" % ["hull" if c["mode"] == Buoyancy3D.MODE_HULL else "volume", int(c["density"]), "water_node" if c["flat_node"] else "fallback_plane"]
		C.result("archimedes_" + label, "draft=%.4f expected=%.4f err=%.2f%% tilt=%.2fdeg wiggle=%.4f" % [draft, expected, err * 100.0, tilt, C.stddev(c["draft"])])
		ok = C.check("archimedes_" + label, err < 0.03 and tilt < 2.0, "draft %.3f m, expected %.3f m, error %.2f%% of the height" % [draft, expected, err * 100.0]) and ok
	C.result("archimedes_worst", "err=%.2f%%" % (worst * 100.0))
	quit(0 if ok else 1)
	return true
