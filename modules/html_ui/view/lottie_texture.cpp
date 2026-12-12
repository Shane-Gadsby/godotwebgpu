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

static constexpr int64_t LOTTIE_TEXTURE_MAX_FILE_BYTES = 32 * 1024 * 1024;
static constexpr int LOTTIE_TEXTURE_MAX_DIMENSION = 8192;

LottieTexture::LottieTexture() {
	player.set_keep_texture(true);
}

LottieTexture::~LottieTexture() {
	_disconnect_loop();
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
	player.set_slots(slots ? *slots : String());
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
	if (start) {
		play();
	}
}

Error LottieTexture::_load_bytes(const Vector<uint8_t> &p_bytes, const String &p_label) {
	_disconnect_loop();
	playing_wanted = false;
	const Error err = player.load(p_bytes.ptr(), p_bytes.size(), LOTTIE_TEXTURE_MAX_DIMENSION);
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
	const HtmlUI::LottiePlayer::Tick t = player.advance(p_delta);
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
		_disconnect_loop();
		playing_wanted = false;
		emit_signal(SNAME("finished"));
	}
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

void LottieTexture::set_segment(float p_begin, float p_end) {
	player.set_segment(p_begin, p_end);
	player.get_texture(_pixel_size());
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
	ClassDB::bind_method(D_METHOD("set_speed", "speed"), &LottieTexture::set_speed);
	ClassDB::bind_method(D_METHOD("get_speed"), &LottieTexture::get_speed);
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
	ClassDB::bind_method(D_METHOD("advance", "delta"), &LottieTexture::advance);
	ClassDB::bind_method(D_METHOD("seek_frame", "frame"), &LottieTexture::seek_frame);
	ClassDB::bind_method(D_METHOD("seek_progress", "progress"), &LottieTexture::seek_progress);
	ClassDB::bind_method(D_METHOD("get_frame"), &LottieTexture::get_frame);
	ClassDB::bind_method(D_METHOD("get_progress"), &LottieTexture::get_progress);
	ClassDB::bind_method(D_METHOD("get_frame_count"), &LottieTexture::get_frame_count);
	ClassDB::bind_method(D_METHOD("get_frame_rate"), &LottieTexture::get_frame_rate);
	ClassDB::bind_method(D_METHOD("get_duration"), &LottieTexture::get_duration);
	ClassDB::bind_method(D_METHOD("set_marker", "name"), &LottieTexture::set_marker);
	ClassDB::bind_method(D_METHOD("set_segment", "begin", "end"), &LottieTexture::set_segment);
	ClassDB::bind_method(D_METHOD("clear_segment"), &LottieTexture::clear_segment);
	ClassDB::bind_method(D_METHOD("get_marker_names"), &LottieTexture::get_marker_names);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "file", PROPERTY_HINT_FILE, "*.json,*.lottie"), "set_file", "get_file");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "render_size", PROPERTY_HINT_NONE, "suffix:px"), "set_render_size", "get_render_size");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "autoplay"), "set_autoplay", "get_autoplay");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loop"), "set_loop", "get_loop");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed", PROPERTY_HINT_RANGE, "-64,64,0.01,or_less,or_greater"), "set_speed", "get_speed");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_manifest_playback"), "set_use_manifest_playback", "get_use_manifest_playback");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "theme"), "set_theme", "get_theme");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "playing", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_playing", "is_playing");

	ADD_SIGNAL(MethodInfo("looped"));
	ADD_SIGNAL(MethodInfo("finished"));
}
