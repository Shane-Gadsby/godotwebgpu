extends SceneTree
## Run by check_engine_guides.sh: the lists and the code blocks of the engine agent guides (guides.json, from extract_engine.py)
## against the engine.

var errors := 0


func fail(p_message: String) -> void:
	errors += 1
	print("guide: ", p_message)


func _initialize() -> void:
	_run.call_deferred()


func _has_member(p_class: String, p_name: String) -> bool:
	if ClassDB.class_has_method(p_class, p_name) or ClassDB.class_has_signal(p_class, p_name):
		return true
	if ClassDB.class_has_integer_constant(p_class, p_name):
		return true
	if ClassDB.class_get_property_list(p_class).any(func(p: Dictionary) -> bool: return p.name == p_name):
		return true
	# Virtual methods such as _pointer_input are in the method list only.
	return ClassDB.class_get_method_list(p_class).any(func(m: Dictionary) -> bool: return m.name == p_name)


func _same_value(p_actual: Variant, p_expected: String) -> bool:
	if typeof(p_actual) == TYPE_FLOAT:
		return absf(p_actual - float(p_expected)) < 0.0001
	if typeof(p_actual) == TYPE_BOOL:
		return str(p_actual).to_lower() == p_expected
	return str(p_actual) == p_expected


func _run() -> void:
	var data: Dictionary = JSON.parse_string(FileAccess.get_file_as_string("res://guides.json"))
	var members := 0
	for line: Array in data.api:
		var guide: String = line[0]
		var cls: String = line[1]
		if not ClassDB.class_exists(cls):
			fail("%s: no such class: %s" % [guide, cls])
			continue
		for i in range(2, line.size()):
			members += 1
			if not _has_member(cls, line[i]):
				fail("%s: no such member: %s.%s" % [guide, cls, line[i]])
	for entry: Array in data.settings:
		var guide: String = entry[0]
		var setting: String = entry[1]
		if not ProjectSettings.has_setting(setting):
			fail("%s: no such project setting: %s" % [guide, setting])
		elif not _same_value(ProjectSettings.get_setting(setting), entry[2]):
			fail("%s: %s is %s, the guide says %s" % [guide, setting, str(ProjectSettings.get_setting(setting)), entry[2]])
	for entry: Array in data.check:
		var script: GDScript = ResourceLoader.load("res://" + entry[1], "", ResourceLoader.CACHE_MODE_IGNORE) as GDScript
		if script == null or not script.can_instantiate():
			fail("%s: the code block %s does not load" % [entry[0], entry[1]])
		elif script.reload() != OK:
			fail("%s: the code block %s does not compile" % [entry[0], entry[1]])
	print("guides: %d class lines, %d members, %d settings, %d parse-checked blocks, %d error(s)" % [
		data.api.size(), members, data.settings.size(), data.check.size(), errors])
	quit(1 if errors else 0)
