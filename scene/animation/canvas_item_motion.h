/**************************************************************************/
/*  canvas_item_motion.h                                                  */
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
#include "core/templates/local_vector.h"
#include "core/variant/dictionary.h"
#include "scene/resources/curve.h"

class CanvasItem;
class Node;
class Viewport;
class Window;

// What CanvasItem.translate_to(), CanvasItem.play_effect() and their twins on HtmlElement return: a handle to something on its way,
// to await, finish early or cancel. One runner moves them all, once a frame after every node has processed, so a target that moved
// this frame is met where it is now.
class CanvasItemMotion : public RefCounted {
	GDCLASS(CanvasItemMotion, RefCounted);

public:
	// An effect at one moment, on top of whatever the thing does by itself.
	struct Pose {
		Vector2 offset; // in the parent's pixels
		real_t rotation = 0;
		Vector2 scale = Vector2(1, 1);
		Color modulate = Color(1, 1, 1, 1); // above 1 brightens
	};

	// What is moved. Positions are in the window's own pixels (see get_window_position()).
	class Body {
	public:
		virtual bool is_alive() const = 0;
		virtual bool can_process() const { return true; }
		virtual bool get_start(Vector2 &r_position) const = 0;
		virtual void apply(const Vector2 &p_position, real_t p_scale, real_t p_rotation, real_t p_opacity) = 0;
		virtual void set_shown(bool p_shown) {} // a copy waiting for its turn
		virtual void restore() = 0; // cancelled: as it was before
		virtual void apply_pose(const Pose &p_pose) {}
		virtual uint64_t get_key() const { return 0; } // The same for the same thing: an effect played on it again starts over.
		// True when the body plays the whole effect by itself (a page element, through the page's own animations).
		virtual bool play_poses(const LocalVector<Pose> &p_poses, double p_duration, double p_delay, int p_repeat) { return false; }
		virtual ~Body() {}
	};

	// What the "easing" options take: a CSS easing, a Tween's ("ease-out-back"), a Curve or a Callable.
	struct Easing {
		StringName name;
		Vector4 bezier = Vector4(0.42, 0, 0.58, 1); // ease-in-out
		Ref<Curve> curve;
		Callable callable;

		bool parse(const Variant &p_value);
		real_t sample(real_t p_t) const;
	};
	// 0.5 or "500ms" or "0.5s", to seconds: what `bind:roll` takes.
	static bool parse_time(const Variant &p_value, double &r_seconds);
	// A time the engine's effect calls take: 500 (milliseconds) or "500ms" or "0.5s", to seconds. p_call and p_name name the call and
	// the value in the warning for a number that looks like seconds.
	static bool read_time(const Variant &p_value, const char *p_call, const char *p_name, double &r_seconds);
	// The same for the option p_key of an options Dictionary (translate_to(), play_effect(), burst(), FloatingText.pop(),
	// transition_to_scene()). A missing key leaves r_seconds as it is.
	static bool read_time_option(const Dictionary &p_options, const char *p_key, const char *p_call, double &r_seconds);

	// How another module's objects (a page's elements) take part.
	struct Adapter {
		// The middle of p_object in the window's pixels; false when it is not there. r_window is the window it is in.
		bool (*locate)(Object *p_object, Vector2 &r_position, Window **r_window) = nullptr;
		// The same for where all of it is.
		bool (*locate_rect)(Object *p_object, Rect2 &r_rect) = nullptr;
		// Called after a frame's motions moved something.
		void (*flush)() = nullptr;
	};
	static void set_adapter(const Adapter &p_adapter) { adapter = p_adapter; }

private:
	static Adapter adapter;
	static LocalVector<Ref<CanvasItemMotion>> active;
	static HashMap<StringName, Callable> effects;

	struct Item {
		Body *body = nullptr;
		Vector2 start;
		Vector2 bulge; // how far this copy's path strays, at its middle
		real_t side = 1;
		double delay = 0;
		bool started = false;
		bool done = false;
	};
	LocalVector<Item> items;

	// The target.
	ObjectID target_id;
	Ref<RefCounted> target_kept; // A handle, as of an element of a page, that nobody else may hold.
	bool target_is_object = false;
	Vector2 target_canvas_position; // a plain position, in the owner's canvas
	ObjectID owner_id; // the CanvasItem whose canvas and window are meant
	Vector2 last_target;
	bool from_set = false;

	// Options.
	double duration = 0.5;
	double delay = 0;
	double stagger = 0;
	real_t arc = 0;
	real_t end_scale = 1;
	real_t end_rotation = 0;
	real_t end_opacity = 1;
	Easing easing;
	Callable on_land;

	// An effect.
	StringName effect;
	real_t strength = 1;
	Vector2 direction;
	int repeat = 1;
	bool self_playing = false;

	double elapsed = 0;
	bool is_effect = false;
	bool running = false;
	bool paused = false;
	bool instant = false;

	bool _find_target();
	void _land(int p_index);
	void _end(bool p_completed);
	void _advance(double p_delta);
	Pose _pose_at(real_t p_t) const;

protected:
	static void _bind_methods();

public:
	static const int MAX_COPIES = 256;

	// Where an object or a position is, in the pixels of the window that shows p_owner.
	static bool get_window_position(const Variant &p_target, CanvasItem *p_owner, Vector2 &r_position);
	// What a node or an element covers, in the window. A point in the world (a Node3D, an empty Node2D) is a small square.
	static bool get_window_rect(Object *p_object, Rect2 &r_rect);
	static bool reduced_motion();

	// p_bodies: one, or one for each copy. They belong to the motion from here on.
	static Ref<CanvasItemMotion> move(CanvasItem *p_owner, const LocalVector<Body *> &p_bodies, const Variant &p_target, const Dictionary &p_options, bool p_reduced);
	static Ref<CanvasItemMotion> play(CanvasItem *p_owner, Body *p_body, const StringName &p_effect, const Dictionary &p_options, bool p_reduced);
	static int get_copy_count(const Dictionary &p_options); // 0: no copy, the thing itself moves

	static void register_effect(const StringName &p_name, const Callable &p_callable);
	static void unregister_effect(const StringName &p_name);
	static PackedStringArray get_effect_names();

	static void process_all(double p_delta);
	static void finalize();

	bool is_running() const { return running; }
	double get_progress() const;
	void pause();
	void resume();
	bool is_paused() const { return paused; }
	void finish();
	void cancel();

	~CanvasItemMotion();
};

// A picture of something, above everything else in the window: what moves with `clone`.
class CanvasLayer;

class CanvasItemPicture : public CanvasItemMotion::Body {
	ObjectID layer_id;
	ObjectID holder_id;
	Transform2D shape; // how the original lies in the window, without its place
	Vector2 middle; // of the picture, in its own pixels
	Vector2 start;

public:
	static CanvasLayer *get_layer(Viewport *p_window); // where pictures fly: above the game and its UI

	virtual bool is_alive() const override;
	virtual bool can_process() const override;
	virtual bool get_start(Vector2 &r_position) const override;
	virtual void apply(const Vector2 &p_position, real_t p_scale, real_t p_rotation, real_t p_opacity) override;
	virtual void set_shown(bool p_shown) override;
	virtual void restore() override {}

	CanvasItem *get_holder() const;

	// p_item is taken over; p_to_window places it as the original is.
	CanvasItemPicture(Viewport *p_window, CanvasItem *p_item, const Transform2D &p_to_window, const Vector2 &p_size = Vector2());
	virtual ~CanvasItemPicture();
};
