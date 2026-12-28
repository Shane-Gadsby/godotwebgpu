/**************************************************************************/
/*  shader_warmup_export_plugin.cpp                                       */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "shader_warmup_export_plugin.h"

#ifdef GLES3_ENABLED

#include "web_renderer.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "drivers/gles3/shader_warmup_gles3.h"
#include "editor/export/editor_export_platform.h"
#include "editor/export/editor_export_preset.h"
#include "editor/file_system/editor_paths.h"

namespace {
const char *RECORDER_SCRIPT = R"GDSCRIPT(
# Plays the project's scenes, materials and environments for a few frames each, without their scripts, so the
# Compatibility renderer compiles the shader programs they need and the engine records them (--gl-shader-record).
# Written by the Web export's "Compile shaders while loading" option; it runs in a window of its own.
extends SceneTree

const FRAMES := 3
const SKIP_DIRS := [".godot", ".git", ".import", "addons/gut", "android", "ios"]

var _jobs: Array[String] = []
var _index := 0
var _frame := 0
var _rig: Node = null
var _label := ""

var _main_first := false

func _initialize() -> void:
	_collect("res://")
	print("[shader record] ", _jobs.size(), " resources to play")
	# The main scene first, as it is authored: the programs bound in the first frames are those the game waits for.
	var main_scene := str(ProjectSettings.get_setting("application/run/main_scene", ""))
	if main_scene.begins_with("uid://"):
		main_scene = ResourceUID.uid_to_path(main_scene)
	if main_scene != "" and ResourceLoader.exists(main_scene):
		_jobs.push_front(main_scene)
		_main_first = true

func _collect(dir_path: String) -> void:
	var dir := DirAccess.open(dir_path)
	if dir == null:
		return
	dir.list_dir_begin()
	var name := dir.get_next()
	while name != "":
		var path := dir_path.path_join(name)
		if dir.current_is_dir():
			if not name.begins_with(".") and not (path.trim_prefix("res://") in SKIP_DIRS):
				_collect(path)
		else:
			var ext := name.get_extension().to_lower()
			if ext in ["tscn", "scn", "tres", "res", "material"]:
				_jobs.append(path)
		name = dir.get_next()
	dir.list_dir_end()

func _process(_delta: float) -> bool:
	if _rig == null:
		if _index >= _jobs.size():
			return true # Done: the engine writes the list as it quits.
		_label = _jobs[_index]
		_index += 1
		_frame = 0
		_rig = _build(_label)
		if _rig == null:
			return false
		root.add_child(_rig)
		_frame_camera(_rig)
		return false
	_frame += 1
	if _frame >= FRAMES:
		_rig.queue_free()
		_rig = null
	return false

# What to draw for one file: a scene as it is, a material on a sphere or a rectangle, an environment around a sphere.
func _build(path: String) -> Node:
	var res := ResourceLoader.load(path)
	if res == null:
		return null
	var rig := Node3D.new()
	rig.name = "Rig"
	if res is PackedScene:
		var inst: Node = res.instantiate()
		if inst == null:
			return null
		_prepare(inst, not (_main_first and _index == 1))
		rig.add_child(inst)
		return rig
	if res is Material:
		var shader_mode := -1
		if res is ShaderMaterial and res.shader != null:
			shader_mode = res.shader.get_mode()
		if res is BaseMaterial3D or shader_mode == Shader.MODE_SPATIAL:
			var mi := MeshInstance3D.new()
			mi.mesh = SphereMesh.new()
			mi.material_override = res
			rig.add_child(mi)
			rig.add_child(_sun())
			return rig
		if res is CanvasItemMaterial or shader_mode == Shader.MODE_CANVAS_ITEM:
			var cr := ColorRect.new()
			cr.size = Vector2(64, 64)
			cr.material = res
			var holder := Node2D.new()
			holder.add_child(cr)
			rig.add_child(holder)
			return rig
		return null
	if res is Environment:
		var we := WorldEnvironment.new()
		we.environment = res
		var mi := MeshInstance3D.new()
		mi.mesh = SphereMesh.new()
		rig.add_child(we)
		rig.add_child(mi)
		rig.add_child(_sun())
		return rig
	return null

func _sun() -> Node:
	var l := DirectionalLight3D.new()
	l.rotation_degrees = Vector3(-45, 30, 0)
	return l

# A project's scripts decide what a game does; none of that runs here. What the scenes declare is what is drawn,
# and what a game would show later (hidden nodes) is shown.
func _prepare(node: Node, show_all: bool) -> void:
	node.set_script(null)
	if show_all:
		if node is CanvasItem or node is Node3D:
			node.visible = true
		if node is GPUParticles3D or node is GPUParticles2D or node is CPUParticles3D or node is CPUParticles2D:
			node.emitting = true
	if node is AudioStreamPlayer or node is AudioStreamPlayer2D or node is AudioStreamPlayer3D:
		node.autoplay = false
	for child in node.get_children():
		_prepare(child, show_all)

# A scene without a camera gets one that sees all of it.
func _frame_camera(rig: Node) -> void:
	var cam: Camera3D = null
	var box := AABB()
	var have_box := false
	var sum2d := Vector2.ZERO
	var count2d := 0
	var stack: Array[Node] = [rig]
	while not stack.is_empty():
		var n: Node = stack.pop_back()
		if n is Camera3D:
			cam = n
		if n is VisualInstance3D:
			var b: AABB = n.global_transform * n.get_aabb()
			if b.size.length() < 1.0e6:
				box = b if not have_box else box.merge(b)
				have_box = true
		if n is Node2D:
			sum2d += n.global_position
			count2d += 1
		stack.append_array(n.get_children())
	if cam != null:
		cam.make_current()
	elif have_box:
		var c := Camera3D.new()
		rig.add_child(c)
		var radius := maxf(box.size.length() * 0.5, 0.5)
		c.far = maxf(radius * 8.0, 100.0)
		c.global_position = box.get_center() + Vector3(0, radius * 0.4, radius * 2.2)
		c.look_at(box.get_center())
		c.make_current()
	if count2d > 0:
		# Everything 2D in view, whatever the scene's own layout.
		var c2 := Camera2D.new()
		c2.position = sum2d / count2d
		c2.zoom = Vector2(0.2, 0.2)
		rig.add_child(c2)
		c2.make_current()
)GDSCRIPT";
} //namespace

String WebShaderWarmupExportPlugin::get_recorder_script() {
	return String::utf8(RECORDER_SCRIPT).strip_edges(true, false) + "\n";
}

bool WebShaderWarmupExportPlugin::_record_scenes(Vector<PackedByteArray> &r_lists) {
	Ref<EditorExportPlatform> platform = get_export_platform();
	const String work = EditorPaths::get_singleton()->get_cache_dir().path_join("gl_shader_warmup");
	DirAccess::make_dir_recursive_absolute(work);
	const String script_path = work.path_join("recorder.gd");
	const String record_path = work.path_join("record.bin");
	const String log_path = work.path_join("record.log");
	DirAccess::remove_absolute(record_path);
	{
		Ref<FileAccess> f = FileAccess::open(script_path, FileAccess::WRITE);
		if (f.is_null()) {
			platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("Compile Shaders While Loading"), vformat(TTR("Could not write \"%s\", so the project's scenes were not recorded."), script_path));
			return false;
		}
		f->store_string(get_recorder_script());
	}

	// The editor binary again, as a game: Compatibility (the renderer this list is for), a small window, no vsync, the
	// project's autoloads left out and the scenes played by the script above.
	List<String> args;
	args.push_back("--path");
	args.push_back(ProjectSettings::get_singleton()->get_resource_path());
	args.push_back("--rendering-method");
	args.push_back("gl_compatibility");
	args.push_back("--rendering-driver");
	args.push_back("opengl3");
	args.push_back("--audio-driver");
	args.push_back("Dummy");
	args.push_back("--resolution");
	args.push_back("640x360");
	args.push_back("--disable-vsync");
	args.push_back("--log-file");
	args.push_back(log_path);
	args.push_back("--gl-shader-record");
	args.push_back(record_path);
	args.push_back("--gl-shader-record-no-autoloads");
	args.push_back("-s");
	args.push_back(script_path);

	ProcessID pid = 0;
	Error err = OS::get_singleton()->create_process(OS::get_singleton()->get_executable_path(), args, &pid);
	if (err != OK) {
		platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("Compile Shaders While Loading"), TTR("Could not start the editor to record the project's scenes, so the list holds only the extra lists."));
		return false;
	}
	const uint64_t begin = OS::get_singleton()->get_ticks_msec();
	while (OS::get_singleton()->is_process_running(pid)) {
		if (OS::get_singleton()->get_ticks_msec() - begin > uint64_t(RECORDING_TIMEOUT_SECONDS) * 1000) {
			OS::get_singleton()->kill(pid);
			platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("Compile Shaders While Loading"), vformat(TTR("Recording the project's scenes took longer than %d seconds and was stopped. See \"%s\"."), RECORDING_TIMEOUT_SECONDS, log_path));
			return false;
		}
		OS::get_singleton()->delay_usec(50000);
	}
	if (!FileAccess::exists(record_path)) {
		platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("Compile Shaders While Loading"), vformat(TTR("Recording the project's scenes produced no list (the Compatibility renderer needs a display and OpenGL). See \"%s\"."), log_path));
		return false;
	}
	r_lists.push_back(FileAccess::get_file_as_bytes(record_path));
	return true;
}

void WebShaderWarmupExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	Ref<EditorExportPreset> preset = get_export_preset();
	Ref<EditorExportPlatform> platform = get_export_platform();
	if (preset.is_null() || platform.is_null() || platform->get_os_name() != "Web") {
		return;
	}
	if (!WebRenderer::compiles_shaders_while_loading(preset->get("variant/renderer"), preset->get("shader_warmup/compile_shaders_while_loading"))) {
		return;
	}

	Vector<PackedByteArray> lists;
	if (bool(preset->get("shader_warmup/record_scenes"))) {
		_record_scenes(lists);
	}
	const Array extra = preset->get("shader_warmup/extra_lists");
	for (const Variant &extra_path : extra) {
		const String path = extra_path;
		if (path.is_empty()) {
			continue;
		}
		if (!FileAccess::exists(path)) {
			platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("Compile Shaders While Loading"), vformat(TTR("The extra list \"%s\" does not exist."), path));
			continue;
		}
		PackedByteArray bytes = FileAccess::get_file_as_bytes(path);
		if (ShaderWarmupGLES3::count_programs(bytes) == 0) {
			platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("Compile Shaders While Loading"), vformat(TTR("\"%s\" is not a shader program list made with --gl-shader-record, or it is empty."), path));
			continue;
		}
		lists.push_back(bytes);
	}

	PackedByteArray merged = ShaderWarmupGLES3::merge_lists(lists, preset->get("shader_warmup/wait_for_all_shaders"));
	const int count = ShaderWarmupGLES3::count_programs(merged);
	if (merged.is_empty()) {
		platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("Compile Shaders While Loading"), TTR("No shader programs were recorded, so nothing is compiled while the game loads."));
		return;
	}
	add_file(ShaderWarmupGLES3::get_pack_path(), merged, false);
	platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_INFO, TTR("Compile Shaders While Loading"), vformat(TTR("The game compiles %d recorded shader programs while it loads, %d of them before it starts."), count, ShaderWarmupGLES3::count_start_programs(merged)));
	if (count > PROGRAM_WARNING_COUNT) {
		platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("Compile Shaders While Loading"), vformat(TTR("The list holds %d shader programs, more than %d. Each stays in the GPU's memory once compiled, and loading takes longer the more there are. Consider dropping extra lists, or splitting the game's shaders."), count, PROGRAM_WARNING_COUNT));
	}
}

#endif // GLES3_ENABLED
