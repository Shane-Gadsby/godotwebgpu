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
	Vector3 bubble_offset = Vector3(0, 2, 0);
	Vector2 bubble_offset_2d = Vector2(0, -48);
	double bubble_time = 0.0;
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

	Node *_get_anchor(const NodePath &p_path) const;
	void _show_bubble();
	void _hide_bubble();
	void _update_bubble();
	void _update_facing(double p_delta);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	// Starting and ending (DialogueBarks calls these)
	String can_bark(int p_priority, bool p_interrupt) const;
	void begin_bark(const Dictionary &p_line, int p_priority, bool p_hold, const Variant &p_listener);
	void end_bark(bool p_interrupted);
	void tick(double p_delta);
	double get_bark_duration(const Dictionary &p_line) const;
	String get_actor_key() const;

	Dictionary bark(const String &p_concept, const Variant &p_context = Variant());
	void stop_bark();
	bool is_barking() const { return barking; }
	Dictionary get_current_bark() const { return current; }
	Vector3 get_bubble_position() const;
	Vector3 get_voice_position() const;
	void face_toward(const Variant &p_target);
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
	void set_face_node(const NodePath &p_path) { face_node = p_path; }
	NodePath get_face_node() const { return face_node; }
	void set_bubble_offset(const Vector3 &p_offset) { bubble_offset = p_offset; }
	Vector3 get_bubble_offset() const { return bubble_offset; }
	void set_bubble_offset_2d(const Vector2 &p_offset) { bubble_offset_2d = p_offset; }
	Vector2 get_bubble_offset_2d() const { return bubble_offset_2d; }
	void set_bubble_time(double p_seconds) { bubble_time = MAX(p_seconds, 0.0); }
	double get_bubble_time() const { return bubble_time; }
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
