extends SceneTree
# Checks the guides in docs/agents against the engine. Run by check_rendering_guides.sh; exit code 1 on any failure.
# 1. every API name the guides mention exists (ClassDB, ProjectSettings);
# 2. every default a guide states is the engine's default;
# 3. every ```gdscript check block parses, runs for a few frames, and its check() (if any) returns "".

const VARIANT_TYPES := ["Vector2", "Vector2i", "Vector3", "Vector3i", "Vector4", "Color", "Rect2", "AABB", "Basis", "Transform2D",
		"Transform3D", "Quaternion", "Plane", "NodePath", "StringName", "String", "Array", "Dictionary", "Callable", "Signal",
		"Object", "PackedVector2Array", "PackedVector3Array", "PackedFloat32Array", "PackedInt32Array", "PackedByteArray",
		"PackedStringArray", "PackedColorArray", "Image"]
const CONCRETE := {"Light2D": "PointLight2D", "Viewport": "SubViewport", "CanvasItem": "Node2D", "Light3D": "OmniLight3D", "VisualInstance3D": "Node3D"}
var failures := 0


func _initialize() -> void:
	_run.call_deferred()


func _fail(msg: String) -> void:
	failures += 1
	print("FAIL ", msg)


func _lines(path: String) -> PackedStringArray:
	var f := FileAccess.open(path, FileAccess.READ)
	return f.get_as_text().split("\n", false) if f else PackedStringArray()


func _has_member(cls: String, member: String) -> bool:
	if ClassDB.class_has_method(cls, member) or ClassDB.class_has_signal(cls, member):
		return true
	if ClassDB.class_has_integer_constant(cls, member):
		return true
	for p: Dictionary in ClassDB.class_get_property_list(cls):
		if p.name == member:
			return true
	# A property of a singleton or an enum name.
	return ClassDB.class_has_enum(cls, member)


func _run() -> void:
	var names := _lines("res://names.txt")
	var checked := 0
	for line in names:
		var parts := line.split("\t")
		var kind := parts[0]
		var name := parts[1]
		var guide := parts[2]
		checked += 1
		if kind == "class":
			if not ClassDB.class_exists(name):
				_fail("%s: class %s does not exist" % [guide, name])
		elif kind == "member":
			var cls := name.get_slice(".", 0)
			var member := name.get_slice(".", 1)
			if not ClassDB.class_exists(cls):
				if not VARIANT_TYPES.has(cls):
					_fail("%s: class %s (in %s) does not exist" % [guide, cls, name])
			elif not _has_member(cls, member):
				_fail("%s: %s has no member %s" % [guide, cls, member])
		elif kind == "setting":
			if not ProjectSettings.has_setting(name):
				_fail("%s: project setting %s does not exist" % [guide, name])
	print("%d API names checked" % checked)

	var nd := 0
	for line in _lines("res://defaults.txt"):
		var parts := line.split("\t")
		var cls := parts[0]
		var prop := parts[1]
		var want: Variant = str_to_var(parts[2])
		var guide := parts[3]
		nd += 1
		var got: Variant
		if cls == "ProjectSettings":
			if not ProjectSettings.has_setting(prop):
				_fail("%s: setting %s does not exist" % [guide, prop])
				continue
			got = ProjectSettings.get_setting(prop)
		else:
			var concrete: String = CONCRETE.get(cls, cls)
			if not ClassDB.class_exists(concrete) or not ClassDB.can_instantiate(concrete):
				_fail("%s: cannot instantiate %s to read the default of %s" % [guide, cls, prop])
				continue
			var obj: Object = ClassDB.instantiate(concrete)
			got = obj.get(prop)
			if obj is Node:
				obj.free()
			elif not obj is RefCounted:
				obj.free()
		var same := false
		if typeof(want) == TYPE_FLOAT or typeof(got) == TYPE_FLOAT:
			same = is_equal_approx(float(want), float(got))
		else:
			same = want == got
		if not same:
			_fail("%s: default of %s.%s is %s, the guide says %s" % [guide, cls, prop, str(got), str(want)])
	print("%d defaults checked" % nd)

	var dir := DirAccess.open("res://blocks")
	var files: Array[String] = []
	if dir:
		for f in dir.get_files():
			if f.ends_with(".gd"):
				files.append(f)
	files.sort()
	for f in files:
		var script: GDScript = load("res://blocks/" + f)
		if script == null or not script.can_instantiate():
			_fail("block %s does not parse" % f)
			continue
		var node: Node = script.new()
		root.add_child(node)
		for i in 3:
			await process_frame
		if node.has_method("check"):
			var msg: Variant = node.call("check")
			if str(msg) != "":
				_fail("block %s: %s" % [f, msg])
				node.queue_free()
				continue
		node.queue_free()
		await process_frame
		print("ok   block ", f)
	print("%d failure(s)" % failures)
	quit(1 if failures else 0)
