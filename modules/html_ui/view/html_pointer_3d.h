/**************************************************************************/
/*  html_pointer_3d.h                                                     */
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

#include "html_view_3d.h"

#include "scene/3d/node_3d.h"

class XRController3D;

// A laser pointer for HtmlView3D panels: put it under an XRController3D (or any Node3D) and its -Z axis is the ray. Every frame it
// finds the nearest panel the ray hits and moves that panel's pointer, presses and releases the primary button with the
// controller's trigger, scrolls with its thumbstick, and shows a thin beam and a dot where it lands. The same node serves a gaze
// pointer, a hand-tracking pinch (set_pressed from the pinch) or a mouse-driven laser, since it only needs a transform and a
// pressed state. Several pointers can aim at one panel: the one that moved last drives hover, and one holding a button keeps it.
class HtmlPointer3D : public Node3D {
	GDCLASS(HtmlPointer3D, Node3D);

private:
	int pointer_id = 1;
	bool enabled = true;
	float max_distance = 10.0f;
	StringName button_action = "trigger_click";
	StringName scroll_action = "primary";
	float scroll_speed = 6.0f; // notches per second at full deflection
	float scroll_deadzone = 0.25f;
	bool show_ray = true;
	Color ray_color = Color(0.35f, 0.75f, 1.0f, 0.85f);
	float ray_width = 0.004f;
	NodePath controller_path;

	bool manual_pressed = false;
	Vector2 manual_scroll;
	bool last_pressed = false;
	ObjectID target_id;
	float hit_distance = 0.0f;
	Vector3 hit_point;
	bool has_hit = false;
	MeshInstance3D *ray_node = nullptr;
	MeshInstance3D *dot_node = nullptr;
	float shown_length = -1.0f; // what the beam and the dot were last set to, so a pointer that has not moved writes nothing
	Vector3 shown_dot;

	XRController3D *_get_controller() const;
	void _tick(double p_delta);
	void _update_visual();
	void _build_visual();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	void set_pointer_id(int p_id);
	int get_pointer_id() const { return pointer_id; }
	void set_enabled(bool p_enabled);
	bool is_enabled() const { return enabled; }
	void set_max_distance(float p_distance) { max_distance = MAX(0.01f, p_distance); }
	float get_max_distance() const { return max_distance; }
	void set_button_action(const StringName &p_name) { button_action = p_name; }
	StringName get_button_action() const { return button_action; }
	void set_scroll_action(const StringName &p_name) { scroll_action = p_name; }
	StringName get_scroll_action() const { return scroll_action; }
	void set_scroll_speed(float p_speed) { scroll_speed = MAX(0.0f, p_speed); }
	float get_scroll_speed() const { return scroll_speed; }
	void set_scroll_deadzone(float p_deadzone) { scroll_deadzone = CLAMP(p_deadzone, 0.0f, 0.95f); }
	float get_scroll_deadzone() const { return scroll_deadzone; }
	void set_show_ray(bool p_show);
	bool get_show_ray() const { return show_ray; }
	void set_ray_color(const Color &p_color);
	Color get_ray_color() const { return ray_color; }
	void set_ray_width(float p_width);
	float get_ray_width() const { return ray_width; }
	void set_controller_path(const NodePath &p_path) { controller_path = p_path; }
	NodePath get_controller_path() const { return controller_path; }

	// Drive the pointer without a controller: the trigger and the thumbstick (x right, y up) as the player holds them.
	void set_pressed(bool p_pressed) { manual_pressed = p_pressed; }
	bool is_pressed() const { return last_pressed; }
	void set_scroll_input(const Vector2 &p_stick) { manual_scroll = p_stick; }

	HtmlView3D *get_target() const;
	bool has_target_hit() const { return has_hit; }
	float get_hit_distance() const { return hit_distance; }
	Vector3 get_hit_point() const { return hit_point; }
	// One step of the pointer on a clock the caller owns (tests; the node runs it from its own process otherwise).
	void tick_for_test(double p_delta) { _tick(p_delta); }

	HtmlPointer3D();
};
