extends SceneTree
# Tile map occluders merged into larger polygons (TileMapLayer.occlusion_merge), as pixels. For each scene and cull mode
# of the tile occluders, the same lit scene is drawn three ways:
#   unmerged   one occluder per tile (today's behavior)
#   merged     occlusion_merge = true
#   reference  the tile map without occluders plus hand made LightOccluder2Ds of the unioned outlines
# Claims checked:
#   1. merged == reference, every pixel: the merged shadow outline is the outline of the union, hole winding included.
#   2. unmerged differs from the reference only inside the tile blocks (the seams), never in the shadows around them.
#   3. with culling on, the unmerged tile map does show seams (a control: otherwise 1 and 2 prove nothing).
#   4. with culling off the seams are invisible already, and merging changes nothing at all.
# Writes <out>/<scene>_<cull>_<impl>.png; prints "ARM ..." lines and "RESULT PASS|FAIL". Usage:
#   godot --path <project> -s main.gd -- out=<dir>

const T := 16
const VIEW := Vector2i(800, 450)
const TOLERANCE := 2 # per channel, of 255
const HOLDER_SHIFT := Vector2(24, -8) # The scene is moved by this after it is built, light included.

var out_dir := ""
var failures := 0


func _arg(name: String, fallback: String) -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with(name + "="):
			return a.substr(name.length() + 1)
	return fallback


func _initialize() -> void:
	out_dir = _arg("out", "/tmp/lighting_2d_occluders")
	DirAccess.make_dir_recursive_absolute(out_dir)
	_run.call_deferred()


# Cells of each scene's solid blocks, and the outlines of their union (clockwise on screen, holes the other way).
func _cells(scene: String) -> Array[Vector2i]:
	var cells: Array[Vector2i] = []
	if scene == "outside":
		for x in range(4, 16): # A wall.
			for y in range(12, 15):
				cells.append(Vector2i(x, y))
		for x in range(20, 22): # A pillar.
			for y in range(13, 15):
				cells.append(Vector2i(x, y))
		for y in range(12, 16): # An L.
			cells.append(Vector2i(26, y))
		for x in range(27, 30):
			cells.append(Vector2i(x, 15))
	else: # A ring of walls with the light in the hole.
		for x in range(34, 39):
			for y in range(8, 13):
				if x > 34 and x < 38 and y > 8 and y < 12:
					continue
				cells.append(Vector2i(x, y))
	return cells


func _outlines(scene: String) -> Array[PackedVector2Array]:
	if scene == "outside":
		return [
			PackedVector2Array([Vector2(64, 192), Vector2(256, 192), Vector2(256, 240), Vector2(64, 240)]),
			PackedVector2Array([Vector2(320, 208), Vector2(352, 208), Vector2(352, 240), Vector2(320, 240)]),
			PackedVector2Array([Vector2(416, 192), Vector2(432, 192), Vector2(432, 240), Vector2(480, 240), Vector2(480, 256), Vector2(416, 256)]),
		]
	return [
		PackedVector2Array([Vector2(544, 128), Vector2(624, 128), Vector2(624, 208), Vector2(544, 208)]),
		PackedVector2Array([Vector2(560, 144), Vector2(560, 192), Vector2(608, 192), Vector2(608, 144)]),
	]


func _light_position(scene: String) -> Vector2:
	return Vector2(250, 100) if scene == "outside" else Vector2(584, 168)


func _make_tile_set(cull: OccluderPolygon2D.CullMode, with_occluders: bool) -> TileSet:
	var image := Image.create(T, T, false, Image.FORMAT_RGBA8)
	image.fill(Color(0.8, 0.8, 0.8))
	var source := TileSetAtlasSource.new()
	source.texture = ImageTexture.create_from_image(image)
	source.texture_region_size = Vector2i(T, T)
	source.create_tile(Vector2i(0, 0))
	var tile_set := TileSet.new()
	tile_set.tile_size = Vector2i(T, T)
	tile_set.add_occlusion_layer()
	tile_set.add_source(source)
	if with_occluders:
		var data := source.get_tile_data(Vector2i(0, 0), 0)
		data.add_occluder_polygon(0)
		var polygon := OccluderPolygon2D.new()
		polygon.polygon = PackedVector2Array([Vector2(-8, -8), Vector2(8, -8), Vector2(8, 8), Vector2(-8, 8)])
		polygon.cull_mode = cull
		data.set_occluder_polygon(0, 0, polygon)
	return tile_set


func _build(scene: String, cull: OccluderPolygon2D.CullMode, impl: String) -> Node2D:
	var root2d := Node2D.new()
	var modulate_node := CanvasModulate.new()
	modulate_node.color = Color(0.2, 0.2, 0.2)
	root2d.add_child(modulate_node)
	var floor_rect := ColorRect.new()
	floor_rect.size = Vector2(VIEW)
	floor_rect.color = Color(0.6, 0.6, 0.6)
	root2d.add_child(floor_rect)

	# The tile map and the reference occluders share a holder that is moved after the first frames (the occluders must follow).
	var holder := Node2D.new()
	holder.name = "Holder"
	root2d.add_child(holder)
	var layer := TileMapLayer.new()
	layer.name = "Layer"
	layer.tile_set = _make_tile_set(cull, impl != "reference")
	if impl == "merged":
		layer.set("occlusion_merge", true)
	for cell in _cells(scene):
		layer.set_cell(cell, 0, Vector2i(0, 0))
	holder.add_child(layer)

	if impl == "reference":
		for outline in _outlines(scene):
			var occluder := LightOccluder2D.new()
			var polygon := OccluderPolygon2D.new()
			polygon.polygon = outline
			polygon.cull_mode = cull
			occluder.occluder = polygon
			holder.add_child(occluder)

	var gradient := Gradient.new()
	gradient.set_color(0, Color.WHITE)
	gradient.set_color(1, Color.BLACK)
	var texture := GradientTexture2D.new()
	texture.gradient = gradient
	texture.fill = GradientTexture2D.FILL_RADIAL
	texture.fill_from = Vector2(0.5, 0.5)
	texture.fill_to = Vector2(1.0, 0.5)
	texture.width = 512
	texture.height = 512
	var light := PointLight2D.new()
	light.texture = texture
	light.texture_scale = 2.0
	light.energy = 1.4
	light.position = _light_position(scene) + HOLDER_SHIFT
	light.shadow_enabled = true
	light.shadow_filter = Light2D.SHADOW_FILTER_NONE
	root2d.add_child(light)
	return root2d


func _capture(scene: String, cull: OccluderPolygon2D.CullMode, impl: String) -> Image:
	var node := _build(scene, cull, impl)
	get_root().add_child(node)
	for i in 2:
		await process_frame
	node.get_node("Holder").position = HOLDER_SHIFT
	for i in 4:
		await process_frame
	var image := get_root().get_texture().get_image()
	image.convert(Image.FORMAT_RGBA8)
	if impl == "merged":
		var layer: TileMapLayer = node.get_node("Holder/Layer")
		print("INFO %s cull=%d merged occluders=%d" % [scene, cull, layer.call("get_occluder_count")])
	elif impl == "unmerged":
		var layer: TileMapLayer = node.get_node("Holder/Layer")
		if layer.has_method("get_occluder_count"):
			print("INFO %s cull=%d unmerged occluders=%d" % [scene, cull, layer.call("get_occluder_count")])
	image.save_png("%s/%s_%d_%s.png" % [out_dir, scene, cull, impl])
	node.queue_free()
	await process_frame
	return image


# Pixels that differ by more than TOLERANCE in any channel, split into inside the blocks' rectangles (grown by 2 px) and outside.
func _diff(a: Image, b: Image, blocks: Array[Rect2i]) -> Vector2i:
	var inside := 0
	var outside := 0
	var da := a.get_data()
	var db := b.get_data()
	var w := a.get_width()
	for y in a.get_height():
		for x in w:
			var i := (y * w + x) * 4
			var differs := false
			for c in 3:
				if absi(da[i + c] - db[i + c]) > TOLERANCE:
					differs = true
			if not differs:
				continue
			var in_block := false
			for r in blocks:
				if r.grow(2).has_point(Vector2i(x, y)):
					in_block = true
			if in_block:
				inside += 1
			else:
				outside += 1
	return Vector2i(inside, outside)


func _blocks(scene: String) -> Array[Rect2i]:
	var rects: Array[Rect2i] = []
	for outline in _outlines(scene):
		var r := Rect2(outline[0], Vector2.ZERO)
		for p in outline:
			r = r.expand(p)
		rects.append(Rect2i(r.position + HOLDER_SHIFT, r.size))
	return rects


func _expect(ok: bool, what: String) -> void:
	print("%s %s" % ["ok  " if ok else "FAIL", what])
	if not ok:
		failures += 1


func _run() -> void:
	var has_merge := "occlusion_merge" in TileMapLayer.new()
	var names := {OccluderPolygon2D.CULL_DISABLED: "off", OccluderPolygon2D.CULL_CLOCKWISE: "cw", OccluderPolygon2D.CULL_COUNTER_CLOCKWISE: "ccw"}
	var any_seams := {}
	for scene in ["outside", "ring"]:
		var blocks := _blocks(scene)
		for cull in [OccluderPolygon2D.CULL_DISABLED, OccluderPolygon2D.CULL_CLOCKWISE, OccluderPolygon2D.CULL_COUNTER_CLOCKWISE]:
			var unmerged := await _capture(scene, cull, "unmerged")
			if not has_merge:
				continue
			var merged := await _capture(scene, cull, "merged")
			var reference := await _capture(scene, cull, "reference")
			var m_ref := _diff(merged, reference, blocks)
			var u_ref := _diff(unmerged, reference, blocks)
			var u_m := _diff(unmerged, merged, blocks)
			var label := "%s cull=%s" % [scene, names[cull]]
			print("ARM %s: merged-vs-reference differing pixels in/out of blocks %s, unmerged-vs-reference %s, unmerged-vs-merged %s" % [label, m_ref, u_ref, u_m])
			_expect(m_ref == Vector2i.ZERO, "%s: merged draws exactly the reference outline" % label)
			_expect(u_ref.y == 0, "%s: unmerged differs from the reference only inside the tile blocks" % label)
			if cull == OccluderPolygon2D.CULL_DISABLED:
				_expect(u_ref == Vector2i.ZERO, "%s: without culling merging changes nothing" % label)
			else:
				any_seams[scene] = any_seams.get(scene, 0) + u_ref.x
	if has_merge:
		for scene in ["outside", "ring"]:
			_expect(any_seams.get(scene, 0) > 100, "%s: control, the unmerged tile map shows seams with culling on (%d pixels)" % [scene, any_seams.get(scene, 0)])
	else:
		print("INFO no occlusion_merge on this build, unmerged renders only")
	print("RESULT %s" % ("PASS" if failures == 0 else "FAIL"))
	quit(0 if failures == 0 else 1)
