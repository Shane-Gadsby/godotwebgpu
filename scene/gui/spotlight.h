/**************************************************************************/
/*  spotlight.h                                                           */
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

#include "core/object/ref_counted.h"
#include "scene/gui/control.h"

class Button;
class Label;
class PanelContainer;
class SpotlightOverlay;

// First-time help: the screen goes dark but for one thing, with words beside it, one step after another.
class Spotlight : public RefCounted {
	GDCLASS(Spotlight, RefCounted);

	friend class SpotlightOverlay;

	struct Step {
		ObjectID target;
		Ref<RefCounted> target_kept;
		ObjectID drag_to;
		Ref<RefCounted> drag_to_kept;
		String text;
		Variant until; // a Signal, a Callable that returns true, or nothing: the player goes on
		bool blocks = false; // the target takes no clicks either
		bool circle = false;
		real_t margin = 8;
	};

	static LocalVector<Ref<Spotlight>> running;

	Vector<Step> steps;
	int current = -1;
	bool running_now = false;
	bool can_skip = true;
	bool signalled = false;
	StringName seen_key;
	ObjectID overlay_id;
	Signal waiting_for;

	void _show_step(int p_step);
	void _end(bool p_completed);
	void _step(double p_delta);
	void _disconnect();
	Variant _signalled(const Variant **p_args, int p_count, Callable::CallError &r_error);

protected:
	static void _bind_methods();

public:
	static Ref<Spotlight> start(const Array &p_steps, const Dictionary &p_options = Dictionary());
	static bool was_seen(const StringName &p_id);
	static void forget(const StringName &p_id);
	static void process_all(double p_delta);
	static void finalize();

	void next();
	void skip();
	int get_step() const { return current; }
	int get_step_count() const { return steps.size(); }
	bool is_running() const { return running_now; }
	SpotlightOverlay *get_overlay() const;
};

// Draws the dark and the bubble, and takes the clicks beside the target.
class SpotlightOverlay : public Control {
	GDCLASS(SpotlightOverlay, Control);

	friend class Spotlight;

	ObjectID spotlight;
	Rect2 hole; // what is drawn: it glides from step to step
	Rect2 follows; // `wanted` of the last frame
	bool step_changed = true;
	Rect2 wanted;
	Rect2 drag_hole;
	bool has_target = false;
	bool has_drag = false;
	bool placed = false;
	bool passes = true;
	bool circle = false;
	real_t shown = 0;
	double time = 0;
	Color dim = Color(0, 0, 0, 0.65);

	PanelContainer *bubble = nullptr;
	Label *label = nullptr;
	Button *next_button = nullptr;
	Button *skip_button = nullptr;

	void _place_bubble();
	void _step(double p_delta, bool p_reduced);

protected:
	void _notification(int p_what);
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override;

public:
	virtual bool has_point(const Point2 &p_point) const override;

	Rect2 get_hole() const { return wanted; }
	Rect2 get_drawn_hole() const { return hole; }
	Control *get_bubble() const;
	Button *get_next_button() const { return next_button; }
	Button *get_skip_button() const { return skip_button; }

	SpotlightOverlay();
};
