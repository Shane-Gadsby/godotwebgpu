/**************************************************************************/
/*  lottie_texture.h                                                      */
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

#include "dotlottie.h"
#include "dotlottie_state_machine.h"
#include "lottie_player.h"

#include "scene/resources/texture.h"

#include "modules/html_ui/view/html_deprecation.h"

// A Lottie animation (a `.json`, or a dotLottie `.lottie`) as a texture, outside any HtmlView: a Sprite2D, a TextureRect, a
// Sprite3D or a material's albedo shows it like any other Texture2D. It draws through the LottiePlayer a <lottie> element
// uses (view/lottie_player.*), so a file looks the same in both. While it plays it follows the main loop's frames; advance()
// moves it by hand (a paused game, a test). The texture keeps one RID whatever the file, the size or the frame, so a material
// that took it keeps working. Without the `lottie` build option it holds nothing (is_supported() is false).
class LottieTexture : public Texture2D {
	GDCLASS(LottieTexture, Texture2D);

	mutable HtmlUI::LottiePlayer player;
	HtmlUI::DotLottie::Info info;
	String file;
	String theme;
	String applied_slots; // the slot values the player was last given
	Vector2i render_size;
	bool autoplay = true;
	bool use_manifest_playback = true;
	bool loop = true;
	float speed = 1.0f;
	bool playing_wanted = false; // play() was asked for: the loop is connected
	bool connected = false;
	uint64_t last_ticks = 0;

	void _connect_loop();
	void _disconnect_loop();
	void _frame();
	Vector2i _pixel_size() const;
	void _apply_theme();
	void _start_after_load();
	HtmlUI::DotLottieStateMachine *machine = nullptr;
	String state_machine_id; // the `state_machine` property
	void _install_machine(const String &p_json, const String &p_label);
	void _emit_machine_events();
	void _draw_now();
	Error _load_bytes(const Vector<uint8_t> &p_bytes, const String &p_label);

protected:
	static void _bind_methods();
#ifndef DISABLE_DEPRECATED
	bool _get(const StringName &p_name, Variant &r_ret) const;
	bool _set(const StringName &p_name, const Variant &p_value);
#endif

public:
	LottieTexture();
	~LottieTexture();

	static bool is_supported();

	// The file to play: `.json` or `.lottie`. "" unloads. A file that cannot be read leaves the texture empty and prints why.
	void set_file(const String &p_path);
	String get_file() const { return file; }
	// A Lottie JSON text read from memory (a dotLottie zip needs a file: use set_file).
	Error load_from_buffer(const PackedByteArray &p_json);

	// The size the animation is drawn at, in pixels; (0, 0) is the composition's own size.
	void set_render_size(const Vector2i &p_size);
	Vector2i get_render_size() const { return render_size; }

	void set_autoplay(bool p_autoplay) { autoplay = p_autoplay; }
	bool get_autoplay() const { return autoplay; }
	void set_loop(bool p_loop);
	bool get_loop() const { return loop; }
	void set_speed(float p_speed);
	float get_speed() const { return speed; }
	void set_use_manifest_playback(bool p_enabled) { use_manifest_playback = p_enabled; }
	bool get_use_manifest_playback() const { return use_manifest_playback; }
	void set_theme(const String &p_id);
	String get_theme() const { return theme; }
	PackedStringArray get_theme_ids() const;

	void play();
	void pause();
	void stop();
	void set_playing(bool p_playing);
	bool is_playing() const { return player.is_playing(); }
	// Moves the clock by p_delta seconds (the speed applies) and draws the frame it lands on; emits looped and finished.
	void advance(double p_delta);
	void seek_frame(float p_frame);
	void seek_progress(float p_progress);
	float get_frame() const { return player.get_frame(); }
	float get_progress() const { return player.get_progress(); }
	float get_frame_count() const { return player.get_frame_count(); }
	float get_frame_rate() const { return player.get_frame_rate(); }
	double get_duration() const { return player.get_duration(); }
	// Script times are milliseconds.
	void advance_msec(double p_msec) { advance(p_msec / 1000.0); }
	double get_duration_msec() const { return player.get_duration() * 1000.0; }
	bool set_marker(const String &p_name);
	bool set_segment(float p_begin, float p_end);
	void clear_segment();
	PackedStringArray get_marker_names() const;

	// Texture2D.
	int get_width() const override;
	int get_height() const override;
	RID get_rid() const override;
	bool has_alpha() const override { return true; }
	Ref<Image> get_image() const override;

	// A dotLottie state machine (view/dotlottie_state_machine.h): the file's `s/<id>.json` by id, or JSON text. While one runs it
	// takes the clock (the autoplay, loop and speed of the texture do not apply), reads post_pointer_event() and answers with the
	// state_machine_* signals.
	void set_state_machine(const String &p_id);
	String get_state_machine() const { return state_machine_id; }
	PackedStringArray get_state_machine_ids() const;
	bool load_state_machine(const String &p_id);
	bool load_state_machine_data(const String &p_json);
	bool start_state_machine();
	void stop_state_machine();
	bool is_state_machine_running() const { return machine && machine->is_running(); }
	String get_state_machine_state() const;
	String get_state_machine_status() const;
	Dictionary get_state_machine_inputs() const;
	bool set_state_machine_input(const String &p_name, const Variant &p_value);
	Variant get_state_machine_input(const String &p_name) const;
	bool fire_state_machine_event(const String &p_name);
	void reset_state_machine_input(const String &p_name);
	bool override_state_machine_state(const String &p_state, bool p_tick = false);
	void post_pointer_event(const String &p_kind, const Vector2 &p_position);
	void set_state_machine_open_url_policy(const PackedStringArray &p_whitelist, bool p_require_user_interaction = true);

public:
	// Deprecated names (html_deprecation.h).
	void _deprecated_set_speed(float p_speed) {
		HtmlUI::warn_deprecated("LottieTexture.set_speed()", "playback_rate");
		set_speed(p_speed);
	}
	float _deprecated_get_speed() const {
		HtmlUI::warn_deprecated("LottieTexture.get_speed()", "playback_rate");
		return get_speed();
	}
	void _deprecated_seek_frame(float p_frame) {
		HtmlUI::warn_deprecated("LottieTexture.seek_frame()", "set_frame() or the frame property");
		seek_frame(p_frame);
	}
	void _deprecated_seek_progress(float p_progress) {
		HtmlUI::warn_deprecated("LottieTexture.seek_progress()", "set_progress() or the progress property");
		seek_progress(p_progress);
	}
};
