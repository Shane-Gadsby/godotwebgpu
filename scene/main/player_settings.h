/**************************************************************************/
/*  player_settings.h                                                     */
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

#pragma once

#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/dictionary.h"

class Control;
class SceneTree;

// What the player chose: volumes, full screen, vertical synchronization, the language and the game's own. Only what differs from its
// default is saved, so a game that changes a default changes it for everyone who never touched that setting. A game that never uses
// this has no file, and then nothing here runs.
class PlayerSettings : public Object {
	GDCLASS(PlayerSettings, Object);

	static inline PlayerSettings *singleton = nullptr;

	enum Builtin : uint8_t {
		BUILTIN_NONE,
		BUILTIN_BUS_VOLUME,
		BUILTIN_WINDOW_MODE,
		BUILTIN_FULLSCREEN, // A view of the window mode as a bool, never saved itself.
		BUILTIN_VSYNC,
		BUILTIN_CAMERA_SHAKE,
		BUILTIN_LANGUAGE,
	};

	struct Entry {
		Variant default_value;
		Variant value;
		bool changed = false; // By the player: `value` is saved. Otherwise the default counts.
		Builtin builtin = BUILTIN_NONE;
		StringName bus;
		Callable apply;
	};

	struct BoundControl {
		ObjectID control;
		StringName key;
	};

	HashMap<StringName, Entry> entries; // In the order they were added.
	HashMap<StringName, StringName> aliases; // audio_music -> audio/music, for `PlayerSettings.audio_music` in a page's bindings.
	Dictionary stored; // The file, including settings the game has not added (yet).
	Dictionary stored_defaults; // What the default was when the value was saved.
	LocalVector<BoundControl> bound;

	String path = "user://player_settings.cfg";
	bool ready = false;
	bool dirty = false;
	bool save_queued = false;
	bool applying_window = false;
	String initial_locale;
	int initial_vsync = 1;

	void _ensure_ready();
	void _load();
	Entry *_add_entry(const StringName &p_key, const Variant &p_default, Builtin p_builtin);
	void _sync_buses();
	const Entry *_find(const StringName &p_key) const;
	Variant _value_of(const Entry &p_entry) const;
	void _apply(const StringName &p_key, const Entry &p_entry);
	void _store(const StringName &p_key, const Entry &p_entry);
	void _announce(const StringName &p_key);
	void _queue_save();
	void _save_queued();
	void _window_resized();

	void _control_range_changed(double p_value, ObjectID p_control, const StringName &p_key);
	void _control_toggled(bool p_on, const StringName &p_key);
	void _control_option_selected(int p_index, ObjectID p_control, const StringName &p_key);
	void _control_value_changed(const Variant &p_value, const StringName &p_key);
	void _refresh_control(Control *p_control, const StringName &p_key);

protected:
	static void _bind_methods();
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;

public:
	static PlayerSettings *get_singleton() { return singleton; }

	void add(const StringName &p_key, const Variant &p_default, const Callable &p_apply = Callable());
	bool has(const StringName &p_key) const;
	PackedStringArray get_keys() const;
	Variant get_value(const StringName &p_key) const;
	void set_value(const StringName &p_key, const Variant &p_value);
	Variant get_default(const StringName &p_key) const;
	bool is_changed(const StringName &p_key) const;
	void reset(const StringName &p_key);
	void reset_all();
	Error save();
	void bind_control(Control *p_control, const StringName &p_key);

	// Called before the first scene loads: applies what an earlier run saved.
	void start(SceneTree *p_tree);
	void finish();
	void set_path(const String &p_path) { path = p_path; } // Tests.

	PlayerSettings();
	~PlayerSettings();
};
