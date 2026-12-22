/**************************************************************************/
/*  player_settings.cpp                                                   */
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

#include "player_settings.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/string/translation_server.h"
#include "core/variant/variant_utility.h"
#include "scene/gui/base_button.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/range.h"
#include "scene/main/camera_knocks.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/audio/audio_server.h"
#include "servers/display/display_server.h"

static constexpr double SAVE_DELAY = 0.5; // A slider that is being dragged changes its setting every frame.

struct WindowModeName {
	const char *name;
	Window::Mode mode;
};

static const WindowModeName WINDOW_MODE_NAMES[] = {
	{ "windowed", Window::MODE_WINDOWED },
	{ "maximized", Window::MODE_MAXIMIZED },
	{ "fullscreen", Window::MODE_FULLSCREEN },
	{ "exclusive_fullscreen", Window::MODE_EXCLUSIVE_FULLSCREEN },
};

static bool _is_fullscreen(const Variant &p_window_mode) {
	return String(p_window_mode).ends_with("fullscreen");
}

static bool _same_setting(const Variant &p_a, const Variant &p_b) {
	if (p_a.get_type() != p_b.get_type()) {
		return false;
	}
	if (p_a.get_type() == Variant::FLOAT) {
		return Math::is_equal_approx(double(p_a), double(p_b));
	}
	return p_a.hash_compare(p_b);
}

static Variant _convert_setting(const Variant &p_value, const Variant &p_default) {
	const Variant::Type type = p_default.get_type();
	return type == Variant::NIL || p_value.get_type() == type ? p_value : VariantUtilityFunctions::type_convert(p_value, type);
}

// ---- Entries ----

PlayerSettings::Entry *PlayerSettings::_add_entry(const StringName &p_key, const Variant &p_default, Builtin p_builtin) {
	Entry &entry = entries[p_key];
	entry.default_value = p_default;
	entry.builtin = p_builtin;
	aliases[StringName(String(p_key).replace_char('/', '_'))] = p_key;
	if (p_builtin == BUILTIN_FULLSCREEN || !stored.has(p_key)) {
		return &entry;
	}
#ifdef TOOLS_ENABLED
	// The developer's own saved value would hide a new default, which looks like the change did nothing.
	if (stored_defaults.has(p_key) && !_same_setting(_convert_setting(stored_defaults[p_key], p_default), p_default)) {
		print_line(vformat("PlayerSettings: the default of \"%s\" changed from %s to %s, so the value saved on this computer (%s) is dropped. This only happens when running from the editor: players keep theirs.", p_key, stored_defaults[p_key], p_default, stored[p_key]));
		stored.erase(p_key);
		stored_defaults.erase(p_key);
		_queue_save();
		return &entry;
	}
#endif
	entry.value = _convert_setting(stored[p_key], p_default);
	entry.changed = !_same_setting(entry.value, p_default);
	return &entry;
}

void PlayerSettings::_ensure_ready() {
	if (ready) {
		return;
	}
	ready = true;
	_load();

	_sync_buses();
	if (AudioServer::get_singleton()) {
		AudioServer::get_singleton()->connect(SNAME("bus_layout_changed"), callable_mp(this, &PlayerSettings::_sync_buses));
	}

	String mode = "windowed";
	const int project_mode = GLOBAL_GET("display/window/size/mode");
	for (const WindowModeName &E : WINDOW_MODE_NAMES) {
		if (E.mode == project_mode) {
			mode = E.name;
		}
	}
	_add_entry(SNAME("video/window_mode"), mode, BUILTIN_WINDOW_MODE);
	_add_entry(SNAME("video/fullscreen"), _is_fullscreen(mode), BUILTIN_FULLSCREEN);

	initial_vsync = ProjectSettings::get_singleton()->has_setting("display/window/vsync/vsync_mode") ? int(GLOBAL_GET("display/window/vsync/vsync_mode")) : int(DisplayServerEnums::VSYNC_ENABLED);
	_add_entry(SNAME("video/vsync"), initial_vsync != DisplayServerEnums::VSYNC_DISABLED, BUILTIN_VSYNC);
	_add_entry(SNAME("video/camera_shake"), 1.0, BUILTIN_CAMERA_SHAKE);

	initial_locale = TranslationServer::get_singleton() ? TranslationServer::get_singleton()->get_locale() : String();
	_add_entry(SNAME("language"), String(), BUILTIN_LANGUAGE);
}

void PlayerSettings::_sync_buses() {
	AudioServer *audio = AudioServer::get_singleton();
	if (!audio) {
		return;
	}
	for (int i = 0; i < audio->get_bus_count(); i++) {
		const StringName bus = audio->get_bus_name(i);
		const StringName key = "audio/" + String(bus).to_snake_case();
		if (entries.has(key)) {
			continue;
		}
		// The default is the bus's volume in the project's layout. Rounded: the layout has it in decibels.
		Entry *entry = _add_entry(key, Math::snapped(double(audio->get_bus_volume_linear(i)), 0.001), BUILTIN_BUS_VOLUME);
		entry->bus = bus;
		if (entry->changed) {
			_apply(key, *entry);
		}
	}
}

const PlayerSettings::Entry *PlayerSettings::_find(const StringName &p_key) const {
	const_cast<PlayerSettings *>(this)->_ensure_ready();
	const Entry *entry = entries.getptr(p_key);
	ERR_FAIL_NULL_V_MSG(entry, nullptr, vformat("There is no player setting \"%s\". The ready-made ones are video/window_mode, video/fullscreen, video/vsync, video/camera_shake, language and audio/<bus>; add the game's own with PlayerSettings.add().", p_key));
	return entry;
}

Variant PlayerSettings::_value_of(const Entry &p_entry) const {
	if (p_entry.builtin == BUILTIN_FULLSCREEN) {
		return _is_fullscreen(_value_of(entries[SNAME("video/window_mode")]));
	}
	return p_entry.changed ? p_entry.value : p_entry.default_value;
}

void PlayerSettings::add(const StringName &p_key, const Variant &p_default, const Callable &p_apply) {
	ERR_FAIL_COND_MSG(String(p_key).strip_edges().is_empty(), "A player setting needs a name, such as \"gameplay/invert_y\".");
	_ensure_ready();
	Entry *existing = entries.getptr(p_key);
	const Builtin builtin = existing ? existing->builtin : BUILTIN_NONE;
	ERR_FAIL_COND_MSG(builtin == BUILTIN_FULLSCREEN, "Set the default of \"video/window_mode\" instead of \"video/fullscreen\".");
	const Variant before = existing ? _value_of(*existing) : Variant();
	Entry *entry = _add_entry(p_key, builtin == BUILTIN_NONE ? p_default : _convert_setting(p_default, existing->default_value), builtin);
	if (p_apply.is_valid()) {
		entry->apply = p_apply;
	}
	const Variant now = _value_of(*entry);
	if (builtin == BUILTIN_NONE || !_same_setting(before, now)) {
		_apply(p_key, *entry);
		_announce(p_key);
	}
}

bool PlayerSettings::has(const StringName &p_key) const {
	const_cast<PlayerSettings *>(this)->_ensure_ready();
	return entries.has(p_key);
}

PackedStringArray PlayerSettings::get_keys() const {
	const_cast<PlayerSettings *>(this)->_ensure_ready();
	PackedStringArray keys;
	for (const KeyValue<StringName, Entry> &E : entries) {
		keys.push_back(E.key);
	}
	return keys;
}

Variant PlayerSettings::get_value(const StringName &p_key) const {
	const Entry *entry = _find(p_key);
	return entry ? _value_of(*entry) : Variant();
}

Variant PlayerSettings::get_default(const StringName &p_key) const {
	const Entry *entry = _find(p_key);
	return entry ? entry->default_value : Variant();
}

bool PlayerSettings::is_changed(const StringName &p_key) const {
	const Entry *entry = _find(p_key);
	if (entry && entry->builtin == BUILTIN_FULLSCREEN) {
		return !_same_setting(_value_of(*entry), entry->default_value);
	}
	return entry && entry->changed;
}

void PlayerSettings::set_value(const StringName &p_key, const Variant &p_value) {
	if (!_find(p_key)) {
		return;
	}
	Entry &entry = entries[p_key];
	const Variant value = _convert_setting(p_value, entry.default_value);
	if (entry.builtin == BUILTIN_FULLSCREEN) {
		const String now = get_value(SNAME("video/window_mode"));
		if (bool(value) != _is_fullscreen(now)) {
			const String def = get_default(SNAME("video/window_mode"));
			if (bool(value)) {
				set_value(SNAME("video/window_mode"), _is_fullscreen(def) ? def : String("fullscreen"));
			} else {
				set_value(SNAME("video/window_mode"), _is_fullscreen(def) ? String("windowed") : def);
			}
		}
		return;
	}
	if (entry.builtin == BUILTIN_WINDOW_MODE) {
		bool known = false;
		for (const WindowModeName &E : WINDOW_MODE_NAMES) {
			known = known || String(value) == E.name;
		}
		ERR_FAIL_COND_MSG(!known, vformat("\"%s\" is not a window mode. Use \"windowed\", \"maximized\", \"fullscreen\" or \"exclusive_fullscreen\".", value));
	}
	if (_same_setting(value, _value_of(entry))) {
		return;
	}
	const bool was_fullscreen = entry.builtin == BUILTIN_WINDOW_MODE && _is_fullscreen(_value_of(entry));
	entry.changed = !_same_setting(value, entry.default_value); // Back at the default, it follows the default again.
	entry.value = value;
	_store(p_key, entry);
	_apply(p_key, entry);
	_announce(p_key);
	if (entry.builtin == BUILTIN_WINDOW_MODE && was_fullscreen != _is_fullscreen(value)) {
		_announce(SNAME("video/fullscreen"));
	}
}

void PlayerSettings::reset(const StringName &p_key) {
	const Entry *entry = _find(p_key);
	if (entry) {
		set_value(p_key, entry->default_value);
	}
}

void PlayerSettings::reset_all() {
	for (const String &key : get_keys()) {
		reset(key);
	}
}

// ---- Applying ----

void PlayerSettings::_apply(const StringName &p_key, const Entry &p_entry) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return; // A page with bindings, previewed in the editor.
	}
	const Variant value = _value_of(p_entry);
	switch (p_entry.builtin) {
		case BUILTIN_BUS_VOLUME: {
			AudioServer *audio = AudioServer::get_singleton();
			const int bus = audio ? audio->get_bus_index(p_entry.bus) : -1;
			if (bus >= 0) {
				audio->set_bus_volume_linear(bus, MAX(0.0, double(value)));
			}
		} break;
		case BUILTIN_WINDOW_MODE: {
			SceneTree *tree = SceneTree::get_singleton();
			if (!tree || !tree->get_root() || Engine::get_singleton()->is_embedded_in_editor()) {
				break;
			}
			for (const WindowModeName &E : WINDOW_MODE_NAMES) {
				if (String(value) == E.name) {
					applying_window = true;
					tree->get_root()->set_mode(E.mode);
					applying_window = false;
				}
			}
		} break;
		case BUILTIN_CAMERA_SHAKE: {
			CameraKnocks::set_player_scale(value, p_entry.changed);
		} break;
		case BUILTIN_VSYNC: {
			if (DisplayServer::get_singleton()) {
				// "On" is the project's own kind of it, such as adaptive.
				const int on = initial_vsync == DisplayServerEnums::VSYNC_DISABLED ? int(DisplayServerEnums::VSYNC_ENABLED) : initial_vsync;
				DisplayServer::get_singleton()->window_set_vsync_mode(bool(value) ? DisplayServerEnums::VSyncMode(on) : DisplayServerEnums::VSYNC_DISABLED);
			}
		} break;
		case BUILTIN_LANGUAGE: {
			if (TranslationServer::get_singleton()) {
				TranslationServer::get_singleton()->set_locale(String(value).is_empty() ? initial_locale : String(value));
			}
		} break;
		case BUILTIN_FULLSCREEN:
		case BUILTIN_NONE: {
		} break;
	}
	if (p_entry.apply.is_valid()) {
		const Variant *args[1] = { &value };
		Variant result;
		Callable::CallError err;
		p_entry.apply.callp(args, 1, result, err);
		ERR_FAIL_COND_MSG(err.error != Callable::CallError::CALL_OK, vformat("Error applying the player setting \"%s\": %s.", p_key, Variant::get_callable_error_text(p_entry.apply, args, 1, err)));
	}
}

void PlayerSettings::_announce(const StringName &p_key) {
	for (uint32_t i = 0; i < bound.size();) {
		Control *control = ObjectDB::get_instance<Control>(bound[i].control);
		if (!control) {
			bound.remove_at_unordered(i);
			continue;
		}
		if (bound[i].key == p_key) {
			_refresh_control(control, p_key);
		}
		i++;
	}
	emit_signal(SNAME("changed"), p_key, _value_of(entries[p_key]));
}

void PlayerSettings::start(SceneTree *p_tree) {
	if (!FileAccess::exists(path)) {
		return;
	}
	_ensure_ready(); // The bus volumes are applied by this.
#ifndef WEB_ENABLED
	// Browsers only go full screen on a click, and there the page decides.
	const Entry &window = entries[SNAME("video/window_mode")];
	if (window.changed) {
		_apply(SNAME("video/window_mode"), window);
	}
#endif
	for (const StringName &key : { SNAME("video/vsync"), SNAME("video/camera_shake"), SNAME("language") }) {
		const Entry &entry = entries[key];
		if (entry.changed) {
			_apply(key, entry);
		}
	}
#ifdef WEB_ENABLED
	p_tree->get_root()->connect(SNAME("size_changed"), callable_mp(this, &PlayerSettings::_window_resized));
#endif
}

// The Escape key leaves a browser's full screen without asking the game.
void PlayerSettings::_window_resized() {
	SceneTree *tree = SceneTree::get_singleton();
	if (!applying_window && tree && tree->get_root()->get_mode() == Window::MODE_WINDOWED && bool(get_value(SNAME("video/fullscreen")))) {
		set_value(SNAME("video/window_mode"), "windowed");
	}
}

// ---- The file ----

void PlayerSettings::_load() {
	if (Engine::get_singleton()->is_editor_hint() || !FileAccess::exists(path)) {
		return;
	}
	Ref<ConfigFile> file;
	file.instantiate();
	const Error err = file->load(path);
	ERR_FAIL_COND_MSG(err != OK, vformat("Cannot read the player's settings from \"%s\": %s. The defaults are used.", path, error_names[err]));
	for (const String &section : { String("values"), String("defaults") }) {
		if (file->has_section(section)) {
			Dictionary &into = section == "values" ? stored : stored_defaults;
			for (const String &key : file->get_section_keys(section)) {
				into[StringName(key)] = file->get_value(section, key);
			}
		}
	}
}

void PlayerSettings::_store(const StringName &p_key, const Entry &p_entry) {
	if (p_entry.changed) {
		stored[p_key] = p_entry.value;
		stored_defaults[p_key] = p_entry.default_value;
	} else {
		stored.erase(p_key);
		stored_defaults.erase(p_key);
	}
	_queue_save();
}

void PlayerSettings::_queue_save() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	dirty = true;
	SceneTree *tree = SceneTree::get_singleton();
	if (save_queued || !tree) {
		return; // finish() saves in any case.
	}
	save_queued = true;
	tree->create_timer(SAVE_DELAY, true, false, true)->connect(SNAME("timeout"), callable_mp(this, &PlayerSettings::_save_queued));
}

void PlayerSettings::_save_queued() {
	save_queued = false;
	if (dirty) {
		save();
	}
}

Error PlayerSettings::save() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return OK;
	}
	_ensure_ready();
	dirty = false;
	Ref<ConfigFile> file;
	file.instantiate();
	for (const KeyValue<Variant, Variant> &E : stored) {
		file->set_value("values", E.key, E.value);
		if (stored_defaults.has(E.key)) {
			file->set_value("defaults", E.key, stored_defaults[E.key]);
		}
	}
	const Error err = file->save(path);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Cannot save the player's settings to \"%s\": %s.", path, error_names[err]));
	return OK;
}

void PlayerSettings::finish() {
	if (dirty) {
		save();
	}
}

// ---- Controls ----

void PlayerSettings::_refresh_control(Control *p_control, const StringName &p_key) {
	const Variant value = get_value(p_key);
	if (Range *range = Object::cast_to<Range>(p_control)) {
		if (entries[p_key].builtin == BUILTIN_BUS_VOLUME) {
			range->set_value_no_signal(Math::lerp(range->get_min(), range->get_max(), CLAMP(double(value), 0.0, 1.0)));
			range->queue_redraw();
		} else {
			range->set_value_no_signal(value);
			range->queue_redraw();
		}
	} else if (OptionButton *options = Object::cast_to<OptionButton>(p_control)) {
		for (int i = 0; i < options->get_item_count(); i++) {
			const Variant meta = options->get_item_metadata(i);
			const Variant item = meta.get_type() != Variant::NIL ? meta : (value.get_type() == Variant::INT ? Variant(options->get_item_id(i)) : Variant(options->get_item_text(i)));
			if (_same_setting(_convert_setting(item, value), value)) {
				options->select(i);
				return;
			}
		}
	} else if (BaseButton *button = Object::cast_to<BaseButton>(p_control)) {
		button->set_pressed_no_signal(value);
	} else if (LineEdit *edit = Object::cast_to<LineEdit>(p_control)) {
		if (edit->get_text() != String(value)) {
			edit->set_text(value);
		}
	}
}

void PlayerSettings::bind_control(Control *p_control, const StringName &p_key) {
	ERR_FAIL_NULL(p_control);
	if (!_find(p_key)) {
		return;
	}
	const ObjectID id = p_control->get_instance_id();
	if (Object::cast_to<Range>(p_control)) {
		p_control->connect(SceneStringName(value_changed), callable_mp(this, &PlayerSettings::_control_range_changed).bind(id, p_key));
	} else if (Object::cast_to<OptionButton>(p_control)) {
		p_control->connect(SceneStringName(item_selected), callable_mp(this, &PlayerSettings::_control_option_selected).bind(id, p_key));
	} else if (BaseButton *button = Object::cast_to<BaseButton>(p_control)) {
		ERR_FAIL_COND_MSG(!button->is_toggle_mode(), "A button needs toggle_mode to show a player setting.");
		p_control->connect(SceneStringName(toggled), callable_mp(this, &PlayerSettings::_control_toggled).bind(p_key));
	} else if (Object::cast_to<LineEdit>(p_control)) {
		p_control->connect(SceneStringName(text_changed), callable_mp(this, &PlayerSettings::_control_value_changed).bind(p_key));
	} else {
		ERR_FAIL_MSG(vformat("A %s cannot show a player setting. Use a Range (a slider or a spin box), a toggle button, an OptionButton or a LineEdit, or connect PlayerSettings.changed yourself.", p_control->get_class()));
	}
	BoundControl entry;
	entry.control = id;
	entry.key = p_key;
	bound.push_back(entry);
	_refresh_control(p_control, p_key);
}

void PlayerSettings::_control_range_changed(double p_value, ObjectID p_control, const StringName &p_key) {
	Range *range = ObjectDB::get_instance<Range>(p_control);
	if (range && entries[p_key].builtin == BUILTIN_BUS_VOLUME && range->get_max() > range->get_min()) {
		p_value = Math::inverse_lerp(range->get_min(), range->get_max(), p_value);
	}
	set_value(p_key, p_value);
}

void PlayerSettings::_control_toggled(bool p_on, const StringName &p_key) {
	set_value(p_key, p_on);
}

void PlayerSettings::_control_option_selected(int p_index, ObjectID p_control, const StringName &p_key) {
	OptionButton *options = ObjectDB::get_instance<OptionButton>(p_control);
	if (!options) {
		return;
	}
	const Variant meta = options->get_item_metadata(p_index);
	if (meta.get_type() != Variant::NIL) {
		set_value(p_key, meta);
	} else if (get_default(p_key).get_type() == Variant::INT) {
		set_value(p_key, options->get_item_id(p_index));
	} else {
		set_value(p_key, options->get_item_text(p_index));
	}
}

void PlayerSettings::_control_value_changed(const Variant &p_value, const StringName &p_key) {
	set_value(p_key, p_value);
}

// ---- Properties: `PlayerSettings.audio_music` in a page's bindings and in expressions ----

bool PlayerSettings::_set(const StringName &p_name, const Variant &p_value) {
	_ensure_ready();
	const StringName *key = aliases.getptr(p_name);
	if (!key) {
		return false;
	}
	set_value(*key, p_value);
	return true;
}

bool PlayerSettings::_get(const StringName &p_name, Variant &r_ret) const {
	const_cast<PlayerSettings *>(this)->_ensure_ready();
	const StringName *key = aliases.getptr(p_name);
	if (!key) {
		return false;
	}
	r_ret = get_value(*key);
	return true;
}

void PlayerSettings::_get_property_list(List<PropertyInfo> *p_list) const {
	if (!ready) {
		return; // Listing properties, as the documentation does, must not load anything.
	}
	for (const KeyValue<StringName, StringName> &E : aliases) {
		p_list->push_back(PropertyInfo(entries[E.value].default_value.get_type(), E.key, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE));
	}
}

void PlayerSettings::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add", "key", "default_value", "apply"), &PlayerSettings::add, DEFVAL(Callable()));
	ClassDB::bind_method(D_METHOD("has", "key"), &PlayerSettings::has);
	ClassDB::bind_method(D_METHOD("get_keys"), &PlayerSettings::get_keys);
	ClassDB::bind_method(D_METHOD("get_value", "key"), &PlayerSettings::get_value);
	ClassDB::bind_method(D_METHOD("set_value", "key", "value"), &PlayerSettings::set_value);
	ClassDB::bind_method(D_METHOD("get_default", "key"), &PlayerSettings::get_default);
	ClassDB::bind_method(D_METHOD("is_changed", "key"), &PlayerSettings::is_changed);
	ClassDB::bind_method(D_METHOD("reset", "key"), &PlayerSettings::reset);
	ClassDB::bind_method(D_METHOD("reset_all"), &PlayerSettings::reset_all);
	ClassDB::bind_method(D_METHOD("save"), &PlayerSettings::save);
	ClassDB::bind_method(D_METHOD("bind_control", "control", "key"), &PlayerSettings::bind_control);

	ADD_SIGNAL(MethodInfo("changed", PropertyInfo(Variant::STRING_NAME, "key"), PropertyInfo(Variant::NIL, "value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NIL_IS_VARIANT)));
}

PlayerSettings::PlayerSettings() {
	if (!singleton) {
		singleton = this;
	}
}

PlayerSettings::~PlayerSettings() {
	if (singleton == this) {
		singleton = nullptr;
	}
}
