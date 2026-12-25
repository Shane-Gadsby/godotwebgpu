/**************************************************************************/
/*  lottie_texture.cpp                                                    */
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

#include "lottie_texture.h"

#include "core/config/engine.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "scene/main/scene_tree.h"

#include "modules/html_ui/view/html_deprecation.h"

static constexpr int64_t LOTTIE_TEXTURE_MAX_FILE_BYTES = 32 * 1024 * 1024;
static constexpr int LOTTIE_TEXTURE_MAX_DIMENSION = 8192;

LottieTexture::LottieTexture() {
	player.set_keep_texture(true);
}

LottieTexture::~LottieTexture() {
	_disconnect_loop();
	if (machine) {
		memdelete(machine);
	}
}

bool LottieTexture::is_supported() {
	return HtmlUI::LottiePlayer::is_supported();
}

static SceneTree *_main_tree() {
	return Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop());
}

void LottieTexture::_connect_loop() {
	SceneTree *tree = _main_tree();
	if (connected || !tree) {
		return;
	}
	last_ticks = Time::get_singleton()->get_ticks_usec();
	tree->connect(SNAME("process_frame"), callable_mp(this, &LottieTexture::_frame));
	connected = true;
}

void LottieTexture::_disconnect_loop() {
	if (!connected) {
		return;
	}
	connected = false;
	if (SceneTree *tree = _main_tree()) {
		const Callable c = callable_mp(this, &LottieTexture::_frame);
		if (tree->is_connected(SNAME("process_frame"), c)) {
			tree->disconnect(SNAME("process_frame"), c);
		}
	}
}

void LottieTexture::_frame() {
	const uint64_t now = Time::get_singleton()->get_ticks_usec();
	const double delta = (double)(now - last_ticks) / 1000000.0 * Engine::get_singleton()->get_time_scale();
	last_ticks = now;
	advance(delta);
}

Vector2i LottieTexture::_pixel_size() const {
	if (!player.is_loaded()) {
		return Vector2i();
	}
	if (render_size.x > 0 && render_size.y > 0) {
		return render_size;
	}
	const Vector2 s = player.get_size();
	return Vector2i(MAX(1, (int)Math::ceil(s.x)), MAX(1, (int)Math::ceil(s.y)));
}

void LottieTexture::_apply_theme() {
	// "" is the manifest's initial theme, "none" the file's own values, any other id a theme of the file.
	const String id = theme.is_empty() ? info.initial_theme : theme;
	const String *slots = (id.is_empty() || id == "none") ? nullptr : info.themes.getptr(id);
	if (!id.is_empty() && id != "none" && !slots) {
		WARN_PRINT(vformat("LottieTexture: the animation has no theme '%s'.", id));
	}
	applied_slots = slots ? *slots : String();
	player.set_slots(applied_slots);
}

void LottieTexture::_start_after_load() {
	player.set_loop(loop);
	player.set_speed(speed);
	bool start = autoplay;
	if (use_manifest_playback) {
		if (info.has_loop) {
			player.set_loop(info.loop);
		}
		if (info.has_speed) {
			player.set_speed(info.speed);
		}
		start = start || (info.has_autoplay && info.autoplay);
	}
	_apply_theme();
	if (machine) {
		memdelete(machine);
		machine = nullptr;
	}
	if (!state_machine_id.is_empty()) {
		if (load_state_machine(state_machine_id)) {
			start_state_machine();
			return; // the machine decides what plays
		}
		WARN_PRINT(vformat("LottieTexture: the file has no state machine '%s' it can read.", state_machine_id));
	}
	if (start) {
		play();
	}
}

Error LottieTexture::_load_bytes(const Vector<uint8_t> &p_bytes, const String &p_label) {
	_disconnect_loop();
	playing_wanted = false;
	const Error err = player.load(p_bytes.ptr(), p_bytes.size(), LOTTIE_TEXTURE_MAX_DIMENSION, &info.fonts);
	if (err == ERR_UNAVAILABLE) {
		WARN_PRINT("LottieTexture: this build has no Lottie support (built with lottie=no).");
	} else if (err != OK) {
		ERR_PRINT(vformat("LottieTexture: '%s' is not a Lottie animation ThorVG can read.", p_label));
	}
	if (err == OK) {
		_start_after_load();
	}
	emit_changed();
	return err;
}

void LottieTexture::set_file(const String &p_path) {
	file = p_path;
	info = HtmlUI::DotLottie::Info();
	if (p_path.is_empty()) {
		player.unload();
		_disconnect_loop();
		playing_wanted = false;
		emit_changed();
		return;
	}
	ERR_FAIL_COND_MSG(!FileAccess::exists(p_path), vformat("LottieTexture: '%s' does not exist.", p_path));
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ);
	ERR_FAIL_COND_MSG(f.is_null(), vformat("LottieTexture: cannot open '%s'.", p_path));
	ERR_FAIL_COND_MSG((int64_t)f->get_length() > LOTTIE_TEXTURE_MAX_FILE_BYTES, vformat("LottieTexture: '%s' is over %d MB, too big to be a Lottie animation.", p_path, LOTTIE_TEXTURE_MAX_FILE_BYTES / (1024 * 1024)));
	Vector<uint8_t> bytes = f->get_buffer(f->get_length());
	f.unref();
	if (HtmlUI::DotLottie::is_zip(bytes.ptr(), bytes.size())) {
		Vector<uint8_t> json;
		const Error zip_err = HtmlUI::DotLottie::read(p_path, json, &info);
		if (zip_err == ERR_UNAVAILABLE) {
			WARN_PRINT("LottieTexture: this build has no zip module, so a dotLottie (.lottie) file cannot be read.");
		}
		bytes = json;
	}
	_load_bytes(bytes, p_path);
}

Error LottieTexture::load_from_buffer(const PackedByteArray &p_json) {
	file = String();
	info = HtmlUI::DotLottie::Info();
	Vector<uint8_t> bytes;
	bytes.resize(p_json.size());
	if (p_json.size() > 0) {
		memcpy(bytes.ptrw(), p_json.ptr(), p_json.size());
	}
	return _load_bytes(bytes, "(buffer)");
}

void LottieTexture::set_render_size(const Vector2i &p_size) {
	if (p_size == render_size) {
		return;
	}
	render_size = Vector2i(MAX(0, p_size.x), MAX(0, p_size.y));
	if (player.is_loaded()) {
		bool recreated = false;
		player.get_texture(_pixel_size(), &recreated);
		emit_changed();
	}
}

void LottieTexture::set_loop(bool p_loop) {
	loop = p_loop;
	player.set_loop(p_loop);
}

void LottieTexture::set_speed(float p_speed) {
	speed = p_speed;
	player.set_speed(p_speed);
}

void LottieTexture::set_theme(const String &p_id) {
	theme = p_id;
	if (player.is_loaded()) {
		_apply_theme();
		player.render_current();
	}
}

PackedStringArray LottieTexture::get_theme_ids() const {
	PackedStringArray ids;
	for (const String &id : info.theme_ids) {
		ids.push_back(id);
	}
	return ids;
}

void LottieTexture::play() {
	if (!player.is_loaded()) {
		return;
	}
	player.play();
	playing_wanted = true;
	_connect_loop();
}

void LottieTexture::pause() {
	player.pause();
	playing_wanted = false;
	_disconnect_loop();
}

void LottieTexture::stop() {
	pause();
	player.set_time(0.0);
	player.render_current();
}

void LottieTexture::set_playing(bool p_playing) {
	if (p_playing) {
		play();
	} else {
		pause();
	}
}

void LottieTexture::advance(double p_delta) {
	if (!player.is_loaded()) {
		return;
	}
	const HtmlUI::LottiePlayer::Tick t = machine && machine->is_running() ? machine->tick(p_delta) : player.advance(p_delta);
	if (t.frame_changed) {
		bool recreated = false;
		player.get_texture(_pixel_size(), &recreated); // draws the frame into the texture
		if (recreated) {
			emit_changed();
		}
	}
	if (t.looped) {
		emit_signal(SNAME("looped"));
	}
	if (t.ended) {
		if (!(machine && machine->is_running())) {
			_disconnect_loop();
			playing_wanted = false;
		}
		emit_signal(SNAME("finished"));
	}
	_emit_machine_events();
}

// ---- The state machine ----

void LottieTexture::_draw_now() {
	bool recreated = false;
	player.get_texture(_pixel_size(), &recreated);
	if (recreated) {
		emit_changed();
	}
}

void LottieTexture::_emit_machine_events() {
	if (!machine) {
		return;
	}
	const Vector<HtmlUI::DotLottieStateMachine::Event> events = machine->take_events();
	for (const HtmlUI::DotLottieStateMachine::Event &e : events) {
		switch (e.type) {
			case HtmlUI::DotLottieStateMachine::Event::STARTED:
				emit_signal(SNAME("state_machine_started"));
				break;
			case HtmlUI::DotLottieStateMachine::Event::STOPPED:
				emit_signal(SNAME("state_machine_stopped"));
				break;
			case HtmlUI::DotLottieStateMachine::Event::TRANSITION:
				emit_signal(SNAME("state_changed"), e.from, e.to);
				break;
			case HtmlUI::DotLottieStateMachine::Event::STATE_ENTERED:
				emit_signal(SNAME("state_entered"), e.name);
				break;
			case HtmlUI::DotLottieStateMachine::Event::STATE_EXIT:
				emit_signal(SNAME("state_exited"), e.name);
				break;
			case HtmlUI::DotLottieStateMachine::Event::CUSTOM:
				emit_signal(SNAME("custom_event"), e.name);
				break;
			case HtmlUI::DotLottieStateMachine::Event::ERROR:
				emit_signal(SNAME("state_machine_error"), e.name);
				break;
			case HtmlUI::DotLottieStateMachine::Event::INTERNAL:
				if (!HtmlUI::DotLottieStateMachine::open_url_message(e.name)) { // an allowed OpenUrl is opened, not reported
					emit_signal(SNAME("open_url_requested"), e.name);
					if (has_connections(SNAME("internal_message"))) {
						HtmlUI::warn_deprecated("LottieTexture.internal_message", "the open_url_requested signal");
						emit_signal(SNAME("internal_message"), e.name);
					}
				}
				break;
			case HtmlUI::DotLottieStateMachine::Event::INPUT_CHANGED:
				emit_signal(SNAME("input_changed"), e.name, e.old_value, e.new_value);
				break;
			case HtmlUI::DotLottieStateMachine::Event::INPUT_FIRED:
				emit_signal(SNAME("input_fired"), e.name);
				break;
		}
	}
}

void LottieTexture::_install_machine(const String &p_json, const String &p_label) {
	if (machine) {
		machine->stop();
		_emit_machine_events();
		memdelete(machine);
		machine = nullptr;
	}
	HtmlUI::DotLottieStateMachine *m = memnew(HtmlUI::DotLottieStateMachine);
	String message;
	if (m->parse(p_json, message) != OK) {
		memdelete(m);
		ERR_PRINT(vformat("LottieTexture: the state machine %s is not one dotLottie can run: %s", p_label, message));
		return;
	}
	machine = m;
	machine->set_player(&player);
	// SetTheme: a theme of the file by id ("" or "none": its own values), as the `theme` property.
	machine->set_theme_setter([this](const String &p_theme) {
		const String id = p_theme.is_empty() ? String("none") : p_theme;
		if (id != "none" && !info.themes.has(id)) {
			return false;
		}
		// dotLottie's setTheme() lays the theme over the values the last one left; only "none" puts the file's own back.
		theme = id;
		applied_slots = id == "none" ? String() : HtmlUI::DotLottie::merge_slots(applied_slots, info.themes[id]);
		player.set_slots(applied_slots);
		player.render_current();
		return true;
	});
	machine->set_animation_loader([this](const String &p_animation) {
		Vector<uint8_t> json;
		HtmlUI::DotLottie::Info other;
		if (file.is_empty() || HtmlUI::DotLottie::read(file, json, &other, p_animation) != OK) {
			return false;
		}
		if (player.load(json.ptr(), json.size(), LOTTIE_TEXTURE_MAX_DIMENSION, &other.fonts) != OK) {
			return false;
		}
		_apply_theme();
		_draw_now();
		emit_changed();
		return true;
	},
			info.animation_id);
}

bool LottieTexture::load_state_machine(const String &p_id) {
	ERR_FAIL_COND_V(!player.is_loaded(), false);
	const String *text = info.state_machines.getptr(p_id);
	if (!text) {
		return false;
	}
	_install_machine(*text, "'" + p_id + "'");
	return machine != nullptr;
}

bool LottieTexture::load_state_machine_data(const String &p_json) {
	ERR_FAIL_COND_V(!player.is_loaded(), false);
	_install_machine(p_json, "(text)");
	return machine != nullptr;
}

bool LottieTexture::start_state_machine() {
	if (!machine) {
		return false;
	}
	const bool ok = machine->start();
	if (ok) {
		_connect_loop(); // the machine moves with the frames
	}
	_draw_now();
	_emit_machine_events();
	return ok;
}

void LottieTexture::stop_state_machine() {
	if (!machine) {
		return;
	}
	machine->stop();
	if (!playing_wanted) {
		_disconnect_loop();
	}
	_draw_now();
	_emit_machine_events();
}

void LottieTexture::set_state_machine(const String &p_id) {
	state_machine_id = p_id;
	if (!player.is_loaded()) {
		return; // applied when the file has loaded
	}
	if (p_id.is_empty()) {
		stop_state_machine();
		return;
	}
	if (load_state_machine(p_id)) {
		start_state_machine();
	} else {
		WARN_PRINT(vformat("LottieTexture: the file has no state machine '%s' it can read.", p_id));
	}
}

PackedStringArray LottieTexture::get_state_machine_ids() const {
	PackedStringArray ids;
	for (const String &id : info.state_machine_ids) {
		ids.push_back(id);
	}
	return ids;
}

String LottieTexture::get_state_machine_state() const {
	return machine ? machine->get_current_state() : String();
}

String LottieTexture::get_state_machine_status() const {
	if (!machine || machine->get_status() == HtmlUI::DotLottieStateMachine::STATUS_STOPPED) {
		return "stopped";
	}
	return machine->get_status() == HtmlUI::DotLottieStateMachine::STATUS_TWEENING ? "tweening" : "running";
}

Dictionary LottieTexture::get_state_machine_inputs() const {
	return machine ? machine->get_inputs() : Dictionary();
}

bool LottieTexture::set_state_machine_input(const String &p_name, const Variant &p_value) {
	if (!machine) {
		return false;
	}
	bool ok = false;
	switch (p_value.get_type()) {
		case Variant::BOOL:
			ok = machine->set_boolean_input(p_name, p_value);
			break;
		case Variant::INT:
		case Variant::FLOAT:
			ok = machine->set_numeric_input(p_name, (float)(double)p_value);
			break;
		case Variant::STRING:
		case Variant::STRING_NAME:
			ok = machine->set_string_input(p_name, p_value);
			break;
		default:
			ERR_PRINT("LottieTexture.set_state_machine_input() takes a bool, a number or a String.");
			break;
	}
	_draw_now();
	_emit_machine_events();
	return ok;
}

Variant LottieTexture::get_state_machine_input(const String &p_name) const {
	float f = 0.0f;
	bool b = false;
	String text;
	if (machine && machine->get_numeric_input(p_name, f)) {
		return f;
	}
	if (machine && machine->get_boolean_input(p_name, b)) {
		return b;
	}
	if (machine && machine->get_string_input(p_name, text)) {
		return text;
	}
	return Variant();
}

bool LottieTexture::fire_state_machine_event(const String &p_name) {
	const bool ok = machine && machine->fire(p_name);
	_draw_now();
	_emit_machine_events();
	return ok;
}

void LottieTexture::reset_state_machine_input(const String &p_name) {
	if (machine) {
		machine->reset_input(p_name);
		_draw_now();
		_emit_machine_events();
	}
}

bool LottieTexture::override_state_machine_state(const String &p_state, bool p_tick) {
	const bool ok = machine && machine->override_state(p_state, p_tick);
	_draw_now();
	_emit_machine_events();
	return ok;
}

void LottieTexture::post_pointer_event(const String &p_kind, const Vector2 &p_position) {
	if (!machine || !machine->is_running()) {
		return;
	}
	String k = p_kind.to_lower();
	if (k.begins_with("pointer")) {
		k = k.substr(7);
	}
	HtmlUI::DotLottieStateMachine::PointerKind kind;
	if (k == "down") {
		kind = HtmlUI::DotLottieStateMachine::POINTER_DOWN;
	} else if (k == "up") {
		kind = HtmlUI::DotLottieStateMachine::POINTER_UP;
	} else if (k == "move") {
		kind = HtmlUI::DotLottieStateMachine::POINTER_MOVE;
	} else if (k == "enter") {
		kind = HtmlUI::DotLottieStateMachine::POINTER_ENTER;
	} else if (k == "exit" || k == "leave") {
		kind = HtmlUI::DotLottieStateMachine::POINTER_EXIT;
	} else if (k == "click") {
		kind = HtmlUI::DotLottieStateMachine::POINTER_CLICK;
	} else {
		ERR_FAIL_MSG("LottieTexture.post_pointer_event(): the kind is \"down\", \"up\", \"move\", \"enter\", \"exit\" or \"click\".");
	}
	machine->post_pointer(kind, p_position);
	_draw_now();
	_emit_machine_events();
}

void LottieTexture::set_state_machine_open_url_policy(const PackedStringArray &p_whitelist, bool p_require_user_interaction) {
	if (!machine) {
		return;
	}
	Vector<String> list;
	for (const String &s : p_whitelist) {
		list.push_back(s);
	}
	machine->set_open_url_policy(list, p_require_user_interaction);
}

void LottieTexture::seek_frame(float p_frame) {
	player.set_frame(p_frame);
	player.get_texture(_pixel_size());
}

void LottieTexture::seek_progress(float p_progress) {
	player.set_progress(p_progress);
	player.get_texture(_pixel_size());
}

bool LottieTexture::set_marker(const String &p_name) {
	const bool ok = player.set_marker(p_name);
	player.get_texture(_pixel_size());
	return ok;
}

bool LottieTexture::set_segment(float p_begin, float p_end) {
	if (!player.is_loaded() || !Math::is_finite(p_begin) || !Math::is_finite(p_end)) {
		return false;
	}
	player.set_segment(p_begin, p_end);
	player.get_texture(_pixel_size());
	return true;
}

void LottieTexture::clear_segment() {
	player.clear_segment();
	player.get_texture(_pixel_size());
}

PackedStringArray LottieTexture::get_marker_names() const {
	PackedStringArray names;
	for (int i = 0; i < player.get_marker_count(); i++) {
		names.push_back(player.get_marker(i).name);
	}
	return names;
}

int LottieTexture::get_width() const {
	return _pixel_size().x;
}

int LottieTexture::get_height() const {
	return _pixel_size().y;
}

RID LottieTexture::get_rid() const {
	const Ref<Texture2D> t = player.get_texture(_pixel_size());
	return t.is_valid() ? t->get_rid() : RID();
}

Ref<Image> LottieTexture::get_image() const {
	if (player.get_texture(_pixel_size()).is_null() || player.get_image().is_null()) {
		return Ref<Image>();
	}
	return player.get_image()->duplicate();
}

#ifndef DISABLE_DEPRECATED
// The old property name, for resources and scripts saved with it. Not a property, so doctool keeps its methods listed.
bool LottieTexture::_get(const StringName &p_name, Variant &r_ret) const {
	if (p_name == SNAME("speed")) {
		r_ret = _deprecated_get_speed();
		return true;
	}
	return false;
}

bool LottieTexture::_set(const StringName &p_name, const Variant &p_value) {
	if (p_name == SNAME("speed")) {
		_deprecated_set_speed(p_value);
		return true;
	}
	return false;
}
#endif

void LottieTexture::_bind_methods() {
	ClassDB::bind_static_method("LottieTexture", D_METHOD("is_supported"), &LottieTexture::is_supported);
	ClassDB::bind_method(D_METHOD("set_file", "path"), &LottieTexture::set_file);
	ClassDB::bind_method(D_METHOD("get_file"), &LottieTexture::get_file);
	ClassDB::bind_method(D_METHOD("load_from_buffer", "json"), &LottieTexture::load_from_buffer);
	ClassDB::bind_method(D_METHOD("set_render_size", "size"), &LottieTexture::set_render_size);
	ClassDB::bind_method(D_METHOD("get_render_size"), &LottieTexture::get_render_size);
	ClassDB::bind_method(D_METHOD("set_autoplay", "autoplay"), &LottieTexture::set_autoplay);
	ClassDB::bind_method(D_METHOD("get_autoplay"), &LottieTexture::get_autoplay);
	ClassDB::bind_method(D_METHOD("set_loop", "loop"), &LottieTexture::set_loop);
	ClassDB::bind_method(D_METHOD("get_loop"), &LottieTexture::get_loop);
	ClassDB::bind_method(D_METHOD("set_playback_rate", "rate"), &LottieTexture::set_speed);
	ClassDB::bind_method(D_METHOD("get_playback_rate"), &LottieTexture::get_speed);
	ClassDB::bind_method(D_METHOD("set_use_manifest_playback", "enabled"), &LottieTexture::set_use_manifest_playback);
	ClassDB::bind_method(D_METHOD("get_use_manifest_playback"), &LottieTexture::get_use_manifest_playback);
	ClassDB::bind_method(D_METHOD("set_theme", "id"), &LottieTexture::set_theme);
	ClassDB::bind_method(D_METHOD("get_theme"), &LottieTexture::get_theme);
	ClassDB::bind_method(D_METHOD("get_theme_ids"), &LottieTexture::get_theme_ids);
	ClassDB::bind_method(D_METHOD("set_playing", "playing"), &LottieTexture::set_playing);
	ClassDB::bind_method(D_METHOD("is_playing"), &LottieTexture::is_playing);
	ClassDB::bind_method(D_METHOD("play"), &LottieTexture::play);
	ClassDB::bind_method(D_METHOD("pause"), &LottieTexture::pause);
	ClassDB::bind_method(D_METHOD("stop"), &LottieTexture::stop);
	ClassDB::bind_method(D_METHOD("advance", "delta"), &LottieTexture::advance_msec);
	ClassDB::bind_method(D_METHOD("set_frame", "frame"), &LottieTexture::seek_frame);
	ClassDB::bind_method(D_METHOD("set_progress", "progress"), &LottieTexture::seek_progress);
	ClassDB::bind_method(D_METHOD("get_frame"), &LottieTexture::get_frame);
	ClassDB::bind_method(D_METHOD("get_progress"), &LottieTexture::get_progress);
	ClassDB::bind_method(D_METHOD("get_frame_count"), &LottieTexture::get_frame_count);
	ClassDB::bind_method(D_METHOD("get_frame_rate"), &LottieTexture::get_frame_rate);
	ClassDB::bind_method(D_METHOD("get_duration"), &LottieTexture::get_duration_msec);
	ClassDB::bind_method(D_METHOD("set_marker", "name"), &LottieTexture::set_marker);
	ClassDB::bind_method(D_METHOD("set_segment", "begin", "end"), &LottieTexture::set_segment);
	ClassDB::bind_method(D_METHOD("clear_segment"), &LottieTexture::clear_segment);
	ClassDB::bind_method(D_METHOD("get_marker_names"), &LottieTexture::get_marker_names);
	ClassDB::bind_method(D_METHOD("set_state_machine", "id"), &LottieTexture::set_state_machine);
	ClassDB::bind_method(D_METHOD("get_state_machine"), &LottieTexture::get_state_machine);
	ClassDB::bind_method(D_METHOD("get_state_machine_ids"), &LottieTexture::get_state_machine_ids);
	ClassDB::bind_method(D_METHOD("load_state_machine", "id"), &LottieTexture::load_state_machine);
	ClassDB::bind_method(D_METHOD("load_state_machine_data", "json"), &LottieTexture::load_state_machine_data);
	ClassDB::bind_method(D_METHOD("start_state_machine"), &LottieTexture::start_state_machine);
	ClassDB::bind_method(D_METHOD("stop_state_machine"), &LottieTexture::stop_state_machine);
	ClassDB::bind_method(D_METHOD("is_state_machine_running"), &LottieTexture::is_state_machine_running);
	ClassDB::bind_method(D_METHOD("get_state_machine_state"), &LottieTexture::get_state_machine_state);
	ClassDB::bind_method(D_METHOD("get_state_machine_status"), &LottieTexture::get_state_machine_status);
	ClassDB::bind_method(D_METHOD("get_state_machine_inputs"), &LottieTexture::get_state_machine_inputs);
	ClassDB::bind_method(D_METHOD("set_state_machine_input", "name", "value"), &LottieTexture::set_state_machine_input);
	ClassDB::bind_method(D_METHOD("get_state_machine_input", "name"), &LottieTexture::get_state_machine_input);
	ClassDB::bind_method(D_METHOD("fire_state_machine_event", "name"), &LottieTexture::fire_state_machine_event);
	ClassDB::bind_method(D_METHOD("reset_state_machine_input", "name"), &LottieTexture::reset_state_machine_input);
	ClassDB::bind_method(D_METHOD("override_state_machine_state", "state", "tick"), &LottieTexture::override_state_machine_state, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("post_pointer_event", "kind", "position"), &LottieTexture::post_pointer_event);
	ClassDB::bind_method(D_METHOD("set_state_machine_open_url_policy", "whitelist", "require_user_interaction"), &LottieTexture::set_state_machine_open_url_policy, DEFVAL(true));

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "file", PROPERTY_HINT_FILE, "*.json,*.lottie"), "set_file", "get_file");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "render_size", PROPERTY_HINT_NONE, "suffix:px"), "set_render_size", "get_render_size");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "autoplay"), "set_autoplay", "get_autoplay");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loop"), "set_loop", "get_loop");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "playback_rate", PROPERTY_HINT_RANGE, "-64,64,0.01,or_less,or_greater"), "set_playback_rate", "get_playback_rate");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_manifest_playback"), "set_use_manifest_playback", "get_use_manifest_playback");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "theme"), "set_theme", "get_theme");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "state_machine"), "set_state_machine", "get_state_machine");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "frame", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_frame", "get_frame");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "progress", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_progress", "get_progress");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "playing", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_playing", "is_playing");

	ADD_SIGNAL(MethodInfo("looped"));
	ADD_SIGNAL(MethodInfo("finished"));
	ADD_SIGNAL(MethodInfo("state_machine_started"));
	ADD_SIGNAL(MethodInfo("state_machine_stopped"));
	ADD_SIGNAL(MethodInfo("state_changed", PropertyInfo(Variant::STRING, "from"), PropertyInfo(Variant::STRING, "to")));
	ADD_SIGNAL(MethodInfo("state_entered", PropertyInfo(Variant::STRING, "state")));
	ADD_SIGNAL(MethodInfo("state_exited", PropertyInfo(Variant::STRING, "state")));
	ADD_SIGNAL(MethodInfo("custom_event", PropertyInfo(Variant::STRING, "message")));
	ADD_SIGNAL(MethodInfo("state_machine_error", PropertyInfo(Variant::STRING, "message")));
	ADD_SIGNAL(MethodInfo("open_url_requested", PropertyInfo(Variant::STRING, "message")));
	// Deprecated name (html_deprecation.h).
	ADD_SIGNAL(MethodInfo("internal_message", PropertyInfo(Variant::STRING, "message")));
	ADD_SIGNAL(MethodInfo("input_changed", PropertyInfo(Variant::STRING, "name"), PropertyInfo(Variant::NIL, "old_value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT), PropertyInfo(Variant::NIL, "new_value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT)));
	ADD_SIGNAL(MethodInfo("input_fired", PropertyInfo(Variant::STRING, "name")));

	// Deprecated names (html_deprecation.h).
	ClassDB::bind_method(D_METHOD("set_speed", "speed"), &LottieTexture::_deprecated_set_speed);
	ClassDB::bind_method(D_METHOD("get_speed"), &LottieTexture::_deprecated_get_speed);
	// The old property, for scenes and resources that name it: its methods have to be bound first.
	ClassDB::bind_method(D_METHOD("seek_frame", "frame"), &LottieTexture::_deprecated_seek_frame);
	ClassDB::bind_method(D_METHOD("seek_progress", "progress"), &LottieTexture::_deprecated_seek_progress);
}
