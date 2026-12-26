/**************************************************************************/
/*  html_mods_sandbox.cpp                                                 */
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

#include "html_mods_sandbox.h"

#include "modules/modules_enabled.gen.h" // MODULE_GDSCRIPT_ENABLED

#ifdef MODULE_GDSCRIPT_ENABLED

#include "html_component.h"
#include "html_element.h"
#include "html_event.h"
#include "html_view.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"

#include "modules/gdscript/gdscript.h"
#include "modules/gdscript/gdscript_cache.h"
#include "modules/gdscript/gdscript_safe_grants.h"
#include "modules/gdscript/gdscript_safe_guard.h"
#include "modules/gdscript/gdscript_safe_mode.h"

namespace HtmlUI {
namespace ModSandbox {

// An element is only a mod's to touch while its view is sandboxed: markup a script writes there (`on:`, `bind:`) is then held
// to the same rules as the mod's own pages.
static bool gate_element(const Object *p_object) {
	const HtmlElement *element = Object::cast_to<HtmlElement>(p_object);
	const HtmlView *view = element ? element->get_view() : nullptr;
	return view && view->get_sandbox();
}

static bool gate_event(const Object *p_object) {
	const HtmlEvent *event = Object::cast_to<HtmlEvent>(p_object);
	const HtmlView *view = event ? ObjectDB::get_instance<HtmlView>(event->view_id) : nullptr;
	return view && view->get_sandbox();
}

static void add_names(HashSet<StringName> &r_into, const char *p_names) {
	for (const String &name : String(p_names).split(" ", false)) {
		r_into.insert(StringName(name));
	}
}

bool is_available() {
	return true;
}

bool is_running_mod_code() {
	return GDScriptSafeMode::is_running();
}

HostCall::HostCall() {
	previous = GDScriptSafeMode::enter_host();
}

HostCall::~HostCall() {
	GDScriptSafeMode::leave_host(previous);
}

void register_classes() {
	// Allow lists: a method the class gains later is not a script's until it is added here. None of them leaves the element it
	// is called on (no parent, closest or siblings), reaches the game (no model, component, view), or takes a file, a resource
	// or a node.
	GDScriptSafeMode::NativeClass element;
	add_names(element.methods,
			"is_valid is_same get_tag_name get_id get_attribute set_attribute remove_attribute has_attribute "
			"add_class remove_class toggle_class has_class set_text_content get_text_content set_inner_html get_inner_html get_outer_html "
			"set_style get_style get_computed_style get_children get_child_count get_first_child get_last_child append_child insert_before remove "
			"query_selector query_selector_all matches add_event_listener remove_event_listener focus blur get_bounding_rect "
			"set_value get_value set_checked is_checked check_validity get_validation_message set_custom_validity "
			"set_selection_range get_selection_range get_selected_text animate play pause is_paused "
			"notify_changed notify_bound_changed notify_list_changed");
	add_names(element.properties, "text_content inner_html outer_html value checked");
	add_names(element.writable_properties, "text_content inner_html value checked");
	element.gate = gate_element;
	GDScriptSafeMode::register_native_class(SNAME("HtmlElement"), element);

	GDScriptSafeMode::NativeClass event;
	const char *event_properties = "type target current_target event_phase bubbles cancelable default_prevented position button buttons "
								   "detail key code keycode repeat shift_key ctrl_key alt_key meta_key delta pointer_id pointer_type pressure is_primary "
								   "scale scale_delta rotation rotation_delta velocity direction touch_count action strength player progress "
								   "return_value old_state new_state message input_name old_value new_value";
	add_names(event.properties, event_properties);
	for (const StringName &property : event.properties) {
		event.methods.insert(StringName("get_" + String(property)));
	}
	add_names(event.methods, "stop_propagation stop_immediate_propagation prevent_default");
	event.gate = gate_event;
	GDScriptSafeMode::register_native_class(SNAME("HtmlEvent"), event);

	GDScriptSafeMode::NativeClass component;
	add_names(component.methods, "get_host");
	add_names(component.properties, "host");
	component.extendable = true;
	GDScriptSafeMode::register_native_class(SNAME("HtmlComponent"), component);
}

void unregister_classes() {
	GDScriptSafeMode::unregister_native_classes();
}

static double setting(const char *p_name, double p_default) {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	return ps && ps->has_setting(p_name) ? double(ps->get_setting(p_name)) : p_default;
}

Ref<RefCounted> make_guard(const String &p_mod_id) {
	GDScriptSafeGuard::Limits limits;
	limits.frame_budget_usec = uint64_t(MAX(0.0, setting("html_ui/mods/sandbox/frame_budget_msec", 8.0)) * 1000.0);
	limits.spike_usec = uint64_t(MAX(1.0, setting("html_ui/mods/sandbox/frame_spike_msec", 100.0)) * 1000.0);
	limits.memory_bytes = int64_t(MAX(1.0, setting("html_ui/mods/sandbox/memory_limit_mb", 64.0))) * 1024 * 1024;
	limits.log_lines = int(MAX(1.0, setting("html_ui/mods/sandbox/log_lines_per_second", 50.0)));
	Ref<GDScriptSafeGuard> guard;
	guard.instantiate();
	guard->setup("mod " + p_mod_id, limits);
	return guard;
}

bool is_disabled(const Ref<RefCounted> &p_guard) {
	const GDScriptSafeGuard *guard = Object::cast_to<GDScriptSafeGuard>(p_guard.ptr());
	return guard && guard->is_disabled();
}

String get_disabled_reason(const Ref<RefCounted> &p_guard) {
	const GDScriptSafeGuard *guard = Object::cast_to<GDScriptSafeGuard>(p_guard.ptr());
	return guard ? guard->get_disabled_reason() : String();
}

void note_refusal(Object *p_object) {
	ScriptInstance *instance = p_object ? p_object->get_script_instance() : nullptr;
	if (!instance) {
		return;
	}
	const Ref<Script> script = instance->get_script();
	const GDScript *gdscript = Object::cast_to<GDScript>(script.ptr());
	if (gdscript && gdscript->is_safe_mode() && gdscript->get_safe_mode_guard()) {
		gdscript->get_safe_mode_guard()->note_refusal();
	}
}

Ref<RefCounted> make_grants() {
	Ref<GDScriptSafeGrants> grants;
	grants.instantiate();
	return grants;
}

static GDScriptSafeGrants *as_grants(const Ref<RefCounted> &p_grants) {
	return Object::cast_to<GDScriptSafeGrants>(p_grants.ptr());
}

Error grant(const Ref<RefCounted> &p_grants, const StringName &p_name, Object *p_object) {
	ERR_FAIL_NULL_V(as_grants(p_grants), ERR_UNAVAILABLE);
	return as_grants(p_grants)->grant(p_name, p_object);
}

void revoke(const Ref<RefCounted> &p_grants, const StringName &p_name) {
	if (as_grants(p_grants)) {
		as_grants(p_grants)->revoke(p_name);
	}
}

void revoke_all(const Ref<RefCounted> &p_grants) {
	if (as_grants(p_grants)) {
		as_grants(p_grants)->revoke_all();
	}
}

PackedStringArray get_grant_names(const Ref<RefCounted> &p_grants) {
	return as_grants(p_grants) ? as_grants(p_grants)->get_names() : PackedStringArray();
}

Variant filter_value(const Ref<RefCounted> &p_grants, const Variant &p_value) {
	return as_grants(p_grants) ? as_grants(p_grants)->filter_for_script(p_value) : Variant();
}

bool is_mod_callable(const Callable &p_callable) {
	Object *object = p_callable.get_object();
	if (!object) {
		return false;
	}
	const GDScript *script = Object::cast_to<GDScript>(object);
	const Ref<Script> instance_script = object->get_script();
	if (instance_script.is_valid()) {
		script = Object::cast_to<GDScript>(instance_script.ptr());
	}
	return script && script->is_safe_mode();
}

Ref<Script> load_script(const String &p_path, const Ref<RefCounted> &p_guard, const Ref<RefCounted> &p_grants, String &r_problem) {
	const Ref<GDScriptSafeGuard> guard = p_guard;
	ERR_FAIL_COND_V(guard.is_null(), Ref<Script>());
	// A copy loaded as the game's own code would be the one the language finds by this path: the two must never mix.
	const Ref<GDScript> cached = GDScriptCache::get_cached_script(p_path);
	if (ResourceCache::has(p_path) || (cached.is_valid() && !cached->is_safe_mode())) {
		r_problem = vformat("its script '%s' is already loaded as an ordinary script, so it is not loaded sandboxed.", p_path);
		return Ref<Script>();
	}
	Error error = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ, &error);
	if (file.is_null()) {
		r_problem = vformat("its script '%s' could not be read.", p_path);
		return Ref<Script>();
	}
	const int64_t max_size = int64_t(MAX(1.0, setting("html_ui/mods/sandbox/max_script_size_kb", 128.0))) * 1024;
	if (int64_t(file->get_length()) > max_size) {
		r_problem = vformat("its script '%s' is larger than %s, the most a sandboxed script may be (html_ui/mods/sandbox/max_script_size_kb).", p_path, String::humanize_size(max_size));
		return Ref<Script>();
	}
	const Vector<uint8_t> bytes = file->get_buffer(file->get_length());
	String source;
	if (!bytes.is_empty() && source.append_utf8((const char *)bytes.ptr(), bytes.size()) != OK) {
		r_problem = vformat("its script '%s' is not UTF-8 text.", p_path);
		return Ref<Script>();
	}

	Ref<GDScript> script;
	script.instantiate();
	script->set_safe_mode(int64_t(MAX(1000.0, setting("html_ui/mods/sandbox/instruction_budget", 4000000.0))), guard);
	script->set_source_code(source);
	// The path for messages and for `.gdb`, without becoming the resource of that path.
	script->set_path_cache(p_path);
	error = script->reload();
	// reload() notes the script under its path for other scripts to find: a sandboxed one is nobody else's.
	GDScriptCache::remove_script(p_path);
	if (error != OK) {
		r_problem = vformat("its script '%s' was refused or does not compile (the lines are in the output).", p_path);
		return Ref<Script>();
	}
	if (as_grants(p_grants)) {
		as_grants(p_grants)->add_script(script.ptr());
	}
	return script;
}

} // namespace ModSandbox
} // namespace HtmlUI

#else

namespace HtmlUI {
namespace ModSandbox {

bool is_available() {
	return false;
}
bool is_running_mod_code() {
	return false;
}
HostCall::HostCall() {}
HostCall::~HostCall() {}
void register_classes() {}
void unregister_classes() {}
void note_refusal(Object *p_object) {}
Ref<RefCounted> make_guard(const String &p_mod_id) {
	return Ref<RefCounted>();
}
bool is_disabled(const Ref<RefCounted> &p_guard) {
	return false;
}
String get_disabled_reason(const Ref<RefCounted> &p_guard) {
	return String();
}
Ref<RefCounted> make_grants() {
	return Ref<RefCounted>();
}
Error grant(const Ref<RefCounted> &p_grants, const StringName &p_name, Object *p_object) {
	return ERR_UNAVAILABLE;
}
void revoke(const Ref<RefCounted> &p_grants, const StringName &p_name) {}
void revoke_all(const Ref<RefCounted> &p_grants) {}
PackedStringArray get_grant_names(const Ref<RefCounted> &p_grants) {
	return PackedStringArray();
}
Variant filter_value(const Ref<RefCounted> &p_grants, const Variant &p_value) {
	return Variant();
}
bool is_mod_callable(const Callable &p_callable) {
	return false;
}
Ref<Script> load_script(const String &p_path, const Ref<RefCounted> &p_guard, const Ref<RefCounted> &p_grants, String &r_problem) {
	r_problem = "sandboxed scripts need the gdscript module.";
	return Ref<Script>();
}

} // namespace ModSandbox
} // namespace HtmlUI

#endif // MODULE_GDSCRIPT_ENABLED
