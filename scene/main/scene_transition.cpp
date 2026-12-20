/**************************************************************************/
/*  scene_transition.cpp                                                  */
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

#include "scene_transition.h"

#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/progress_bar.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/material.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/shader.h"
#include "scene/scene_string_names.h"
#include "servers/rendering/rendering_server.h"

Ref<SceneTransition> SceneTransition::current;

static constexpr int COVER_LAYER = 1100; // above pictures that fly (CanvasItemMotion)

// The built-in effects are drawn as triangles with the canvas's own shader: one of their own would have to be compiled when the first
// transition starts, a visible hitch in a browser (94 ms in Chrome).
void SceneTransition::build_cover(Effect p_effect, real_t p_progress, bool p_opening, const Vector2 &p_size, const Vector2 &p_center, const Vector2 &p_direction, const Color &p_color, Cover &r_cover) {
	r_cover.points.clear();
	r_cover.colors.clear();
	r_cover.indices.clear();
	if (p_progress <= 0) {
		return;
	}
	const Color clear = Color(p_color, 0);
	// A row of points, joined to the row before.
	auto add_row = [&](const Vector<Vector2> &p_row, const Color &p_row_color) {
		const int across = p_row.size();
		const int first = r_cover.points.size();
		for (const Vector2 &point : p_row) {
			r_cover.points.push_back(point);
			r_cover.colors.push_back(p_row_color);
		}
		for (int i = 0; first > 0 && i < across - 1; i++) {
			for (const int index : { first - across + i, first - across + i + 1, first + i, first + i, first - across + i + 1, first + i + 1 }) {
				r_cover.indices.push_back(index);
			}
		}
	};
	if (p_progress >= 1 || p_effect == EFFECT_FADE) {
		const Color color = Color(p_color, p_color.a * MIN(p_progress, 1));
		add_row({ Vector2(), Vector2(p_size.x, 0) }, color);
		add_row({ Vector2(0, p_size.y), p_size }, color);
	} else if (p_effect == EFFECT_WIPE) {
		constexpr real_t SOFT = 2;
		const real_t span = p_direction.abs().dot(p_size);
		const Vector2 start = p_size * 0.5 - p_direction * span * 0.5;
		const Vector2 side = p_direction.orthogonal() * p_size.length();
		auto row = [&](real_t p_along, const Color &p_row_color) {
			const Vector2 at = start + p_direction * p_along;
			add_row({ at - side, at + side }, p_row_color);
		};
		// The edge goes on in the same direction when it uncovers.
		const real_t edge = (p_opening ? 1 - p_progress : p_progress) * (span + 2 * SOFT) - SOFT;
		if (!p_opening) {
			row(-2 * SOFT, p_color);
		}
		row(edge - SOFT, p_opening ? clear : p_color);
		row(edge + SOFT, p_opening ? p_color : clear);
		if (p_opening) {
			row(span + 2 * SOFT, p_color);
		}
	} else {
		constexpr int SIDES = 128;
		const real_t reach = Vector2(MAX(p_center.x, p_size.x - p_center.x), MAX(p_center.y, p_size.y - p_center.y)).length() + 2;
		const real_t radius = (1 - p_progress) * reach;
		auto ring = [&](real_t p_radius, const Color &p_row_color) {
			Vector<Vector2> row;
			for (int i = 0; i <= SIDES; i++) {
				row.push_back(p_center + Vector2::from_angle(Math::TAU * i / SIDES) * p_radius);
			}
			add_row(row, p_row_color);
		};
		ring(MAX(radius - 1.5, 0), clear);
		ring(radius, p_color);
		ring(reach * 1.01 + 4, p_color); // its flat sides stay outside the window too
	}
}

void SceneTransition::_draw_cover() {
	Control *control = ObjectDB::get_instance<Control>(cover_id);
	ERR_FAIL_NULL(control);
	build_cover(effect, covered_amount, phase == PHASE_UNCOVERING, control->get_size(), center, direction, color, cover);
	if (!cover.indices.is_empty()) {
		RenderingServer::get_singleton()->canvas_item_add_triangle_array(control->get_canvas_item(), cover.indices, cover.points, cover.colors);
	}
}

Ref<SceneTransition> SceneTransition::start(SceneTree *p_tree, const Variant &p_scene, const Dictionary &p_options) {
	static const Vector<String> known = { "effect", "duration", "uncover_duration", "easing", "color", "direction", "center", "shader", "show_progress", "unpause" };
	for (const KeyValue<Variant, Variant> &kv : p_options) {
		if (!known.has(String(kv.key))) {
			WARN_PRINT(vformat("transition_to_scene(): there is no option \"%s\". The options are: %s.", kv.key, String(", ").join(known)));
		}
	}
	ERR_FAIL_COND_V_MSG(current.is_valid(), Ref<SceneTransition>(), "transition_to_scene(): another transition is still running.");
	Ref<SceneTransition> transition;
	transition.instantiate();
	SceneTransition &t = **transition;
	t.tree = p_tree;
	if (p_scene.is_string()) {
		t.path = p_scene;
		ERR_FAIL_COND_V_MSG(!ResourceLoader::exists(t.path, "PackedScene"), Ref<SceneTransition>(), vformat("transition_to_scene(): there is no scene \"%s\".", t.path));
	} else {
		t.scene = p_scene;
		ERR_FAIL_COND_V_MSG(t.scene.is_null(), Ref<SceneTransition>(), "transition_to_scene() needs the path of a scene or a PackedScene.");
	}
	if (p_options.has("duration")) {
		ERR_FAIL_COND_V_MSG(!CanvasItemMotion::parse_time(p_options["duration"], t.cover_time), Ref<SceneTransition>(), "transition_to_scene(): the duration takes seconds (0.3) or a string (\"300ms\").");
	}
	t.uncover_time = t.cover_time;
	if (p_options.has("uncover_duration")) {
		ERR_FAIL_COND_V_MSG(!CanvasItemMotion::parse_time(p_options["uncover_duration"], t.uncover_time), Ref<SceneTransition>(), "transition_to_scene(): the uncover_duration takes seconds (0.3) or a string (\"300ms\").");
	}
	ERR_FAIL_COND_V_MSG(p_options.has("easing") && !t.easing.parse(p_options["easing"]), Ref<SceneTransition>(), vformat("transition_to_scene(): \"%s\" is not an easing.", p_options["easing"]));
	t.unpause = p_options.get("unpause", false);
	t.show_progress = p_options.get("show_progress", false);

	Window *root = p_tree->get_root();
	const Vector2 size = root->get_visible_rect().size;
	const Variant shader = p_options.get("shader", Variant());
	const Ref<Shader> own_shader = shader;
	const Ref<ShaderMaterial> own_material = shader;
	if (own_material.is_valid()) {
		t.material = own_material->duplicate();
	} else if (own_shader.is_valid()) {
		t.material.instantiate();
		t.material->set_shader(own_shader);
	} else {
		ERR_FAIL_COND_V_MSG(shader.get_type() != Variant::NIL, Ref<SceneTransition>(), "transition_to_scene(): \"shader\" must be a Shader or a ShaderMaterial.");
		const String name = p_options.get("effect", "fade");
		static const char *names[] = { "fade", "wipe", "circle" };
		int kind = -1;
		for (int i = 0; i < 3; i++) {
			kind = name == names[i] ? i : kind;
		}
		ERR_FAIL_COND_V_MSG(kind < 0, Ref<SceneTransition>(), vformat("transition_to_scene(): there is no effect \"%s\". Use \"fade\", \"wipe\" or \"circle\", or a shader of your own.", name));
		t.effect = CanvasItemMotion::reduced_motion() ? EFFECT_FADE : Effect(kind);
	}
	t.color = p_options.get("color", Color(0, 0, 0));
	const Vector2 direction = p_options.get("direction", Vector2(1, 0));
	t.direction = direction == Vector2() ? Vector2(1, 0) : direction.normalized();
	t.center = size * 0.5;
	if (p_options.has("center")) {
		const Variant at = p_options["center"];
		if (at.get_type() == Variant::OBJECT) {
			CanvasItemMotion::get_window_position(at, nullptr, t.center);
		} else {
			t.center = at;
		}
	}
	if (t.material.is_valid()) {
		t.material->set_shader_parameter("size", size);
		t.material->set_shader_parameter("cover_color", t.color);
		t.material->set_shader_parameter("direction", t.direction);
		t.material->set_shader_parameter("center", t.center);
	}

	CanvasLayer *layer = memnew(CanvasLayer);
	layer->set_layer(COVER_LAYER);
	layer->set_name("SceneTransition");
	layer->set_process_mode(Node::PROCESS_MODE_ALWAYS);
	Control *cover = t.material.is_valid() ? memnew(ColorRect) : memnew(Control);
	cover->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	cover->set_mouse_filter(Control::MOUSE_FILTER_STOP);
	if (t.material.is_valid()) {
		cover->set_material(t.material);
	} else {
		cover->connect(SceneStringName(draw), callable_mp(&t, &SceneTransition::_draw_cover));
	}
	layer->add_child(cover);
	t.layer_id = layer->get_instance_id();
	t.cover_id = cover->get_instance_id();
	callable_mp((Node *)root, &Node::add_child).call_deferred(layer, false, Node::INTERNAL_MODE_BACK);
	t._set_covered(0);

	// What was pressed for this does not reach the old scene twice, nor the new one before it is seen.
	t.input_was_disabled = root->is_input_disabled();
	root->set_disable_input(true);

	if (!t.path.is_empty()) {
		t.loading = ResourceLoader::load_threaded_request(t.path, "PackedScene") == OK;
		t.failed = !t.loading;
	} else {
		t.load_progress = 1;
	}
	current = transition;
	return transition;
}

void SceneTransition::_set_covered(real_t p_amount) {
	covered_amount = p_amount;
	if (material.is_null()) {
		if (Control *control = ObjectDB::get_instance<Control>(cover_id)) {
			control->queue_redraw();
		}
		return;
	}
	material->set_shader_parameter("progress", p_amount);
	material->set_shader_parameter("opening", phase == PHASE_UNCOVERING);
	if (const Control *control = ObjectDB::get_instance<Control>(cover_id)) {
		if (control->is_inside_tree()) {
			material->set_shader_parameter("size", control->get_size()); // The window may change its size meanwhile.
		}
	}
}

// True when there is nothing left to wait for.
bool SceneTransition::_poll_load() {
	if (!loading) {
		return true;
	}
	float progress = 0;
	const ResourceLoader::ThreadLoadStatus status = ResourceLoader::load_threaded_get_status(path, &progress);
	if (progress != load_progress && status == ResourceLoader::THREAD_LOAD_IN_PROGRESS) {
		load_progress = progress;
		emit_signal(SNAME("load_progress_changed"), load_progress);
	}
	if (status == ResourceLoader::THREAD_LOAD_IN_PROGRESS) {
		return false;
	}
	loading = false;
	scene = ResourceLoader::load_threaded_get(path);
	failed = scene.is_null();
	load_progress = 1;
	emit_signal(SNAME("load_progress_changed"), load_progress);
	return true;
}

void SceneTransition::_advance(double p_delta) {
	const Ref<SceneTransition> keep(this);
	const bool loaded = _poll_load();
	elapsed += p_delta;
	switch (phase) {
		case PHASE_COVERING: {
			if (elapsed < cover_time) {
				_set_covered(easing.sample(elapsed / cover_time));
				break;
			}
			phase = PHASE_LOADING;
			_set_covered(1);
			emit_signal(SNAME("covered"));
		} break;
		case PHASE_LOADING: {
			covered_for += p_delta;
			if (!loaded) {
				CanvasLayer *layer = ObjectDB::get_instance<CanvasLayer>(layer_id);
				ProgressBar *bar = ObjectDB::get_instance<ProgressBar>(bar_id);
				if (show_progress && !bar && layer && covered_for > 0.25) { // A short load does not flash a bar.
					bar = memnew(ProgressBar);
					bar->set_show_percentage(false);
					bar->set_max(1);
					bar->set_step(0);
					layer->add_child(bar);
					bar->set_anchors_preset(Control::PRESET_CENTER);
					bar->set_offsets_preset(Control::PRESET_CENTER);
					bar->set_custom_minimum_size(Size2(240, 8));
					bar->set_position(Vector2(tree->get_root()->get_visible_rect().size) * 0.5 - Vector2(120, 4));
					bar_id = bar->get_instance_id();
				}
				if (bar) {
					bar->set_value(load_progress);
				}
				break;
			}
			if (!changed && !failed) {
				changed = true;
				settle_frames = 3; // The new scene compiles and uploads what it first draws behind the cover.
				if (unpause) {
					tree->set_pause(false);
				}
				failed = tree->change_scene_to_packed(scene) != OK;
				break;
			}
			if (!failed && settle_frames-- > 0) {
				break;
			}
			if (ProgressBar *bar = ObjectDB::get_instance<ProgressBar>(bar_id)) {
				bar->queue_free();
			}
			tree->get_root()->set_disable_input(input_was_disabled);
			if (Control *control = ObjectDB::get_instance<Control>(cover_id)) {
				control->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
			}
			phase = PHASE_UNCOVERING;
			elapsed = 0;
			_set_covered(1);
			emit_signal(SNAME("uncovering"));
		} break;
		case PHASE_UNCOVERING: {
			// The frame the scene first shows in may have been long: it does not eat the transition.
			if (elapsed < uncover_time) {
				_set_covered(1 - easing.sample(elapsed / uncover_time));
				break;
			}
			_end(!failed);
		} break;
		case PHASE_DONE: {
		} break;
	}
}

void SceneTransition::_end(bool p_changed) {
	phase = PHASE_DONE;
	if (CanvasLayer *layer = ObjectDB::get_instance<CanvasLayer>(layer_id)) {
		layer->queue_free();
	}
	current.unref();
	emit_signal(SNAME("finished"), p_changed);
}

void SceneTransition::process_all(double p_real_delta) {
	if (unlikely(current.is_valid())) {
		const Ref<SceneTransition> transition = current;
		transition->_advance(MIN(p_real_delta, 0.05)); // A hitch does not skip the picture.
	}
}

void SceneTransition::finalize() {
	current.unref();
}

void SceneTransition::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_phase"), &SceneTransition::get_phase);
	ClassDB::bind_method(D_METHOD("get_load_progress"), &SceneTransition::get_load_progress);
	ClassDB::bind_method(D_METHOD("is_running"), &SceneTransition::is_running);

	ADD_SIGNAL(MethodInfo("covered"));
	ADD_SIGNAL(MethodInfo("load_progress_changed", PropertyInfo(Variant::FLOAT, "progress")));
	ADD_SIGNAL(MethodInfo("uncovering"));
	ADD_SIGNAL(MethodInfo("finished", PropertyInfo(Variant::BOOL, "changed")));

	BIND_ENUM_CONSTANT(PHASE_COVERING);
	BIND_ENUM_CONSTANT(PHASE_LOADING);
	BIND_ENUM_CONSTANT(PHASE_UNCOVERING);
	BIND_ENUM_CONSTANT(PHASE_DONE);
}
