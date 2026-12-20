/**************************************************************************/
/*  scene_transition.h                                                    */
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
#include "scene/animation/canvas_item_motion.h"

class PackedScene;
class ProgressBar;
class SceneTree;
class ShaderMaterial;

// What SceneTree.transition_to_scene() returns: the screen is covered, the scene changed behind the cover, and uncovered again.
class SceneTransition : public RefCounted {
	GDCLASS(SceneTransition, RefCounted);

public:
	enum Phase {
		PHASE_COVERING,
		PHASE_LOADING,
		PHASE_UNCOVERING,
		PHASE_DONE,
	};

	enum Effect {
		EFFECT_FADE,
		EFFECT_WIPE,
		EFFECT_CIRCLE,
	};

	struct Cover {
		Vector<Point2> points;
		Vector<Color> colors;
		Vector<int> indices;
	};

private:
	static Ref<SceneTransition> current;

	SceneTree *tree = nullptr;
	Phase phase = PHASE_COVERING;
	double elapsed = 0;
	double cover_time = 0.3;
	double uncover_time = 0.3;
	double covered_for = 0;
	int settle_frames = 0;
	CanvasItemMotion::Easing easing;

	String path;
	Ref<PackedScene> scene;
	bool loading = false;
	bool failed = false;
	bool changed = false;
	bool unpause = false;
	bool show_progress = false;
	real_t load_progress = 0;
	bool input_was_disabled = false;

	ObjectID layer_id;
	ObjectID cover_id;
	ObjectID bar_id;
	Ref<ShaderMaterial> material; // only with a shader of the game's own
	Effect effect = EFFECT_FADE;
	real_t covered_amount = 0;
	Color color;
	Vector2 center;
	Vector2 direction;
	Cover cover;

	void _set_covered(real_t p_amount);
	void _draw_cover();
	bool _poll_load();
	void _advance(double p_delta);
	void _end(bool p_changed);

protected:
	static void _bind_methods();

public:
	static Ref<SceneTransition> start(SceneTree *p_tree, const Variant &p_scene, const Dictionary &p_options);
	static void process_all(double p_real_delta);
	static void finalize();
	// The triangles of a built-in effect; nothing when nothing is covered.
	static void build_cover(Effect p_effect, real_t p_progress, bool p_opening, const Vector2 &p_size, const Vector2 &p_center, const Vector2 &p_direction, const Color &p_color, Cover &r_cover);
	static Ref<SceneTransition> get_current() { return current; }

	Phase get_phase() const { return phase; }
	real_t get_load_progress() const { return load_progress; }
	bool is_running() const { return phase != PHASE_DONE; }
};

VARIANT_ENUM_CAST(SceneTransition::Phase);
