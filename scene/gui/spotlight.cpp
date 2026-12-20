/**************************************************************************/
/*  spotlight.cpp                                                         */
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

#include "spotlight.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/animation/canvas_item_motion.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/player_settings.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/rendering/rendering_server.h"

LocalVector<Ref<Spotlight>> Spotlight::running;

static constexpr int SPOTLIGHT_LAYER = 1050; // above what flies, under a change of scene
static constexpr real_t BUBBLE_WIDTH = 320;
static constexpr real_t GAP = 18; // from the hole to the bubble, where the arrow is

static StringName _seen_key(const StringName &p_id) {
	return StringName("seen/" + String(p_id));
}

bool Spotlight::was_seen(const StringName &p_id) {
	PlayerSettings *settings = PlayerSettings::get_singleton();
	if (!settings) {
		return false;
	}
	const StringName key = _seen_key(p_id);
	if (!settings->has(key)) {
		settings->add(key, false);
	}
	return settings->get_value(key);
}

void Spotlight::forget(const StringName &p_id) {
	if (was_seen(p_id)) {
		PlayerSettings::get_singleton()->set_value(_seen_key(p_id), false);
	}
}

Ref<Spotlight> Spotlight::start(const Array &p_steps, const Dictionary &p_options) {
	static const Vector<String> known = { "id", "skip", "color", "theme", "next_text", "skip_text" };
	static const Vector<String> known_step = { "target", "text", "until", "block", "shape", "margin", "drag_to" };
	for (const KeyValue<Variant, Variant> &kv : p_options) {
		if (!known.has(String(kv.key))) {
			WARN_PRINT(vformat("Spotlight.start(): there is no option \"%s\". The options are: %s.", kv.key, String(", ").join(known)));
		}
	}
	SceneTree *tree = SceneTree::get_singleton();
	ERR_FAIL_COND_V_MSG(!tree || !tree->get_root(), Ref<Spotlight>(), "Spotlight.start() needs a running scene tree.");
	ERR_FAIL_COND_V_MSG(p_steps.is_empty(), Ref<Spotlight>(), "Spotlight.start() needs at least one step.");
	ERR_FAIL_COND_V_MSG(!running.is_empty(), Ref<Spotlight>(), "Spotlight.start(): another one is still running.");
	Ref<Spotlight> spotlight;
	spotlight.instantiate();
	Spotlight &s = **spotlight;
	for (const Variant &v : p_steps) {
		const Dictionary d = v;
		for (const KeyValue<Variant, Variant> &kv : d) {
			if (!known_step.has(String(kv.key))) {
				WARN_PRINT(vformat("Spotlight.start(): a step has no \"%s\". It can have: %s.", kv.key, String(", ").join(known_step)));
			}
		}
		Step step;
		const Object *target = Variant(d.get("target", Variant())).get_validated_object();
		ERR_FAIL_COND_V_MSG(d.has("target") && !target, Ref<Spotlight>(), vformat("Spotlight.start(): the target of step %d does not exist.", s.steps.size()));
		if (target) {
			step.target = target->get_instance_id();
			step.target_kept = d["target"];
		}
		if (const Object *drag_to = Variant(d.get("drag_to", Variant())).get_validated_object()) {
			step.drag_to = drag_to->get_instance_id();
			step.drag_to_kept = d["drag_to"];
		}
		step.text = d.get("text", String());
		step.until = d.get("until", Variant());
		const Variant::Type type = step.until.get_type();
		ERR_FAIL_COND_V_MSG(type != Variant::NIL && type != Variant::SIGNAL && type != Variant::CALLABLE, Ref<Spotlight>(), "Spotlight.start(): \"until\" must be a Signal, or a Callable that returns true when it is done.");
		// Without a thing to wait for, the player goes on with the button: the target is only shown.
		step.blocks = d.get("block", type == Variant::NIL);
		step.circle = String(d.get("shape", "rect")) == "circle";
		step.margin = d.get("margin", 8.0);
		s.steps.push_back(step);
	}
	const StringName id = p_options.get("id", StringName());
	if (id != StringName()) {
		s.seen_key = id;
		if (was_seen(id)) {
			// So that `await Spotlight.start(...).finished` goes on in the same way the first time and the next.
			running.push_back(spotlight);
			return spotlight;
		}
	}
	s.can_skip = p_options.get("skip", true);

	CanvasLayer *layer = memnew(CanvasLayer);
	layer->set_layer(SPOTLIGHT_LAYER);
	layer->set_name("Spotlight");
	layer->set_process_mode(Node::PROCESS_MODE_ALWAYS);
	SpotlightOverlay *overlay = memnew(SpotlightOverlay);
	overlay->spotlight = spotlight->get_instance_id();
	overlay->dim = p_options.get("color", overlay->dim);
	const Ref<Theme> theme = p_options.get("theme", Variant());
	overlay->set_theme(theme);
	overlay->next_button->set_text(p_options.get("next_text", overlay->next_button->get_text()));
	overlay->skip_button->set_text(p_options.get("skip_text", overlay->skip_button->get_text()));
	layer->add_child(overlay);
	s.overlay_id = overlay->get_instance_id();
	callable_mp((Node *)tree->get_root(), &Node::add_child).call_deferred(layer, false, Node::INTERNAL_MODE_BACK);
	s.running_now = true;
	running.push_back(spotlight);
	s._show_step(0);
	return spotlight;
}

SpotlightOverlay *Spotlight::get_overlay() const {
	return ObjectDB::get_instance<SpotlightOverlay>(overlay_id);
}

// Whatever the signal carries. Gone on with at the next frame: the handler that emitted it finishes first.
Variant Spotlight::_signalled(const Variant **p_args, int p_count, Callable::CallError &r_error) {
	r_error.error = Callable::CallError::CALL_OK;
	signalled = true;
	return Variant();
}

void Spotlight::_disconnect() {
	Object *from = waiting_for.get_object();
	if (from) {
		const Callable callable = Callable(this, SNAME("_signalled"));
		if (from->is_connected(waiting_for.get_name(), callable)) {
			from->disconnect(waiting_for.get_name(), callable);
		}
	}
	waiting_for = Signal();
}

void Spotlight::_show_step(int p_step) {
	_disconnect();
	signalled = false;
	current = p_step;
	const Step &step = steps[p_step];
	if (step.until.get_type() == Variant::SIGNAL) {
		waiting_for = step.until;
		if (Object *from = waiting_for.get_object()) {
			from->connect(waiting_for.get_name(), Callable(this, SNAME("_signalled")), Object::CONNECT_REFERENCE_COUNTED);
		}
	}
	if (SpotlightOverlay *overlay = get_overlay()) {
		overlay->label->set_text(step.text);
		overlay->label->set_visible(!step.text.is_empty());
		const bool by_button = step.until.get_type() == Variant::NIL;
		overlay->next_button->set_visible(by_button);
		overlay->skip_button->set_visible(can_skip && (steps.size() > 1 || !by_button));
		overlay->passes = !step.blocks;
		overlay->circle = step.circle;
		overlay->time = 0;
		overlay->step_changed = true;
		overlay->bubble->reset_size();
		if (overlay->is_inside_tree() && by_button) {
			overlay->next_button->grab_focus();
		}
	}
	emit_signal(SNAME("step_changed"), p_step);
}

void Spotlight::next() {
	if (!running_now) {
		return;
	}
	if (current + 1 < steps.size()) {
		_show_step(current + 1);
	} else {
		_end(true);
	}
}

void Spotlight::skip() {
	if (running_now) {
		_end(false);
	}
}

void Spotlight::_end(bool p_completed) {
	const Ref<Spotlight> keep(this);
	_disconnect();
	running_now = false;
	running.erase(keep);
	if (seen_key != StringName() && PlayerSettings::get_singleton()) {
		was_seen(seen_key); // Declares it.
		PlayerSettings::get_singleton()->set_value(_seen_key(seen_key), true);
	}
	if (SpotlightOverlay *overlay = get_overlay()) {
		overlay->hide();
		overlay->get_parent()->queue_free();
	}
	emit_signal(SNAME("finished"), p_completed);
}

void Spotlight::_step(double p_delta) {
	const Ref<Spotlight> keep(this);
	if (!running_now) {
		// Seen before: nothing was shown.
		running.erase(keep);
		emit_signal(SNAME("finished"), true);
		return;
	}
	SpotlightOverlay *overlay = get_overlay();
	if (!overlay) {
		_end(false);
		return;
	}
	const Step &step = steps[current];
	bool done = signalled;
	if (!done && step.until.get_type() == Variant::CALLABLE) {
		const Callable callable = step.until;
		done = !callable.is_valid() || bool(callable.call());
	}
	if (!done && step.target.is_valid() && !ObjectDB::get_instance(step.target)) {
		done = true; // What it was about is gone.
	}
	if (done) {
		next();
		return;
	}
	Rect2 rect;
	overlay->has_target = step.target.is_valid() && CanvasItemMotion::get_window_rect(ObjectDB::get_instance(step.target), rect);
	if (overlay->has_target) {
		overlay->wanted = rect.grow(step.margin);
		if (step.circle) {
			const Vector2 middle = overlay->wanted.get_center();
			const real_t radius = overlay->wanted.size.length() * 0.5;
			overlay->wanted = Rect2(middle - Vector2(radius, radius), Vector2(radius, radius) * 2);
		}
	}
	overlay->has_drag = step.drag_to.is_valid() && CanvasItemMotion::get_window_rect(ObjectDB::get_instance(step.drag_to), rect);
	if (overlay->has_drag) {
		overlay->drag_hole = rect.grow(step.margin);
	}
	overlay->_step(p_delta, CanvasItemMotion::reduced_motion());
}

void Spotlight::process_all(double p_delta) {
	if (likely(running.is_empty())) {
		return;
	}
	const LocalVector<Ref<Spotlight>> now(running);
	for (const Ref<Spotlight> &spotlight : now) {
		spotlight->_step(p_delta);
	}
}

void Spotlight::finalize() {
	running.clear();
}

void Spotlight::_bind_methods() {
	ClassDB::bind_static_method("Spotlight", D_METHOD("start", "steps", "options"), &Spotlight::start, DEFVAL(Dictionary()));
	ClassDB::bind_static_method("Spotlight", D_METHOD("was_seen", "id"), &Spotlight::was_seen);
	ClassDB::bind_static_method("Spotlight", D_METHOD("forget", "id"), &Spotlight::forget);
	ClassDB::bind_method(D_METHOD("next"), &Spotlight::next);
	ClassDB::bind_method(D_METHOD("skip"), &Spotlight::skip);
	ClassDB::bind_method(D_METHOD("get_step"), &Spotlight::get_step);
	ClassDB::bind_method(D_METHOD("get_step_count"), &Spotlight::get_step_count);
	ClassDB::bind_method(D_METHOD("is_running"), &Spotlight::is_running);
	{
		MethodInfo mi("_signalled");
		ClassDB::bind_vararg_method(METHOD_FLAGS_DEFAULT, "_signalled", &Spotlight::_signalled, mi);
	}

	ADD_SIGNAL(MethodInfo("step_changed", PropertyInfo(Variant::INT, "step")));
	ADD_SIGNAL(MethodInfo("finished", PropertyInfo(Variant::BOOL, "completed")));
}

// ---------------------------------------------------------------------------------------------------------------------

SpotlightOverlay::SpotlightOverlay() {
	set_name("SpotlightOverlay");
	set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	set_mouse_filter(MOUSE_FILTER_STOP);
	set_process_shortcut_input(true);

	bubble = memnew(PanelContainer);
	bubble->set_mouse_filter(MOUSE_FILTER_STOP);
	bubble->set_accessibility_live(AccessibilityServerEnums::LIVE_ASSERTIVE);
	add_child(bubble, false, INTERNAL_MODE_FRONT);
	VBoxContainer *column = memnew(VBoxContainer);
	bubble->add_child(column);
	label = memnew(Label);
	label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	label->set_custom_minimum_size(Size2(BUBBLE_WIDTH, 0));
	label->set_focus_mode(FOCUS_ACCESSIBILITY);
	column->add_child(label);
	HBoxContainer *row = memnew(HBoxContainer);
	row->set_alignment(BoxContainer::ALIGNMENT_END);
	column->add_child(row);
	skip_button = memnew(Button);
	skip_button->set_text(RTR("Skip"));
	skip_button->set_flat(true);
	row->add_child(skip_button);
	next_button = memnew(Button);
	next_button->set_text(RTR("Next"));
	row->add_child(next_button);
	// The keyboard and the gamepad stay in the bubble.
	for (Button *button : { skip_button, next_button }) {
		const NodePath other = NodePath(button == skip_button ? "../" + String(next_button->get_name()) : "../" + String(skip_button->get_name()));
		button->set_focus_neighbor(SIDE_TOP, NodePath("."));
		button->set_focus_neighbor(SIDE_BOTTOM, NodePath("."));
		button->set_focus_neighbor(SIDE_LEFT, other);
		button->set_focus_neighbor(SIDE_RIGHT, other);
		button->set_focus_next(other);
		button->set_focus_previous(other);
	}
}

Control *SpotlightOverlay::get_bubble() const {
	return bubble;
}

bool SpotlightOverlay::has_point(const Point2 &p_point) const {
	if (!Control::has_point(p_point)) {
		return false;
	}
	if (is_inside_tree() && get_viewport()->gui_is_dragging()) {
		return false; // What was picked up at the target can be taken anywhere.
	}
	if (!passes || !has_target) {
		return true;
	}
	if (circle) {
		return wanted.get_center().distance_to(p_point) > wanted.size.x * 0.5;
	}
	return !wanted.has_point(p_point) && !(has_drag && drag_hole.has_point(p_point));
}

void SpotlightOverlay::shortcut_input(const Ref<InputEvent> &p_event) {
	Spotlight *owner = ObjectDB::get_instance<Spotlight>(spotlight);
	if (owner && owner->can_skip && p_event->is_action_pressed(SNAME("ui_cancel"))) {
		accept_event();
		owner->skip();
	}
}

void SpotlightOverlay::_place_bubble() {
	const Size2 screen = get_size();
	const Size2 size = bubble->get_combined_minimum_size();
	if (bubble->get_size() != size) {
		bubble->set_size(size);
	}
	Vector2 at = (screen - size) * 0.5;
	if (has_target) {
		// Under it, over it, or to the side with the most room: the first that fits and leaves the place to drag to in view.
		const Vector2 middle = wanted.get_center();
		const Rect2 under(Vector2(middle.x - size.x * 0.5, wanted.get_end().y + GAP), size);
		const Rect2 over(Vector2(middle.x - size.x * 0.5, wanted.position.y - GAP - size.y), size);
		const Rect2 clear = has_drag ? drag_hole.grow(GAP) : Rect2();
		const bool under_hides = has_drag && clear.intersects(under);
		const bool over_hides = has_drag && clear.intersects(over);
		const Rect2 around = has_drag && under_hides && over_hides ? wanted.merge(drag_hole) : wanted;
		if (!(under_hides && !over_hides) && screen.y - around.get_end().y >= size.y + GAP * 2) {
			at = Vector2(middle.x - size.x * 0.5, around.get_end().y + GAP);
		} else if (!(over_hides && !under_hides) && around.position.y >= size.y + GAP * 2) {
			at = Vector2(middle.x - size.x * 0.5, around.position.y - GAP - size.y);
		} else if (screen.x - around.get_end().x >= around.position.x) {
			at = Vector2(around.get_end().x + GAP, middle.y - size.y * 0.5);
		} else {
			at = Vector2(around.position.x - GAP - size.x, middle.y - size.y * 0.5);
		}
	}
	const Vector2 edge(8, 8);
	bubble->set_position(at.min(screen - size - edge).max(edge));
}

void SpotlightOverlay::_step(double p_delta, bool p_reduced) {
	time += p_delta;
	const real_t ease = p_reduced ? 0 : Math::exp(-p_delta / 0.07);
	shown = MIN(shown + (p_reduced ? 1 : p_delta / 0.2), (real_t)1);
	if (has_target) {
		if (!placed) {
			hole = wanted.grow(p_reduced ? 0 : 120); // It closes in on it.
			placed = true;
			follows = wanted;
		}
		if (step_changed) {
			step_changed = false;
		} else {
			// What it points at moves: the light moves as far, and only the rest of the way from the last step is eased.
			hole.position += wanted.position - follows.position;
			hole.size += wanted.size - follows.size;
		}
		follows = wanted;
		hole.position = wanted.position + (hole.position - wanted.position) * ease;
		hole.size = wanted.size + (hole.size - wanted.size) * ease;
	}
	set_modulate(Color(1, 1, 1, shown));
	_place_bubble();
	if (is_inside_tree()) {
		// A step that goes on by itself leaves the keys with what it points at; one with a button keeps them.
		Control *focus = get_viewport()->gui_get_focus_owner();
		if (next_button->is_visible() && focus != next_button && focus != skip_button) {
			next_button->grab_focus();
		}
	}
	queue_redraw();
}

void SpotlightOverlay::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			Spotlight *owner = ObjectDB::get_instance<Spotlight>(spotlight);
			if (owner) {
				next_button->connect(SceneStringName(pressed), callable_mp(owner, &Spotlight::next));
				skip_button->connect(SceneStringName(pressed), callable_mp(owner, &Spotlight::skip));
			}
		} break;
		case NOTIFICATION_DRAW: {
			const Rect2 screen(Vector2(), get_size());
			if (!has_target) {
				draw_rect(screen, dim);
				break;
			}
			// The dark is one ring of quads from the hole's outline to far outside, so a round hole has no seams.
			PackedVector2Array outline;
			const real_t radius = circle ? hole.size.x * 0.5 : MIN((real_t)10, MIN(hole.size.x, hole.size.y) * 0.5);
			const int corner_points = circle ? 16 : 5;
			for (int corner = 0; corner < 4; corner++) {
				const Vector2 c(corner == 0 || corner == 3 ? hole.get_end().x - radius : hole.position.x + radius, corner < 2 ? hole.get_end().y - radius : hole.position.y + radius);
				for (int i = 0; i <= corner_points; i++) {
					const real_t angle = (corner + real_t(i) / corner_points) * Math::PI * 0.5;
					outline.push_back(c + Vector2(Math::cos(angle), Math::sin(angle)) * radius);
				}
			}
			const Vector2 middle = hole.get_center();
			const real_t reach = screen.size.length() + middle.distance_to(screen.get_center()) + hole.size.length();
			PackedVector2Array points;
			PackedInt32Array indices;
			for (const Vector2 &point : outline) {
				points.push_back(point);
				const Vector2 out = (point - middle).normalized();
				points.push_back(point + (out == Vector2() ? Vector2(1, 0) : out) * reach);
			}
			const int count = points.size();
			for (int i = 0; i < count; i += 2) {
				const int n = (i + 2) % count;
				for (const int index : { i, i + 1, n + 1, i, n + 1, n }) {
					indices.push_back(index);
				}
			}
			RenderingServer::get_singleton()->canvas_item_add_triangle_array(get_canvas_item(), indices, points, { dim });
			outline.push_back(outline[0]);
			draw_polyline(outline, Color(1, 1, 1, 0.85), 2, true);

			// From the bubble to it.
			const Rect2 box = bubble->get_rect();
			const Vector2 from = box.get_center();
			Vector2 way;
			Vector2 tip;
			if (box.position.y >= hole.get_end().y) {
				way = Vector2(0, -1);
				tip = Vector2(CLAMP(middle.x, box.position.x + 16, box.get_end().x - 16), hole.get_end().y + 5);
			} else if (box.get_end().y <= hole.position.y) {
				way = Vector2(0, 1);
				tip = Vector2(CLAMP(middle.x, box.position.x + 16, box.get_end().x - 16), hole.position.y - 5);
			} else {
				way = Vector2(from.x > middle.x ? -1 : 1, 0);
				tip = Vector2(way.x < 0 ? hole.get_end().x + 5 : hole.position.x - 5, CLAMP(middle.y, box.position.y + 12, box.get_end().y - 12));
			}
			const Vector2 side(-way.y, way.x);
			const Vector2 back = tip - way * 9;
			draw_colored_polygon({ tip, back + side * 8, back - side * 8 }, Color(1, 1, 1));

			if (has_drag) {
				draw_rect(drag_hole, Color(1, 1, 1, 0.5), false, 2);
				// A fingertip that shows the way, over and over.
				const real_t t = Math::fmod(time, 1.8) / 1.8;
				const real_t go = Math::smoothstep((real_t)0.15, (real_t)0.75, t);
				const real_t alpha = MIN(MIN(t / 0.15, 1.0), (1 - t) / 0.15);
				const Vector2 at = middle.lerp(drag_hole.get_center(), go);
				draw_circle(at, 15, Color(1, 1, 1, 0.35 * alpha), true, -1, true);
				draw_circle(at, 9, Color(1, 1, 1, 0.95 * alpha), true, -1, true);
			}
		} break;
	}
}
