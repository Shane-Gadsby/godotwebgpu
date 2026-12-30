/**************************************************************************/
/*  html_view_sound.cpp                                                   */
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

#include "html_view.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_uid.h"
#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_server.h"

using namespace HtmlUI;

// UI sounds: `-godot-sound-hover` and its siblings name a sound for an event, and this file decides when the event happens
// (a pointer enters an element once, not on every move; the keyboard or gamepad moves the focus), looks the sound up in the
// view's HtmlSoundTheme or the project's, rate limits it and plays it on the UI bus with AudioStreamPlayer, so a web export
// plays it through the Sample driver like any other sound. Every request that passes the limit is also announced by
// `ui_sound_requested` (the hook tests and games listen on), whether or not anything is played.

namespace {

const char *const sound_event_names[ComputedStyle::SOUND_EVENT_COUNT] = { "hover", "press", "focus", "open", "close", "change", "drag", "drop", "error", "type" };

const int MAX_UI_PLAYERS = 16;
const float DEFAULT_MIN_INTERVAL = 0.08f;
const int DEFAULT_MAX_POLYPHONY = 2;

int sound_event_from_name(const String &p_name) {
	for (int i = 0; i < ComputedStyle::SOUND_EVENT_COUNT; i++) {
		if (p_name == sound_event_names[i]) {
			return i;
		}
	}
	return -1;
}

} // namespace

Ref<HtmlSoundTheme> HtmlView::_effective_sound_theme() const {
	if (sound_theme.is_valid()) {
		return sound_theme;
	}
	return HtmlSoundTheme::get_default();
}

StringName HtmlView::get_ui_sound_bus() const {
	AudioServer *audio = AudioServer::get_singleton();
	auto usable = [&](const StringName &p_bus) {
		return p_bus != StringName() && (!audio || audio->get_bus_index(p_bus) >= 0);
	};
	if (usable(sound_bus)) {
		return sound_bus;
	}
	const Ref<HtmlSoundTheme> theme = _effective_sound_theme();
	if (theme.is_valid() && usable(theme->get_bus())) {
		return theme->get_bus();
	}
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/audio/bus")) {
		const StringName project_bus = String(GLOBAL_GET("html_ui/audio/bus"));
		if (usable(project_bus)) {
			return project_bus;
		}
	}
	return SNAME("Master");
}

// The sound of a plain .wav, .ogg or .mp3 file, read as bytes and decoded by the stream class itself, never by ResourceLoader: what a
// sandboxed page may play. Null for anything else.
static Ref<AudioStream> load_plain_sound(const String &p_path) {
	const String ext = p_path.get_extension().to_lower();
	const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(p_path);
	if (bytes.is_empty()) {
		return Ref<AudioStream>();
	}
	if (ext == "wav") {
		return AudioStreamWAV::load_from_buffer(bytes, Dictionary());
	}
	// The decoders of the vorbis and mp3 modules, by name, so a build without one simply cannot play that kind.
	const StringName decoder = ext == "ogg" ? StringName("AudioStreamOggVorbis") : (ext == "mp3" ? StringName("AudioStreamMP3") : StringName());
	const MethodBind *load = decoder == StringName() ? nullptr : ClassDB::get_method(decoder, "load_from_buffer");
	if (!load) {
		return Ref<AudioStream>();
	}
	const Variant data = bytes;
	const Variant *args[1] = { &data };
	Callable::CallError ce;
	const Variant result = load->call(nullptr, args, 1, ce);
	return ce.error == Callable::CallError::CALL_OK ? Ref<AudioStream>(result) : Ref<AudioStream>();
}

Ref<AudioStream> HtmlView::_ui_sound_stream(const String &p_key) {
	if (p_key.contains("://")) {
		// A file the page (or a script) names goes through the same gate as every other file a page reads, before the cache: a page
		// that may not read res://secret.ogg gets no sound from it, whoever loaded it first. A uid:// is looked at as the path it names.
		const String path = p_key.begins_with("uid://") ? ResourceUID::ensure_path(p_key) : p_key;
		if (!gate.allows_path(path)) {
			gate.warn_once("sound:" + path, vformat("HtmlView: the UI sound '%s' is outside the folders this page may read (html_ui/security/allowed_roots). Move the file into an allowed folder, or add its folder to that setting.", path));
			return Ref<AudioStream>();
		}
		if (!gate.allows_file_kind(ResourceGate::FILE_SOUND, path)) {
			return Ref<AudioStream>();
		}
		HashMap<String, Ref<AudioStream>>::Iterator it = ui_sound.streams.find(path);
		if (it) {
			return it->value;
		}
		Ref<AudioStream> stream;
		if (gate.is_sandboxed()) {
			stream = load_plain_sound(path);
		} else if (ResourceLoader::exists(path)) {
			stream = ResourceLoader::load(path, "AudioStream");
		}
		if (stream.is_null()) {
			report_problem(HtmlConsole::LEVEL_WARNING, String(), 0, 0, INVALID_NODE, "UI sound", vformat("'%s' is not an audio stream (a missing file, or not .ogg, .wav or .mp3), so it is not played.", path), "Check the file named by -godot-sound-* in the CSS (or by the HtmlSoundTheme): the path, and that it is a .wav, .ogg or .mp3.");
		}
		ui_sound.streams[path] = stream;
		return stream;
	}
	if (sound_theme.is_valid() && sound_theme->has_sound(p_key)) {
		return sound_theme->get_sound(p_key);
	}
	const Ref<HtmlSoundTheme> project_theme = HtmlSoundTheme::get_default();
	if (project_theme.is_valid() && project_theme->has_sound(p_key)) {
		return project_theme->get_sound(p_key);
	}
	return Ref<AudioStream>();
}

bool HtmlView::_ui_sound_play(const String &p_key, float p_volume_db, float p_pitch) {
	if (!is_inside_tree()) {
		return false;
	}
	const Ref<AudioStream> stream = _ui_sound_stream(p_key);
	if (stream.is_null()) {
		return false;
	}
	const Ref<HtmlSoundTheme> theme = _effective_sound_theme();
	const int max_polyphony = theme.is_valid() ? theme->get_max_polyphony() : DEFAULT_MAX_POLYPHONY;
	int same = 0;
	AudioStreamPlayer *idle = nullptr;
	for (const ObjectID &id : ui_sound.players) {
		AudioStreamPlayer *player = ObjectDB::get_instance<AudioStreamPlayer>(id);
		if (!player) {
			continue;
		}
		if (player->is_playing()) {
			if (player->get_stream() == stream) {
				same++;
			}
		} else if (!idle) {
			idle = player;
		}
	}
	if (same >= max_polyphony) {
		return false; // this sound already plays as often as the theme allows
	}
	if (!idle) {
		if ((int)ui_sound.players.size() >= MAX_UI_PLAYERS) {
			return false;
		}
		idle = memnew(AudioStreamPlayer);
		add_child(idle, false, INTERNAL_MODE_BACK);
		ui_sound.players.push_back(idle->get_instance_id());
	}
	idle->set_stream(stream);
	idle->set_bus(get_ui_sound_bus());
	idle->set_volume_db(p_volume_db + (theme.is_valid() ? theme->get_volume_db() : 0.0f));
	idle->set_pitch_scale(MAX(p_pitch, 0.01f));
	idle->play();
	return true;
}

bool HtmlView::_ui_sound_request(const String &p_key, int p_event, NodeId p_node, float p_volume_db, float p_pitch, bool p_forced) {
	_catch_up();
	if (!manual_clock && (!is_inside_tree() || (!can_process() && !get_tree()->is_paused()))) {
		// No frames come to this view (a paused tree is not that: it keeps the clock still on purpose): the wall clock moves it.
		const uint64_t usec = OS::get_singleton()->get_ticks_usec();
		if (ui_sound.wall_usec != 0) {
			ui_sound.clock += (double)(usec - ui_sound.wall_usec) / 1000000.0;
		}
		ui_sound.wall_usec = usec;
	}
	const double now = ui_sound.clock;
	if (!p_forced) {
		const Ref<HtmlSoundTheme> theme = _effective_sound_theme();
		const double interval = theme.is_valid() ? theme->get_min_interval() : DEFAULT_MIN_INTERVAL;
		HashMap<String, double>::ConstIterator it = ui_sound.last_played.find(p_key);
		if (it && now - it->value < interval) {
			return false; // the same sound a moment ago: a held D-pad or a fast wiggle of the pointer
		}
	}
	ui_sound.last_played[p_key] = now;
	Ref<HtmlElement> element;
	if (p_node != INVALID_NODE && dom.is_alive(p_node)) {
		element = get_element_handle(p_node);
	}
	{
		HtmlConsole::Scope scope(get_instance_id(), nullptr, HtmlConsole::Scope::SIGNAL, &SNAME("ui_sound_requested"), p_node);
		emit_signal(SNAME("ui_sound_requested"), p_key, p_event >= 0 ? String(sound_event_names[p_event]) : String(), element, p_volume_db, p_pitch);
	}
	if (sounds_enabled) {
		_ui_sound_play(p_key, p_volume_db, p_pitch);
	}
	return true;
}

bool HtmlView::is_sound_reduced() const {
	const SoundPreference preference = reduced_sound != SOUND_AUTO ? reduced_sound : (SoundPreference)project_a11y.reduced_sound;
	return preference == SOUND_REDUCED;
}

// With the reduced preference the cues that come with every move of the pointer, the focus or a value (hover, focus, change, drag,
// drop) are left out; the ones that answer a decision (press, open, close, error) stay.
bool HtmlView::_ui_sound_reduced_skips(SoundEvent p_event) const {
	if (!is_sound_reduced()) {
		return false;
	}
	return p_event != ComputedStyle::SOUND_PRESS && p_event != ComputedStyle::SOUND_OPEN && p_event != ComputedStyle::SOUND_CLOSE && p_event != ComputedStyle::SOUND_ERROR;
}

// The close of a popover or dialog the page took down behind the view's back. An element taken out of the document is no longer
// styled, and the update that would end in the sound would not find its -godot-sound-close: it sounds now, from the style it had.
// One still in the document waits for the end of the update, when its own style is final.
void HtmlView::_sound_close_behind_back(const NodeRef &p_node) {
	if (!_alive(p_node)) {
		return;
	}
	if (_in_document(p_node.id)) {
		ui_sound.deferred_close.push_back(p_node);
	} else {
		_ui_sound(ComputedStyle::SOUND_CLOSE, p_node.id);
	}
}

// An element about to be destroyed: when it is a dialog or a popover that is open, its close sounds now, while it still has its style.
void HtmlView::_sound_close_if_open(NodeId p_node) {
	if (!dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT) {
		return;
	}
	static const StringName t_dialog("dialog");
	bool open = false;
	if (dom.get(p_node).tag == t_dialog) {
		open = dialog_previous_focus.has(p_node) || dialog_is_modal(p_node);
	}
	for (const PopoverEntry &e : popovers) {
		open = open || (_alive(e.node) && e.node.id == p_node);
	}
	if (open) {
		_ui_sound(ComputedStyle::SOUND_CLOSE, p_node);
	}
}

bool HtmlView::_ui_sound(SoundEvent p_event, NodeId p_node, bool p_forced) {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node) || _ui_sound_reduced_skips(p_event)) {
		return false;
	}
	const ComputedStyle *st = _style_of(p_node);
	if (!st || st->inherited_ui().sound[p_event] == StringName()) {
		return false;
	}
	float pitch = st->inherited_ui().sound_pitch_min;
	if (st->inherited_ui().sound_pitch_max > st->inherited_ui().sound_pitch_min) {
		pitch = Math::random(st->inherited_ui().sound_pitch_min, st->inherited_ui().sound_pitch_max);
	}
	return _ui_sound_request(String(st->inherited_ui().sound[p_event]), p_event, p_node, Math::linear_to_db(MAX(st->inherited_ui().sound_volume, 0.0f)), pitch, p_forced);
}

bool HtmlView::play_ui_sound(const String &p_sound, float p_volume_db, float p_pitch_scale) {
	ERR_FAIL_COND_V_MSG(p_sound.is_empty(), false, "play_ui_sound() needs the name of a sound in the sound theme, or a res:// path.");
	return _ui_sound_request(p_sound, -1, INVALID_NODE, p_volume_db, p_pitch_scale, true);
}

bool HtmlView::play_element_sound(NodeId p_node, const String &p_event) {
	const int event = sound_event_from_name(p_event);
	ERR_FAIL_COND_V_MSG(event < 0, false, vformat("'%s' is not a sound event (hover, press, focus, open, close, change, drag, drop, error).", p_event));
	update_now();
	return _ui_sound((SoundEvent)event, p_node, true);
}

NodeId HtmlView::_sound_target(NodeId p_node, SoundEvent p_event) const {
	static const StringName t_label("label"), t_option("option"), t_summary("summary");
	static const AttrName a_disabled("disabled");
	for (NodeId n = p_node; n != INVALID_NODE && dom.is_alive(n); n = dom.get(n).parent) {
		const HtmlUI::Node &node = dom.get(n);
		if (node.type != NODE_ELEMENT) {
			continue;
		}
		if ((node.state & STATE_DISABLED) || dom.has_attribute(n, a_disabled)) {
			return INVALID_NODE;
		}
		const ComputedStyle *st = _style_of(n);
		if (!st) {
			continue;
		}
		if (_is_focusable(n) || node.tag == t_label || node.tag == t_option || node.tag == t_summary) {
			return n;
		}
		const ComputedStyle *parent_style = node.parent != INVALID_NODE ? _style_of(node.parent) : nullptr;
		if (!parent_style || st->inherited_ui().sound[p_event] != parent_style->inherited_ui().sound[p_event]) {
			return n; // a rule written for this element
		}
	}
	return INVALID_NODE;
}

void HtmlView::_sound_hover(NodeId p_node, const Ref<InputEventMouse> &p_mouse) {
	if (p_node == INVALID_NODE || p_mouse.is_null() || Pointers::is_emulated(p_mouse)) {
		if (p_node == INVALID_NODE) {
			ui_sound.hover_target = NodeRef();
		}
		return; // a touch has no hover
	}
	if (_alive(active_chain)) {
		return; // a button is held: a drag across the page, not a pointer looking around
	}
	const NodeId target = _sound_target(p_node, ComputedStyle::SOUND_HOVER);
	if (target == INVALID_NODE) {
		ui_sound.hover_target = NodeRef();
		return;
	}
	if (_alive(ui_sound.hover_target) && ui_sound.hover_target.id == target) {
		return; // still inside the same element, say on its label
	}
	ui_sound.hover_target = _ref(target);
	_ui_sound(ComputedStyle::SOUND_HOVER, target);
}

// A value the player changed: a slider while it moves (`input`), a checkbox, radio, select, colour or date when it is committed
// (`change`). Text being typed is not a UI sound.
void HtmlView::_sound_value_event(const String &p_type, NodeId p_node) {
	if (!dom.is_alive(p_node)) {
		return;
	}
	const StringName tag = dom.get(p_node).tag;
	bool counts = false;
	if (tag == SNAME("select")) {
		counts = p_type == "change";
	} else if (tag == SNAME("input")) {
		const String *type_attr = dom.get_attribute(p_node, SNAME("type"));
		const String type = type_attr ? type_attr->to_lower() : String("text");
		if (type == "range") {
			counts = p_type == "input";
		} else if (type == "checkbox" || type == "radio" || type == "color" || type == "date" || type == "time" || type == "datetime-local" || type == "month" || type == "week") {
			counts = p_type == "change";
		}
	}
	if (counts) {
		_ui_sound(ComputedStyle::SOUND_CHANGE, p_node);
	}
}

void HtmlView::_bind_sound_methods() {
	ClassDB::bind_method(D_METHOD("set_sound_theme", "theme"), &HtmlView::set_sound_theme);
	ClassDB::bind_method(D_METHOD("get_sound_theme"), &HtmlView::get_sound_theme);
	ClassDB::bind_method(D_METHOD("set_sound_bus", "bus"), &HtmlView::set_sound_bus);
	ClassDB::bind_method(D_METHOD("get_sound_bus"), &HtmlView::get_sound_bus);
	ClassDB::bind_method(D_METHOD("set_sounds_enabled", "enabled"), &HtmlView::set_sounds_enabled);
	ClassDB::bind_method(D_METHOD("is_sounds_enabled"), &HtmlView::get_sounds_enabled);
	ClassDB::bind_method(D_METHOD("set_reduced_sound", "preference"), &HtmlView::set_reduced_sound);
	ClassDB::bind_method(D_METHOD("get_reduced_sound"), &HtmlView::get_reduced_sound);
	ClassDB::bind_method(D_METHOD("is_sound_reduced"), &HtmlView::is_sound_reduced);
	ClassDB::bind_method(D_METHOD("get_ui_sound_bus"), &HtmlView::get_ui_sound_bus);
	ClassDB::bind_method(D_METHOD("get_ui_sound_stream", "sound"), &HtmlView::get_ui_sound_stream);
	ClassDB::bind_method(D_METHOD("play_ui_sound", "sound", "volume_db", "pitch_scale"), &HtmlView::play_ui_sound, DEFVAL(0.0f), DEFVAL(1.0f));
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sound_theme", PROPERTY_HINT_RESOURCE_TYPE, "HtmlSoundTheme"), "set_sound_theme", "get_sound_theme");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "sound_bus"), "set_sound_bus", "get_sound_bus");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sounds_enabled"), "set_sounds_enabled", "is_sounds_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "reduced_sound", PROPERTY_HINT_ENUM, "Auto,Normal,Reduced"), "set_reduced_sound", "get_reduced_sound");
	BIND_ENUM_CONSTANT(SOUND_AUTO);
	BIND_ENUM_CONSTANT(SOUND_NORMAL);
	BIND_ENUM_CONSTANT(SOUND_REDUCED);
	// Deprecated names (html_deprecation.h); a constant cannot warn.
	ClassDB::bind_integer_constant(get_class_static(), StringName(), "SOUNDS_AUTO", SOUND_AUTO);
	ClassDB::bind_integer_constant(get_class_static(), StringName(), "SOUNDS_NORMAL", SOUND_NORMAL);
	ClassDB::bind_integer_constant(get_class_static(), StringName(), "SOUNDS_REDUCED", SOUND_REDUCED);
	ADD_SIGNAL(MethodInfo("ui_sound_requested", PropertyInfo(Variant::STRING, "sound"), PropertyInfo(Variant::STRING, "event"), PropertyInfo(Variant::OBJECT, "element", PROPERTY_HINT_RESOURCE_TYPE, "HtmlElement"), PropertyInfo(Variant::FLOAT, "volume_db"), PropertyInfo(Variant::FLOAT, "pitch_scale")));
}
