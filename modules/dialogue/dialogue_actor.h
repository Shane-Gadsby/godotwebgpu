/**************************************************************************/
/*  dialogue_actor.h                                                      */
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

#include "dialogue_resource.h"
#include "dialogue_voice_bank.h"

#include "core/variant/typed_array.h"
#include "scene/main/node.h"

class DialogueActor : public Node {
	GDCLASS(DialogueActor, Node);

public:
	enum BubbleMode {
		BUBBLE_NONE,
		BUBBLE_FLOATING_TEXT,
		BUBBLE_HTML,
	};

private:
	String speaker_id;
	String display_name;
	String mood;
	Array barks;
	BubbleMode bubble_mode = BUBBLE_FLOATING_TEXT;
	NodePath bubble_anchor;
	NodePath voice_anchor;
	NodePath face_node;
	Ref<DialogueVoiceBank> voice_bank;
	String voice_locale;
	StringName voice_bus = "Master";
	bool voice_enabled = true;
	bool voice_auto_play = true;
	Vector3 bubble_offset = Vector3(0, 2, 0);
	Vector2 bubble_offset_2d = Vector2(0, -48);
	int bubble_time = 0; // Milliseconds; 0 works it out from the line.
	StringName bubble_style;
	String bubble_page;
	Vector2 bubble_size = Vector2(1.8, 0.6);
	Vector2i bubble_resolution = Vector2i(720, 240);
	bool bubble_billboard = true;
	bool face_listener = false;
	double face_speed = 540.0;
	double bark_cooldown = 0.0;

	// What it is doing
	bool barking = false;
	Dictionary current;
	double remaining = 0.0;
	int current_priority = 0;
	bool current_hold = false;
	double quiet_remaining = 0.0;
	int last_priority = 0;
	Variant face_target;
	bool facing_active = false;
	ObjectID bubble_view;
	ObjectID voice_player;
	String mouth_shape = "X";
	float mouth_open = 0.0f;
	String voice_line_id;
	Ref<AudioStream> voice_stream;

	Node *_get_anchor(const NodePath &p_path) const;
	void _show_bubble();
	void _hide_bubble();
	void _update_bubble();
	void _update_facing(double p_delta);
	void _start_bark_voice();
	Node *_get_voice_player(bool p_create);
	void _on_voice_player_finished();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	// Starting and ending (DialogueBarks calls these)
	String can_bark(int p_priority, bool p_interrupt) const;
	void begin_bark(const Dictionary &p_line, int p_priority, bool p_hold, const Variant &p_listener);
	void end_bark(bool p_interrupted);
	void tick(double p_delta);
	double _bark_seconds(const Dictionary &p_line) const;
	int get_bark_duration(const Dictionary &p_line) const; // Milliseconds.
	String get_actor_key() const;

	Dictionary bark(const String &p_concept, const Variant &p_context = Variant());
	void stop_bark();
	bool is_barking() const { return barking; }
	Dictionary get_current_bark() const { return current; }
	Vector3 get_bubble_position() const;
	Vector3 get_voice_position() const;
	void face_toward(const Variant &p_target);
	// The node that turns and that a camera frames: `face_node`, or the actor's parent.
	Node *get_actor_node() const;

	// Voice-over (task 759's bank, played from the voice anchor). A bark whose line has a recording plays it by itself; a conversation's
	// line does too, when the runner's `voice_from_actors` is on and this is the actor of the line's speaker.
	bool play_voice(const String &p_line_id, const Ref<AudioStream> &p_stream, const StringName &p_bus = StringName());
	void stop_voice();
	bool is_voice_playing() const;
	String get_voice_line_id() const { return voice_line_id; }
	Ref<AudioStream> get_voice_stream() const { return voice_stream; }
	Ref<DialogueVoiceBank> get_effective_voice_bank() const;
	bool is_quiet() const { return quiet_remaining > 0.0; }

	void set_speaker_id(const String &p_id) { speaker_id = p_id; }
	String get_speaker_id() const { return speaker_id; }
	void set_display_name(const String &p_name);
	String get_display_name() const { return display_name; }
	void set_mood(const String &p_mood) { mood = p_mood; }
	String get_mood() const { return mood; }
	void set_barks(const Array &p_barks);
	Array get_barks() const { return barks; }
	void set_bubble_mode(BubbleMode p_mode) { bubble_mode = p_mode; }
	BubbleMode get_bubble_mode() const { return bubble_mode; }
	void set_bubble_anchor(const NodePath &p_path) { bubble_anchor = p_path; }
	NodePath get_bubble_anchor() const { return bubble_anchor; }
	void set_voice_anchor(const NodePath &p_path) { voice_anchor = p_path; }
	NodePath get_voice_anchor() const { return voice_anchor; }
	void set_voice_bank(const Ref<DialogueVoiceBank> &p_bank) { voice_bank = p_bank; }
	Ref<DialogueVoiceBank> get_voice_bank() const { return voice_bank; }
	void set_voice_locale(const String &p_locale) { voice_locale = p_locale; }
	String get_voice_locale() const { return voice_locale; }
	void set_voice_bus(const StringName &p_bus) { voice_bus = p_bus; }
	StringName get_voice_bus() const { return voice_bus; }
	void set_voice_enabled(bool p_on) { voice_enabled = p_on; }
	bool is_voice_enabled() const { return voice_enabled; }
	void set_voice_auto_play(bool p_on) { voice_auto_play = p_on; }
	bool is_voice_auto_play() const { return voice_auto_play; }
	void set_face_node(const NodePath &p_path) { face_node = p_path; }
	NodePath get_face_node() const { return face_node; }
	void set_bubble_offset(const Vector3 &p_offset) { bubble_offset = p_offset; }
	Vector3 get_bubble_offset() const { return bubble_offset; }
	void set_bubble_offset_2d(const Vector2 &p_offset) { bubble_offset_2d = p_offset; }
	Vector2 get_bubble_offset_2d() const { return bubble_offset_2d; }
	void set_bubble_time(int p_msec) { bubble_time = MAX(p_msec, 0); }
	int get_bubble_time() const { return bubble_time; }
	void set_bubble_style(const StringName &p_style) { bubble_style = p_style; }
	StringName get_bubble_style() const { return bubble_style; }
	void set_bubble_page(const String &p_page) { bubble_page = p_page; }
	String get_bubble_page() const { return bubble_page; }
	void set_bubble_size(const Vector2 &p_size) { bubble_size = p_size; }
	Vector2 get_bubble_size() const { return bubble_size; }
	void set_bubble_resolution(const Vector2i &p_resolution) { bubble_resolution = p_resolution; }
	Vector2i get_bubble_resolution() const { return bubble_resolution; }
	void set_bubble_billboard(bool p_on) { bubble_billboard = p_on; }
	bool get_bubble_billboard() const { return bubble_billboard; }
	void set_face_listener(bool p_on) { face_listener = p_on; }
	bool get_face_listener() const { return face_listener; }
	void set_face_speed(double p_degrees) { face_speed = MAX(p_degrees, 0.0); }
	double get_face_speed() const { return face_speed; }
	void set_bark_cooldown(double p_seconds) { bark_cooldown = MAX(p_seconds, 0.0); }
	double get_bark_cooldown() const { return bark_cooldown; }

	// The mouth (a DialogueLipSync sets it): a bubble's page can bind `mouth_class`, a portrait's CSS class.
	void set_mouth_state(const String &p_shape, float p_open);
	String get_mouth_shape() const { return mouth_shape; }
	float get_mouth_open() const { return mouth_open; }
	String get_mouth_class() const { return "mouth-" + mouth_shape.to_lower(); }

	// The model of a page in a bubble (read-only)
	String get_bubble_text() const { return current.get("text", ""); }
	String get_bubble_html() const { return current.get("html", ""); }
	String get_bubble_plain() const { return current.get("plain", ""); }
	String get_bubble_mood() const { return current.get("mood", ""); }
	String get_bubble_color() const { return current.get("color", ""); }
	String get_speaker_name() const;

	DialogueActor() {}
};

VARIANT_ENUM_CAST(DialogueActor::BubbleMode);
