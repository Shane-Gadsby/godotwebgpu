# The canvas group run cache (task 549), the half that changes one input of the plan at a time through the RenderingServer: plain groups
# (a transparent canvas group with a rectangle in it, no HtmlView), two plain items with the same rectangle on top of each other, and
# a change of the group's mode, its blur, a material, a shader, a copy of the back buffer, each of which the plan reads and the HTML
# page cannot change alone. Same output as run.gd (see there and ../../group_run_cache/run.sh).
extends SceneTree

const FRAMES := 4
var holder: Control
var groups: Array[RID] = []
var children: Array[RID] = []
var plain: Array[RID] = []
var out_dir := ""
var shader_a: RID
var shader_b: RID
var mat_a: RID
var mat_b: RID

func _initialize() -> void:
	_run()

func _group(x: float, color: Color) -> void:
	var owner := RenderingServer.canvas_item_create()
	RenderingServer.canvas_item_set_parent(owner, holder.get_canvas_item())
	RenderingServer.canvas_item_set_canvas_group_mode(owner, RenderingServer.CANVAS_GROUP_MODE_TRANSPARENT, 5.0, true, 0.0, false)
	var child := RenderingServer.canvas_item_create()
	RenderingServer.canvas_item_set_parent(child, owner)
	RenderingServer.canvas_item_add_rect(child, Rect2(x, 20, 24, 24), color)
	groups.append(owner)
	children.append(child)

func _run() -> void:
	var args := OS.get_cmdline_user_args()
	for i in args.size():
		if args[i] == "--out" and i + 1 < args.size():
			out_dir = args[i + 1]
	if out_dir == "":
		printerr("group_run_cache rs: needs --out <dir>")
		quit(2)
		return
	DirAccess.make_dir_recursive_absolute(out_dir)
	root.size = Vector2i(400, 300)
	for k in 12:
		await process_frame
	holder = Control.new()
	root.add_child(holder)
	for k in 6:
		_group(10.0 + 50.0 * k, Color.from_hsv(k / 6.0, 0.8, 0.9))
	for k in 2:
		var p := RenderingServer.canvas_item_create()
		RenderingServer.canvas_item_set_parent(p, holder.get_canvas_item())
		RenderingServer.canvas_item_add_rect(p, Rect2(330, 20, 40, 40), Color.RED if k == 0 else Color.BLUE)
		plain.append(p)
	shader_a = RenderingServer.shader_create()
	RenderingServer.shader_set_code(shader_a, "shader_type canvas_item;\nvoid fragment() { COLOR.rgb = COLOR.rgb * 0.5; }")
	shader_b = RenderingServer.shader_create()
	RenderingServer.shader_set_code(shader_b, "shader_type canvas_item;\nvoid fragment() { COLOR.rgb = COLOR.rgb * 0.7; }")
	mat_a = RenderingServer.material_create()
	RenderingServer.material_set_shader(mat_a, shader_a)
	mat_b = RenderingServer.material_create()
	RenderingServer.material_set_shader(mat_b, shader_b)
	for k in 8:
		await RenderingServer.frame_post_draw
	var rs := RenderingServer
	var steps := [
		["rs static", "reuse", func(): pass],
		["move a child", "rebuild", func(): rs.canvas_item_set_transform(children[1], Transform2D(0.0, Vector2(4, 0)))],
		["z of items", "rebuild", func(): rs.canvas_item_set_z_index(plain[0], 1)], # same rectangle: only the order differs
		["z of items back", "rebuild", func(): rs.canvas_item_set_z_index(plain[0], 0)],
		["blur on", "rebuild", func(): rs.canvas_item_set_canvas_group_mode(groups[2], rs.CANVAS_GROUP_MODE_TRANSPARENT, 5.0, true, 0.0, true)],
		["blur off", "rebuild", func(): rs.canvas_item_set_canvas_group_mode(groups[2], rs.CANVAS_GROUP_MODE_TRANSPARENT, 5.0, true, 0.0, false)],
		["clip only", "rebuild", func(): rs.canvas_item_set_canvas_group_mode(groups[3], rs.CANVAS_GROUP_MODE_CLIP_ONLY, 5.0, true, 0.0, false)],
		["transparent", "rebuild", func(): rs.canvas_item_set_canvas_group_mode(groups[3], rs.CANVAS_GROUP_MODE_TRANSPARENT, 5.0, true, 0.0, false)],
		["material on", "rebuild", func(): rs.canvas_item_set_material(groups[4], mat_a)],
		["another material", "rebuild", func(): rs.canvas_item_set_material(groups[4], mat_b)],
		["shader uses screen", "rebuild", func(): rs.shader_set_code(shader_b, "shader_type canvas_item;\nuniform sampler2D screen : hint_screen_texture;\nvoid fragment() { COLOR.rgb = texture(screen, SCREEN_UV).rgb; }")],
		["shader plain", "rebuild", func(): rs.shader_set_code(shader_b, "shader_type canvas_item;\nvoid fragment() { COLOR.rgb = COLOR.rgb * 0.7; }")],
		["material off", "rebuild", func(): rs.canvas_item_set_material(groups[4], RID())],
		["copy back buffer", "rebuild", func(): rs.canvas_item_set_copy_to_backbuffer(plain[1], true, Rect2(300, 0, 100, 100))],
		["copy off", "rebuild", func(): rs.canvas_item_set_copy_to_backbuffer(plain[1], false, Rect2())],
		["rs static again", "reuse", func(): pass],
	]
	for s in steps:
		print("STEP|%s|%s" % [s[0], s[1]])
		s[2].call()
		for k in FRAMES:
			await RenderingServer.frame_post_draw
			print("FRAME|%d" % (k + 1))
		var img := root.get_texture().get_image()
		img.convert(Image.FORMAT_RGBA8)
		img.save_png("%s/%s.png" % [out_dir, str(s[0]).replace(" ", "_")])
	for r in [mat_a, mat_b, shader_a, shader_b] + plain + children + groups:
		rs.free_rid(r)
	print("group_run_cache: %d steps" % steps.size())
	quit(0)
