/**************************************************************************/
/*  floating_text.cpp                                                     */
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

#include "floating_text.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/animation/canvas_item_motion.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/theme/theme_db.h"

#ifndef _3D_DISABLED
#include "scene/3d/camera_3d.h"
#endif

HashMap<StringName, Dictionary> FloatingText::styles;
LocalVector<ObjectID> FloatingTextLayer::layers;

static constexpr int TEXT_LAYER = 900; // above the game's UI, under pictures that fly

FloatingTextLayer::FloatingTextLayer() {
	set_mouse_filter(MOUSE_FILTER_IGNORE);
	set_focus_mode(FOCUS_NONE);
	set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	set_name("FloatingText");
}

FloatingTextLayer::~FloatingTextLayer() {
	layers.erase(get_instance_id());
}

FloatingTextLayer *FloatingTextLayer::get_for(Window *p_window) {
	for (const ObjectID &id : layers) {
		FloatingTextLayer *layer = ObjectDB::get_instance<FloatingTextLayer>(id);
		if (layer && layer->has_meta("window") && uint64_t(layer->get_meta("window")) == uint64_t(p_window->get_instance_id())) {
			return layer;
		}
	}
	CanvasLayer *canvas = memnew(CanvasLayer);
	canvas->set_layer(TEXT_LAYER);
	canvas->set_name("FloatingTextLayer");
	FloatingTextLayer *layer = memnew(FloatingTextLayer);
	layer->set_meta("window", uint64_t(p_window->get_instance_id()));
	canvas->add_child(layer);
	layers.push_back(layer->get_instance_id());
	callable_mp((Node *)p_window, &Node::add_child).call_deferred(canvas, false, Node::INTERNAL_MODE_BACK);
	return layer;
}

// Where it is on the window now. False when it cannot be seen: behind the camera, or its viewport is gone.
bool FloatingTextLayer::_place(Word &p_word) const {
	if (!p_word.viewport.is_valid()) {
		p_word.last = p_word.at;
		return true;
	}
	const Viewport *viewport = ObjectDB::get_instance<Viewport>(p_word.viewport);
	if (!viewport || !viewport->is_inside_tree()) {
		return p_word.seen; // Where it last was.
	}
	Vector2 at;
	if (p_word.in_3d) {
#ifndef _3D_DISABLED
		const Camera3D *camera = viewport->get_camera_3d();
		if (!camera || camera->is_position_behind(p_word.at_3d)) {
			return false;
		}
		at = camera->unproject_position(p_word.at_3d);
#endif
	} else if (const CanvasLayer *layer = ObjectDB::get_instance<CanvasLayer>(p_word.canvas_layer)) {
		at = layer->get_final_transform().xform(p_word.at);
	} else {
		at = viewport->get_canvas_transform().xform(p_word.at);
	}
	const Window *over = viewport->get_window();
	if (over && over != viewport) {
		at = over->get_popup_base_transform().affine_inverse().xform(viewport->get_popup_base_transform().xform(at));
	}
	p_word.last = at;
	return true;
}

// How far it has moved, how large it is and how much of it is left, at its moment.
Vector2 FloatingTextLayer::get_motion(const Word &p_word, real_t &r_scale, real_t &r_alpha) {
	const real_t t = CLAMP(p_word.elapsed / p_word.duration, 0.0, 1.0);
	r_scale = 1;
	r_alpha = t < 0.6 ? 1 : 1 - (t - 0.6) / 0.4;
	const real_t out = 1 - (1 - t) * (1 - t) * (1 - t);
	switch (p_word.motion) {
		case MOTION_RISE:
			return Vector2(0, -p_word.distance * out);
		case MOTION_POP: {
			const real_t grow = MIN(t / 0.25, (real_t)1);
			r_scale = grow < 1 ? 1.35 * Math::sin(grow * Math::PI * 0.5) : 1 + 0.35 * MAX((real_t)0, 1 - (t - 0.25) / 0.15);
			return Vector2(0, -p_word.distance * 0.25 * out);
		}
		case MOTION_FALL:
			// Thrown up and to a side, then down.
			return Vector2(p_word.side * p_word.distance * t, p_word.distance * (3.2 * t * t - 2.6 * t));
		case MOTION_STILL:
			break;
	}
	return Vector2();
}

void FloatingTextLayer::add(Word &p_word) {
	p_word.seen = _place(p_word);
	// Not over another that has just appeared: one line further up, until there is room.
	const real_t height = p_word.size.y * 0.8;
	for (int tries = 0; tries < 8; tries++) {
		bool covered = false;
		const Vector2 here = p_word.last + p_word.offset;
		for (uint32_t i = words.size(); i-- > 0;) {
			const Word &other = words[i];
			real_t scale, alpha;
			const Vector2 there = other.last + other.offset + get_motion(other, scale, alpha);
			if (alpha > 0.3 && Math::abs(there.y - here.y) < height * 0.95 && Math::abs(there.x - here.x) < (other.size.x + p_word.size.x) * 0.5) {
				covered = true;
				break;
			}
		}
		if (!covered) {
			break;
		}
		p_word.offset.y -= height;
	}
	if (words.size() >= MAX_WORDS) {
		words.remove_at(0);
	}
	words.push_back(p_word);
	queue_redraw();
}

void FloatingTextLayer::step(double p_delta) {
	if (words.is_empty() || !can_process()) {
		return;
	}
	uint32_t kept = 0;
	for (uint32_t i = 0; i < words.size(); i++) {
		Word &word = words[i];
		word.elapsed += p_delta;
		if (word.elapsed >= word.duration) {
			continue;
		}
		word.seen = _place(word);
		if (kept != i) {
			words[kept] = word;
		}
		kept++;
	}
	words.resize(kept);
	queue_redraw();
}

void FloatingTextLayer::clear_words() {
	words.clear();
	queue_redraw();
}

void FloatingTextLayer::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW) {
		return;
	}
	const RID ci = get_canvas_item();
	const Rect2 view = Rect2(Vector2(), get_size()).grow(64);
	for (const Word &word : words) {
		if (!word.seen) {
			continue;
		}
		real_t scale = 1, alpha = 1;
		const Vector2 at = word.last + word.offset + get_motion(word, scale, alpha);
		if (scale <= 0 || alpha <= 0 || !view.intersects(Rect2(at - word.size, word.size * 2))) {
			continue;
		}
		draw_set_transform(at, 0, Vector2(scale, scale));
		const Vector2 corner = -word.size * 0.5;
		if (word.outline_size > 0) {
			word.line->draw_outline(ci, corner, word.outline_size, word.outline_color * Color(1, 1, 1, alpha));
		}
		word.line->draw(ci, corner, word.color * Color(1, 1, 1, alpha));
	}
	draw_set_transform(Vector2(), 0, Vector2(1, 1));
}

// ---------------------------------------------------------------------------------------------------------------------

void FloatingText::pop(const String &p_text, const Variant &p_at, const Dictionary &p_options) {
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "FloatingText.pop() must be called from the main thread.");
	SceneTree *tree = SceneTree::get_singleton();
	ERR_FAIL_COND_MSG(!tree || !tree->get_root(), "FloatingText.pop() needs a running scene tree.");
	if (p_text.is_empty()) {
		return;
	}
	static const Vector<String> known = { "style", "font", "font_size", "color", "outline_color", "outline_size", "motion", "duration", "distance", "offset" };
	Dictionary o;
	if (p_options.has("style")) {
		const Dictionary *style = styles.getptr(p_options["style"]);
		ERR_FAIL_NULL_MSG(style, vformat("FloatingText.pop(): there is no style \"%s\". FloatingText.set_style() adds one.", p_options["style"]));
		o = style->duplicate();
	}
	o.merge(p_options, true);
	for (const KeyValue<Variant, Variant> &kv : o) {
		if (!known.has(String(kv.key))) {
			WARN_PRINT(vformat("FloatingText: there is no option \"%s\". The options are: %s.", kv.key, String(", ").join(known)));
		}
	}

	FloatingTextLayer::Word word;
	Window *window = tree->get_root();
	Object *object = p_at.get_validated_object();
	if (p_at.get_type() == Variant::VECTOR3 || p_at.get_type() == Variant::VECTOR3I) {
		word.in_3d = true;
		word.at_3d = p_at;
		word.viewport = window->get_instance_id();
	} else if (p_at.get_type() == Variant::VECTOR2 || p_at.get_type() == Variant::VECTOR2I) {
		word.at = p_at;
		word.viewport = window->get_instance_id();
#ifndef _3D_DISABLED
	} else if (const Node3D *node_3d = Object::cast_to<Node3D>(object)) {
		ERR_FAIL_COND_MSG(!node_3d->is_inside_tree(), "FloatingText.pop(): the node is not in the scene tree.");
		word.in_3d = true;
		word.at_3d = node_3d->get_global_position();
		word.viewport = node_3d->get_viewport()->get_instance_id();
		window = node_3d->get_window();
#endif
	} else if (const CanvasItem *item = Object::cast_to<CanvasItem>(object)) {
		ERR_FAIL_COND_MSG(!item->is_inside_tree(), "FloatingText.pop(): the node is not in the scene tree.");
		const Control *control = Object::cast_to<Control>(item);
		word.at = item->get_global_transform().xform(control ? control->get_size() * 0.5 : Vector2());
		word.viewport = item->get_viewport()->get_instance_id();
		if (item->get_canvas_layer_node()) {
			word.canvas_layer = item->get_canvas_layer_node()->get_instance_id();
		}
		window = item->get_window();
	} else {
		// An element of a page: where it is on the window now.
		ERR_FAIL_COND_MSG(!object || !CanvasItemMotion::get_window_position(p_at, nullptr, word.at), "FloatingText.pop(): the place must be a Vector2, a Vector3, a Node2D, a Control, a Node3D or an HtmlElement that is on the screen.");
	}

	Ref<Font> font = o.get("font", Variant());
	if (font.is_null()) {
		font = ThemeDB::get_singleton()->get_default_theme()->get_default_font();
		if (font.is_null()) {
			font = ThemeDB::get_singleton()->get_fallback_font();
		}
	}
	ERR_FAIL_COND_MSG(font.is_null(), "FloatingText.pop(): there is no font.");
	word.line.instantiate();
	word.line->add_string(p_text, font, o.get("font_size", 24));
	word.size = word.line->get_size();
	word.color = o.get("color", Color(1, 1, 1));
	word.outline_color = o.get("outline_color", Color(0, 0, 0, 0.85));
	word.outline_size = o.get("outline_size", 6);
	word.distance = o.get("distance", 48.0);
	word.offset = o.get("offset", Vector2());
	word.side = Math::random(-1.0, 1.0);
	if (o.has("duration")) {
		ERR_FAIL_COND_MSG(!CanvasItemMotion::read_time_option(o, "duration", "FloatingText.pop()", word.duration) || word.duration <= 0, "FloatingText.pop(): the duration takes milliseconds (900) or a string (\"0.9s\").");
	}
	static const char *motions[] = { "rise", "pop", "fall", "still" };
	const String motion = o.get("motion", "rise");
	int kind = -1;
	for (int i = 0; i < 4; i++) {
		kind = motion == motions[i] ? i : kind;
	}
	ERR_FAIL_COND_MSG(kind < 0, vformat("FloatingText.pop(): there is no motion \"%s\". Use \"rise\", \"pop\", \"fall\" or \"still\".", motion));
	word.motion = CanvasItemMotion::reduced_motion() ? FloatingTextLayer::MOTION_STILL : FloatingTextLayer::Motion(kind);

	FloatingTextLayer::get_for(window)->add(word);
}

void FloatingText::set_style(const StringName &p_name, const Dictionary &p_options) {
	styles[p_name] = p_options.duplicate();
}

void FloatingText::clear() {
	for (const ObjectID &id : FloatingTextLayer::layers) {
		if (FloatingTextLayer *layer = ObjectDB::get_instance<FloatingTextLayer>(id)) {
			layer->clear_words();
		}
	}
}

void FloatingText::process_all(double p_delta) {
	for (const ObjectID &id : FloatingTextLayer::layers) {
		if (FloatingTextLayer *layer = ObjectDB::get_instance<FloatingTextLayer>(id)) {
			layer->step(p_delta);
		}
	}
}

void FloatingText::finalize() {
	styles.clear();
}

void FloatingText::_bind_methods() {
	ClassDB::bind_static_method("FloatingText", D_METHOD("pop", "text", "at", "options"), &FloatingText::pop, DEFVAL(Dictionary()));
	ClassDB::bind_static_method("FloatingText", D_METHOD("set_style", "name", "options"), &FloatingText::set_style);
	ClassDB::bind_static_method("FloatingText", D_METHOD("clear"), &FloatingText::clear);
}
