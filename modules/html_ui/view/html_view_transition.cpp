/**************************************************************************/
/*  html_view_transition.cpp                                              */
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

// HtmlView, part seven: view transitions (CSS View Transitions 1, driven by script: HtmlView.start_view_transition()).

#include "html_view_transition.h"

#include "../dom/html_message.h"
#include "../paint/display_list_builder.h"
#include "html_view.h"

#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/main/viewport.h"
#include "servers/rendering/rendering_server.h"

using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// The script object

void HtmlViewTransition::_bind_methods() {
	ClassDB::bind_method(D_METHOD("skip_transition"), &HtmlViewTransition::skip_transition);
	ClassDB::bind_method(D_METHOD("is_finished"), &HtmlViewTransition::is_finished);
	ClassDB::bind_method(D_METHOD("is_skipped"), &HtmlViewTransition::is_skipped);
	ClassDB::bind_method(D_METHOD("get_names"), &HtmlViewTransition::get_names);
	ClassDB::bind_method(D_METHOD("is_ready"), &HtmlViewTransition::is_ready);
	ClassDB::bind_method(D_METHOD("is_update_callback_done"), &HtmlViewTransition::is_update_callback_done);
	ClassDB::bind_method(D_METHOD("wait_update_callback_done"), &HtmlViewTransition::wait_update_callback_done);
	ClassDB::bind_method(D_METHOD("wait_ready"), &HtmlViewTransition::wait_ready);
	ClassDB::bind_method(D_METHOD("wait_finished"), &HtmlViewTransition::wait_finished);
	ClassDB::bind_method(D_METHOD("get_types"), &HtmlViewTransition::get_types);
	ClassDB::bind_method(D_METHOD("set_types", "types"), &HtmlViewTransition::set_types);
	ClassDB::bind_method(D_METHOD("add_type", "type"), &HtmlViewTransition::add_type);
	ClassDB::bind_method(D_METHOD("remove_type", "type"), &HtmlViewTransition::remove_type);
	ClassDB::bind_method(D_METHOD("has_type", "type"), &HtmlViewTransition::has_type);
	ClassDB::bind_method(D_METHOD("clear_types"), &HtmlViewTransition::clear_types);
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "types"), "set_types", "get_types");
	ClassDB::bind_vararg_method(METHOD_FLAGS_DEFAULT, "_update_awaited", &HtmlViewTransition::_update_awaited, MethodInfo("_update_awaited"));
	ADD_SIGNAL(MethodInfo("ready"));
	ADD_SIGNAL(MethodInfo("update_callback_done"));
	ADD_SIGNAL(MethodInfo("finished"));
}

Variant HtmlViewTransition::_update_awaited(const Variant **p_args, int p_argcount, Callable::CallError &r_error) {
	r_error.error = Callable::CallError::CALL_OK;
	HtmlView *view = Object::cast_to<HtmlView>(ObjectDB::get_instance(view_id));
	pending_result = Variant();
	if (view) {
		view->view_transitions.update_finished(*view, this);
	} else {
		_mark_update_done();
	}
	return Variant();
}

bool HtmlViewTransition::_is_settled(Promise p_which) const {
	return p_which == PROMISE_UPDATE_DONE ? update_done : (p_which == PROMISE_READY ? (ready_emitted || skipped) : finished);
}

Signal HtmlViewTransition::_wait(Promise p_which) {
	Ref<RefCounted> awaiter;
	awaiter.instantiate();
	awaiter->add_user_signal(MethodInfo("done"));
	if (_is_settled(p_which)) {
		retired.push_back(awaiter);
		awaiter->call_deferred(SNAME("emit_signal"), SNAME("done"));
	} else {
		waiting[p_which].push_back(awaiter);
	}
	return Signal(awaiter.ptr(), SNAME("done"));
}

void HtmlViewTransition::_settle(Promise p_which) {
	for (const Ref<RefCounted> &awaiter : waiting[p_which]) {
		retired.push_back(awaiter);
		awaiter->call_deferred(SNAME("emit_signal"), SNAME("done"));
	}
	waiting[p_which].clear();
}

void HtmlViewTransition::_mark_update_done() {
	if (update_done) {
		return;
	}
	update_done = true;
	call_deferred(SNAME("emit_signal"), SNAME("update_callback_done"));
	_settle(PROMISE_UPDATE_DONE);
}

void HtmlViewTransition::_mark_ready() {
	if (ready_emitted) {
		return;
	}
	ready_emitted = true;
	call_deferred(SNAME("emit_signal"), SNAME("ready"));
	_settle(PROMISE_READY);
}

void HtmlViewTransition::_mark_finished(bool p_skipped) {
	if (finished) {
		return;
	}
	finished = true;
	skipped = p_skipped;
	emit_signal(SNAME("finished"));
	_settle(PROMISE_READY); // a transition skipped before it was ready never will be
	_settle(PROMISE_FINISHED);
}

PackedStringArray HtmlViewTransition::get_types() const {
	PackedStringArray out;
	for (const String &t : types) {
		out.push_back(t);
	}
	return out;
}

void HtmlViewTransition::_types_changed() {
	if (finished) {
		return;
	}
	HtmlView *view = Object::cast_to<HtmlView>(ObjectDB::get_instance(view_id));
	if (view) {
		view->view_transitions.types_changed(*view, this);
	}
}

void HtmlViewTransition::set_types(const PackedStringArray &p_types) {
	types.clear();
	for (const String &t : p_types) {
		if (!t.is_empty() && !types.has(t)) {
			types.push_back(t);
		}
	}
	_types_changed();
}

void HtmlViewTransition::add_type(const String &p_type) {
	if (p_type.is_empty() || types.has(p_type)) {
		return;
	}
	types.push_back(p_type);
	_types_changed();
}

void HtmlViewTransition::remove_type(const String &p_type) {
	if (types.has(p_type)) {
		types.erase(p_type);
		_types_changed();
	}
}

bool HtmlViewTransition::has_type(const String &p_type) const {
	return types.has(p_type);
}

void HtmlViewTransition::clear_types() {
	if (!types.is_empty()) {
		types.clear();
		_types_changed();
	}
}

void HtmlViewTransition::skip_transition() {
	HtmlView *view = Object::cast_to<HtmlView>(ObjectDB::get_instance(view_id));
	if (view) {
		view->view_transitions.skip(*view, this);
	} else {
		_mark_finished(true);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Capturing

static bool is_transition_tag(const StringName &p_tag) {
	return p_tag == SNAME("godot-view-transition") || p_tag == SNAME("godot-vt-group") || p_tag == SNAME("godot-vt-image-pair") || p_tag == SNAME("godot-vt-old") || p_tag == SNAME("godot-vt-new");
}

// The elements with a view-transition-name, in tree order. False when two share a name (or one is called root): the transition is skipped.
bool ViewTransitions::_collect_named(HtmlView &p_view, LocalVector<Named> &r_out) const {
	const LayoutTree &tree = p_view.layout_tree;
	const Dom &dom = p_view.dom;
	r_out.clear();
	if (tree.boxes.size() < 2) {
		return true;
	}
	LocalVector<BoxId> stack;
	stack.push_back(1);
	bool ok = true;
	while (!stack.is_empty()) {
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &bx = tree.boxes[id];
		if (bx.node != INVALID_NODE && bx.pseudo == PSEUDO_ELEMENT_NONE && bx.type != BOX_TEXT && bx.type != BOX_LINE_BREAK && bx.split_primary == INVALID_BOX && bx.style && bx.style->scroll_anchor().view_transition_name != StringName() && dom.is_alive(bx.node) && dom.get(bx.node).type == NODE_ELEMENT && !is_transition_tag(dom.get(bx.node).tag)) {
			Named n;
			n.name = String(bx.style->scroll_anchor().view_transition_name);
			n.box = id;
			n.node = bx.node;
			n.rect = bx.border_rect;
			if (n.name == "root") {
				ok = false;
			}
			for (const Named &o : r_out) {
				if (o.name == n.name) {
					ok = false;
				}
			}
			r_out.push_back(n);
		}
		LocalVector<BoxId> kids;
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = tree.boxes[c].next_sibling) {
			kids.push_back(c);
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
	}
	return ok;
}

// The part of the display list that belongs to one named element (p_only its index), or to the page without any named element (-1): the
// way the drag image is cut out, except that an element with a name of its own inside another is left out of the outer one's.
void ViewTransitions::_extract(HtmlView &p_view, const LocalVector<Named> &p_named, int p_only, DisplayList &r_out) const {
	const LayoutTree &tree = p_view.layout_tree;
	p_view.display_list.ensure_flat();
	const DisplayList &list = p_view.display_list;
	HashMap<BoxId, int> by_box;
	for (uint32_t i = 0; i < p_named.size(); i++) {
		by_box[p_named[i].box] = i;
	}
	r_out.clear();
	BoxId overlay_box = INVALID_BOX;
	if (overlay_root != INVALID_NODE) {
		NodeBoxMap::ConstIterator it = tree.node_to_box.find(overlay_root);
		overlay_box = it ? it->value : INVALID_BOX;
	}
	LocalVector<bool> included;
	for (int i = 0; i < list.ops.size(); i++) {
		const PaintOp &op = list.ops[i];
		bool inc = false;
		if (op.type == PAINT_POP_CLIP || op.type == PAINT_POP_LAYER) {
			if (!included.is_empty()) {
				inc = included[included.size() - 1];
				included.resize(included.size() - 1);
			}
		} else {
			int owner = -1;
			for (BoxId b = op.box; b != INVALID_BOX && b < tree.boxes.size(); b = tree.boxes[b].parent) {
				const int *found = by_box.getptr(b);
				if (found) {
					owner = *found;
					break;
				}
				if (b == overlay_box) {
					owner = -2; // the transition's own pseudo-elements are not part of any state of the page
					break;
				}
			}
			if (op.box == INVALID_BOX && op.type != PAINT_PUSH_CLIP && op.type != PAINT_PUSH_LAYER && op.type != PAINT_FOCUS_RING) {
				// Backgrounds, borders, shadows and images are not tied to a box: they belong to the innermost named element they lie in.
				float best = INFINITY;
				for (uint32_t k = 0; k < p_named.size(); k++) {
					const Rect2 r = p_named[k].rect.grow(1.0f);
					if (r.encloses(op.shape.rect) && r.get_area() < best) {
						best = r.get_area();
						owner = k;
					}
				}
			}
			inc = owner == -2 ? false : (p_only < 0 ? owner < 0 : owner == p_only);
			if (op.type == PAINT_SLOT) {
				inc = false;
			}
			if (op.type == PAINT_PUSH_CLIP || op.type == PAINT_PUSH_LAYER) {
				included.push_back(inc);
			}
		}
		if (inc) {
			r_out.ops.push_back(op);
		}
	}
	r_out.gradients = list.gradients;
	r_out.styleboxes = list.styleboxes;
	r_out.materials = list.materials;
}

void ViewTransitions::_free_snapshot(Snapshot &p_snapshot) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (p_snapshot.painter) {
		p_snapshot.painter->clear();
		memdelete(p_snapshot.painter);
		p_snapshot.painter = nullptr;
	}
	if (rs) {
		for (const RID &rid : { p_snapshot.holder, p_snapshot.item, p_snapshot.material, p_snapshot.canvas, p_snapshot.viewport }) {
			if (rid.is_valid()) {
				rs->free_rid(rid);
			}
		}
	}
	p_snapshot.holder = RID();
	p_snapshot.item = RID();
	p_snapshot.material = RID();
	p_snapshot.canvas = RID();
	p_snapshot.viewport = RID();
	p_snapshot.list.clear();
	p_snapshot.fonts.clear();
	p_snapshot.pixels = Vector2i();
}

bool ViewTransitions::snapshot_digests_for_test(HtmlView &p_view, int p_entry, bool p_new, uint64_t &r_kept, uint64_t &r_fresh) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || p_entry < 0 || p_entry >= (int)entries.size()) {
		return false;
	}
	Snapshot &snap = p_new ? entries[p_entry].new_snapshot : entries[p_entry].old_snapshot;
	if (!snap.painter || snap.list.ops.is_empty()) {
		return false;
	}
	r_kept = snap.painter->get_recorded_digest();
	CanvasPainter fresh;
	fresh.set_record_digest(true);
	const RID parent = rs->canvas_item_create();
	fresh.set_environment(snap.viewport, snap.scale);
	fresh.replay(p_view.layout_tree, snap.list, parent, true);
	r_fresh = fresh.get_recorded_digest();
	fresh.clear();
	rs->free_rid(parent);
	return true;
}

// The shaders the images composite with. Both read the viewport's texture, which is premultiplied. `over` is the ordinary composite of one
// image with an opacity. `pair` is mix-blend-mode: plus-lighter inside the image pair's own isolated group: one quad covers both images and each
// fragment adds what the old image and what the new one give there (each found through the inverse of its own placement), so a cross-fade
// of complementary opacities is exactly a mix of the two, and where only one image is, that one at its own opacity.
static const char *OVER_SHADER_CODE = R"(
shader_type canvas_item;
render_mode unshaded, blend_premul_alpha;
uniform float opacity = 1.0;
void fragment() {
	COLOR = texture(TEXTURE, UV) * opacity;
}
)";

static const char *PAIR_SHADER_CODE = R"(
shader_type canvas_item;
render_mode unshaded, blend_premul_alpha;
uniform sampler2D old_tex : filter_linear, repeat_disable;
uniform sampler2D new_tex : filter_linear, repeat_disable;
uniform vec3 old_row0;
uniform vec3 old_row1;
uniform vec3 new_row0;
uniform vec3 new_row1;
uniform vec2 old_size = vec2(1.0);
uniform vec2 new_size = vec2(1.0);
uniform float old_opacity = 1.0;
uniform float new_opacity = 1.0;
uniform float opacity = 1.0;
varying vec2 group_pos;
void vertex() {
	group_pos = VERTEX;
}
vec4 image(sampler2D tex, vec3 row0, vec3 row1, vec2 size, vec2 pos) {
	vec2 local = vec2(dot(row0, vec3(pos, 1.0)), dot(row1, vec3(pos, 1.0)));
	vec2 uv = local / size;
	if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) {
		return vec4(0.0);
	}
	return texture(tex, uv);
}
void fragment() {
	vec4 o = image(old_tex, old_row0, old_row1, old_size, group_pos) * old_opacity;
	vec4 n = image(new_tex, new_row0, new_row1, new_size, group_pos) * new_opacity;
	COLOR = min(o + n, vec4(1.0)) * opacity;
}
)";

void ViewTransitions::get_shader_codes(Vector<Pair<String, String>> &r_codes) {
	r_codes.push_back(Pair<String, String>("html_ui_transition_over", OVER_SHADER_CODE));
	r_codes.push_back(Pair<String, String>("html_ui_transition_pair", PAIR_SHADER_CODE));
}

void ViewTransitions::_ensure_shaders() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || over_shader.is_valid()) {
		return;
	}
	over_shader = rs->shader_create();
	rs->shader_set_code(over_shader, OVER_SHADER_CODE);
	pair_shader = rs->shader_create();
	rs->shader_set_code(pair_shader, PAIR_SHADER_CODE);
}

// The recorded list of a snapshot drawn into a texture of its own, shown by a quad under p_parent.
void ViewTransitions::_record(HtmlView &p_view, Snapshot &r_snapshot, RID p_parent) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || r_snapshot.list.ops.is_empty() || r_snapshot.rect.size.x <= 0.0f || r_snapshot.rect.size.y <= 0.0f) {
		return;
	}
	r_snapshot.painter = memnew(CanvasPainter);
	if (!r_snapshot.painter->is_available()) {
		memdelete(r_snapshot.painter);
		r_snapshot.painter = nullptr;
		return;
	}
	r_snapshot.painter->set_record_digest(record_digests_for_test);
	stats.snapshots_made++;
	_ensure_shaders();
	const Vector2 size = r_snapshot.rect.size;
	float scale = p_view._raster_scale();
	scale = MIN(scale, 8192.0f / MAX(size.x, size.y)); // a texture the card can make
	r_snapshot.scale = scale;
	r_snapshot.pixels = Vector2i(MAX(1, (int)Math::ceil(size.x * scale)), MAX(1, (int)Math::ceil(size.y * scale)));
	r_snapshot.viewport = rs->viewport_create();
	r_snapshot.canvas = rs->canvas_create();
	rs->viewport_attach_canvas(r_snapshot.viewport, r_snapshot.canvas);
	rs->viewport_set_size(r_snapshot.viewport, r_snapshot.pixels.x, r_snapshot.pixels.y);
	rs->viewport_set_transparent_background(r_snapshot.viewport, true);
	rs->viewport_set_update_mode(r_snapshot.viewport, RSE::VIEWPORT_UPDATE_ONCE);
	rs->viewport_set_clear_mode(r_snapshot.viewport, RSE::VIEWPORT_CLEAR_ALWAYS);
	rs->viewport_set_disable_3d(r_snapshot.viewport, true);
	rs->viewport_set_active(r_snapshot.viewport, true);
	RID parent_viewport;
	if (p_view.is_inside_tree()) {
		parent_viewport = p_view.get_viewport()->get_viewport_rid();
		rs->viewport_set_parent_viewport(r_snapshot.viewport, parent_viewport); // drawn before the page that shows it
	}
	r_snapshot.holder = rs->canvas_item_create();
	rs->canvas_item_set_parent(r_snapshot.holder, r_snapshot.canvas);
	rs->canvas_item_set_transform(r_snapshot.holder, Transform2D(Vector2(scale, 0.0f), Vector2(0.0f, scale), -r_snapshot.rect.position * scale));
	r_snapshot.painter->set_environment(r_snapshot.viewport, scale);
	r_snapshot.painter->replay(p_view.layout_tree, r_snapshot.list, r_snapshot.holder, true);
	r_snapshot.fonts = p_view.layout_tree.fonts_in_use;
	r_snapshot.item = rs->canvas_item_create();
	rs->canvas_item_set_parent(r_snapshot.item, p_parent);
	r_snapshot.material = rs->material_create();
	rs->material_set_shader(r_snapshot.material, over_shader);
	rs->canvas_item_set_material(r_snapshot.item, r_snapshot.material);
	rs->canvas_item_add_texture_rect(r_snapshot.item, Rect2(Vector2(), size), rs->viewport_get_texture(r_snapshot.viewport));
}

// One snapshot: the ops of p_only recorded into a texture of their own.
void ViewTransitions::_capture(HtmlView &p_view, const LocalVector<Named> &p_named, int p_only, const Rect2 &p_rect, Snapshot &r_snapshot) {
	r_snapshot.rect = p_rect;
	_extract(p_view, p_named, p_only, r_snapshot.list);
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || r_snapshot.list.ops.is_empty()) {
		return;
	}
	if (!overlay_item.is_valid()) {
		overlay_item = rs->canvas_item_create();
		rs->canvas_item_set_parent(overlay_item, p_view.get_canvas_item());
		rs->canvas_item_set_visible(overlay_item, false);
	}
	_record(p_view, r_snapshot, overlay_item);
}

// A live snapshot brought up to date in place: the viewport, the canvas and the painter it has stay, the painter finds what changed in the new
// list (as the view's own does), and the viewport draws again only when something it shows changed. A snapshot that has no picture yet (it had
// nothing to draw), or has none now, is made or freed as _capture() does.
void ViewTransitions::_update_snapshot(HtmlView &p_view, const LocalVector<Named> &p_named, int p_only, const Rect2 &p_rect, Snapshot &r_snapshot, RID p_parent) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !r_snapshot.painter || !r_snapshot.viewport.is_valid()) {
		_free_snapshot(r_snapshot);
		_capture(p_view, p_named, p_only, p_rect, r_snapshot);
		if (r_snapshot.item.is_valid() && p_parent.is_valid()) {
			rs->canvas_item_set_parent(r_snapshot.item, p_parent);
		}
		return;
	}
	const Vector2 old_size = r_snapshot.rect.size;
	r_snapshot.rect = p_rect;
	_extract(p_view, p_named, p_only, r_snapshot.list);
	const Vector2 size = p_rect.size;
	if (r_snapshot.list.ops.is_empty() || size.x <= 0.0f || size.y <= 0.0f) {
		_free_snapshot(r_snapshot);
		return;
	}
	stats.snapshots_updated++;
	float scale = p_view._raster_scale();
	scale = MIN(scale, 8192.0f / MAX(size.x, size.y));
	const Vector2i pixels(MAX(1, (int)Math::ceil(size.x * scale)), MAX(1, (int)Math::ceil(size.y * scale)));
	const bool resized = scale != r_snapshot.scale || pixels != r_snapshot.pixels;
	if (resized) {
		// A new size is a new texture, which is empty: the picture is drawn again whatever the painter finds.
		r_snapshot.scale = scale;
		r_snapshot.pixels = pixels;
		rs->viewport_set_size(r_snapshot.viewport, pixels.x, pixels.y);
		r_snapshot.painter->set_environment(r_snapshot.viewport, scale);
	}
	if (size != old_size) {
		rs->canvas_item_clear(r_snapshot.item);
		rs->canvas_item_add_texture_rect(r_snapshot.item, Rect2(Vector2(), size), rs->viewport_get_texture(r_snapshot.viewport));
	}
	rs->canvas_item_set_transform(r_snapshot.holder, Transform2D(Vector2(scale, 0.0f), Vector2(0.0f, scale), -p_rect.position * scale));
	r_snapshot.painter->replay(p_view.layout_tree, r_snapshot.list, r_snapshot.holder, resized);
	r_snapshot.fonts = p_view.layout_tree.fonts_in_use;
	if (resized || !r_snapshot.painter->get_stats().untouched) {
		rs->viewport_set_update_mode(r_snapshot.viewport, RSE::VIEWPORT_UPDATE_ONCE);
		stats.snapshots_redrawn++;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// The pseudo-element tree and its style

static String px(float p_value) {
	return String::num(p_value, 3) + "px";
}

// The user agent rules of the pseudo-elements, and a keyframes rule per group that moves it from where the old element was to where
// the new one is (CSS View Transitions 1, section 5.2: the default animations).
String ViewTransitions::_make_sheet(HtmlView &p_view) const {
	String css;
	css += "godot-view-transition { display: block; position: fixed; left: 0; top: 0; width: 100%; height: 100%; pointer-events: none }\n";
	css += "godot-vt-group { display: block; position: absolute; animation-duration: 0.25s; animation-fill-mode: both; animation-timing-function: ease }\n";
	css += "godot-vt-image-pair { display: block; position: absolute; left: 0; top: 0; width: 100%; height: 100%; isolation: isolate }\n";
	css += "godot-vt-old, godot-vt-new { display: block; position: absolute; left: 0; top: 0; width: 100%; height: auto; animation-duration: 0.25s; animation-fill-mode: both; animation-timing-function: ease }\n";
	// As in Chrome, the images add (plus-lighter) through an animation of their own beside the fade: an author animation that replaces the fade
	// (`animation: slide-in 0.3s`) replaces it too, and that image is blended normally.
	css += "@keyframes -godot-vt-plus-lighter { from { mix-blend-mode: plus-lighter } to { mix-blend-mode: plus-lighter } }\n";
	css += "@keyframes -godot-vt-fade-out { to { opacity: 0 } }\n";
	css += "@keyframes -godot-vt-fade-in { from { opacity: 0 } }\n";
	for (uint32_t i = 0; i < entries.size(); i++) {
		const Entry &e = entries[i];
		const Rect2 to = e.has_new ? e.new_viewport_rect : e.old_viewport_rect;
		const String selector = e.is_root ? String("godot-vt-group[data-vt-name=\"root\"]") : "godot-vt-group[data-vt-name=\"" + e.name + "\"]";
		// Where the new element is comes from custom properties of the group's style attribute (_set_geometry()): the new image is live, so
		// its rectangle moves while the group animates towards it.
		css += selector + " { left: var(--godot-vt-left, " + px(to.position.x) + "); top: var(--godot-vt-top, " + px(to.position.y) + "); width: var(--godot-vt-width, " + px(to.size.x) + "); height: var(--godot-vt-height, " + px(to.size.y) + ")";
		if (e.has_old && e.has_new) {
			css += "; animation-name: -godot-vt-group-" + itos(i) + " }\n";
			css += "@keyframes -godot-vt-group-" + itos(i) + " { from { left: " + px(e.old_viewport_rect.position.x) + "; top: " + px(e.old_viewport_rect.position.y) + "; width: " + px(e.old_viewport_rect.size.x) + "; height: " + px(e.old_viewport_rect.size.y) + " } }\n";
		} else {
			css += " }\n";
		}
		const String pair_name = "[data-vt-name=\"" + e.name + "\"]";
		if (e.has_old && e.has_new) {
			css += "godot-vt-old" + pair_name + " { animation-name: -godot-vt-fade-out, -godot-vt-plus-lighter }\n";
			css += "godot-vt-new" + pair_name + " { animation-name: -godot-vt-fade-in, -godot-vt-plus-lighter }\n";
		} else if (e.has_old) {
			css += "godot-vt-old" + pair_name + " { animation-name: -godot-vt-fade-out, -godot-vt-plus-lighter }\n";
		} else {
			css += "godot-vt-new" + pair_name + " { animation-name: -godot-vt-fade-in, -godot-vt-plus-lighter }\n";
		}
	}
	(void)p_view;
	return css;
}

// Hands the style engine the sheet of this transition. It only matches the elements the transition adds, so no element that exists is
// restyled and no page is laid out again for it: the entry goes at the end of the view's list (once, and it stays: the rules of an old
// transition match nothing), and the style engine takes the list again, which makes its rule index again. (A rebuild of all the view's
// sheets, `sheets_dirty`, restyles every element and lays the page out in full.)
void ViewTransitions::_install_sheet(HtmlView &p_view) {
	if (sheet.is_null()) {
		sheet.instantiate();
	}
	sheet->set_source(_make_sheet(p_view));
	stats.sheets_made++;
	if (!sheet_registered) {
		sheet_registered = true;
		if (p_view.sheets_dirty) {
			return; // the sheets are collected before the next update, and it is among them
		}
		StyleSheetEntry e;
		e.sheet = &sheet->get_data();
		e.owner = sheet->get_data_owner();
		e.origin = ORIGIN_USER_AGENT;
		for (const StyleSheetEntry &o : p_view.sheet_entries) {
			e.order = MAX(e.order, o.order + 1);
		}
		p_view.sheet_entries.push_back(e);
	}
	if (!p_view.sheets_dirty) {
		p_view.style_engine.set_sheets_adding_unmatched(p_view.sheet_entries); // (takes the sheet's new revision)
	}
}

void ViewTransitions::_build_tree(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	const NodeId root = p_view._root_element();
	overlay_root = dom.create_element(SNAME("godot-view-transition"));
	dom.append_child(root, overlay_root);
	for (Entry &e : entries) {
		e.group = dom.create_element(SNAME("godot-vt-group"));
		dom.set_attribute(e.group, SNAME("data-vt-name"), e.name);
		dom.append_child(overlay_root, e.group);
		e.pair = dom.create_element(SNAME("godot-vt-image-pair"));
		dom.set_attribute(e.pair, SNAME("data-vt-name"), e.name);
		dom.append_child(e.group, e.pair);
		if (e.has_old) {
			e.old_element = dom.create_element(SNAME("godot-vt-old"));
			dom.set_attribute(e.old_element, SNAME("data-vt-name"), e.name);
			dom.set_attribute(e.old_element, SNAME("data-vt-w"), rtos(e.old_snapshot.rect.size.x));
			dom.set_attribute(e.old_element, SNAME("data-vt-h"), rtos(e.old_snapshot.rect.size.y));
			dom.append_child(e.pair, e.old_element);
		}
		if (e.has_new) {
			e.new_element = dom.create_element(SNAME("godot-vt-new"));
			dom.set_attribute(e.new_element, SNAME("data-vt-name"), e.name);
			dom.set_attribute(e.new_element, SNAME("data-vt-w"), rtos(e.new_snapshot.rect.size.x));
			dom.set_attribute(e.new_element, SNAME("data-vt-h"), rtos(e.new_snapshot.rect.size.y));
			dom.append_child(e.pair, e.new_element);
		}
	}
}

// Tells the pseudo-elements where the new element is now: the group's end rectangle (custom properties of its style attribute, which the user
// agent rules read) and the size of the new image (its ratio).
void ViewTransitions::_set_geometry(HtmlView &p_view, Entry &r_entry) {
	Dom &dom = p_view.dom;
	if (!r_entry.has_new || r_entry.group == INVALID_NODE || !dom.is_alive(r_entry.group)) {
		return;
	}
	const Rect2 to = r_entry.new_viewport_rect;
	static const StringName style_name("style");
	const String value = "--godot-vt-left:" + px(to.position.x) + ";--godot-vt-top:" + px(to.position.y) + ";--godot-vt-width:" + px(to.size.x) + ";--godot-vt-height:" + px(to.size.y);
	const String *now = dom.get_attribute(r_entry.group, style_name);
	if (!now || *now != value) {
		dom.set_attribute(r_entry.group, style_name, value);
	}
	if (r_entry.new_element != INVALID_NODE && dom.is_alive(r_entry.new_element)) {
		const String w = rtos(r_entry.new_snapshot.rect.size.x);
		const String h = rtos(r_entry.new_snapshot.rect.size.y);
		const StringName w_name("data-vt-w"), h_name("data-vt-h");
		const String *old_w = dom.get_attribute(r_entry.new_element, w_name);
		const String *old_h = dom.get_attribute(r_entry.new_element, h_name);
		if (!old_w || *old_w != w) {
			dom.set_attribute(r_entry.new_element, w_name, w);
		}
		if (!old_h || *old_h != h) {
			dom.set_attribute(r_entry.new_element, h_name, h);
		}
	}
}

// The new state is live: whatever the page does while the transition runs (a script, an animation, a hover) shows in the new images, and the
// groups move towards where the elements are now. Called after an update that built a new display list.
void ViewTransitions::_refresh_new(HtmlView &p_view) {
	LocalVector<Named> now;
	if (!_collect_named(p_view, now)) {
		return;
	}
	const Vector2 view_size = p_view.get_size();
	for (Entry &e : entries) {
		if (!e.has_new) {
			continue;
		}
		int index = -1;
		Rect2 rect = Rect2(Vector2(), view_size);
		if (!e.is_root) {
			for (uint32_t i = 0; i < now.size(); i++) {
				if (now[i].name == e.name) {
					index = i;
					break;
				}
			}
			if (index < 0) {
				continue; // gone from the page: the new image stays as it was
			}
			rect = now[index].rect;
		}
		_update_snapshot(p_view, now, index, rect, e.new_snapshot, e.group_item);
		e.new_viewport_rect = e.is_root ? rect : Rect2(rect.position - p_view.document_scroll, rect.size);
		_set_geometry(p_view, e);
	}
}

// Puts each snapshot where its pseudo-element is, as big and as see-through as the pseudo-element's style says.
void ViewTransitions::_sync_visuals(HtmlView &p_view) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	const LayoutTree &tree = p_view.layout_tree;
	auto box_of = [&](NodeId p_node) -> const Box * {
		if (p_node == INVALID_NODE) {
			return nullptr;
		}
		NodeBoxMap::ConstIterator it = tree.node_to_box.find(p_node);
		return it && it->value < tree.boxes.size() ? &tree.boxes[it->value] : nullptr;
	};
	for (Entry &e : entries) {
		const Box *group = box_of(e.group);
		const ComputedStyle *gs = group ? group->style : nullptr;
		if (e.group_item.is_valid()) {
			const bool shown = group && gs && gs->display != DISPLAY_NONE && gs->visibility == VISIBILITY_VISIBLE;
			rs->canvas_item_set_visible(e.group_item, shown);
			if (shown) {
				rs->canvas_item_set_transform(e.group_item, html_ui_build_transform(*gs, group->border_rect));
			}
		}
		// Old and new add (mix-blend-mode: plus-lighter inside the image pair's isolated group): one quad draws the sum of both. Otherwise
		// each draws over what is below it.
		const Box *old_box = box_of(e.old_element);
		const Box *new_box = box_of(e.new_element);
		const bool adds = e.old_snapshot.item.is_valid() && e.new_snapshot.item.is_valid() && old_box && new_box && old_box->style && new_box->style && old_box->style->mix_blend_mode == BLEND_PLUS_LIGHTER && new_box->style->mix_blend_mode == BLEND_PLUS_LIGHTER;
		const float group_opacity = gs ? gs->opacity : 1.0f;
		Transform2D placed[2];
		bool shown_at[2] = { false, false };
		for (int which = 0; which < 2; which++) {
			Snapshot &snap = which == 0 ? e.old_snapshot : e.new_snapshot;
			const Box *el = which == 0 ? old_box : new_box;
			if (!snap.item.is_valid()) {
				continue;
			}
			const ComputedStyle *es = el ? el->style : nullptr;
			const bool shown = el && es && es->display != DISPLAY_NONE && es->visibility == VISIBILITY_VISIBLE && snap.rect.size.x > 0.0f && snap.rect.size.y > 0.0f;
			shown_at[which] = shown;
			if (shown) {
				const Rect2 r = el->border_rect;
				const Transform2D place(Vector2(r.size.x / snap.rect.size.x, 0.0f), Vector2(0.0f, r.size.y / snap.rect.size.y), r.position);
				placed[which] = html_ui_build_transform(*es, r) * place;
				rs->canvas_item_set_transform(snap.item, placed[which]);
				rs->material_set_param(snap.material, "opacity", es->opacity * group_opacity);
			}
			rs->canvas_item_set_visible(snap.item, shown && !adds);
		}
		if (adds && !e.pair_item.is_valid() && e.group_item.is_valid()) {
			_ensure_shaders();
			e.pair_item = rs->canvas_item_create();
			rs->canvas_item_set_parent(e.pair_item, e.group_item);
			e.pair_material = rs->material_create();
			rs->material_set_shader(e.pair_material, pair_shader);
			rs->canvas_item_set_material(e.pair_item, e.pair_material);
		}
		if (e.pair_item.is_valid()) {
			const bool show_pair = adds && (shown_at[0] || shown_at[1]);
			rs->canvas_item_set_visible(e.pair_item, show_pair);
			if (show_pair) {
				Rect2 bounds;
				bool have = false;
				for (int which = 0; which < 2; which++) {
					if (!shown_at[which]) {
						continue;
					}
					const Snapshot &snap = which == 0 ? e.old_snapshot : e.new_snapshot;
					const Transform2D inverse = placed[which].affine_inverse();
					const String prefix = which == 0 ? "old_" : "new_";
					const Rect2 covers = placed[which].xform(Rect2(Vector2(), snap.rect.size));
					bounds = have ? bounds.merge(covers) : covers;
					have = true;
					rs->material_set_param(e.pair_material, prefix + "tex", rs->viewport_get_texture(snap.viewport));
					rs->material_set_param(e.pair_material, prefix + "row0", Vector3(inverse.columns[0].x, inverse.columns[1].x, inverse.columns[2].x));
					rs->material_set_param(e.pair_material, prefix + "row1", Vector3(inverse.columns[0].y, inverse.columns[1].y, inverse.columns[2].y));
					rs->material_set_param(e.pair_material, prefix + "size", snap.rect.size);
					const Box *el = which == 0 ? old_box : new_box;
					rs->material_set_param(e.pair_material, prefix + "opacity", el->style->opacity);
				}
				for (int which = 0; which < 2; which++) {
					if (!shown_at[which]) {
						rs->material_set_param(e.pair_material, which == 0 ? "old_opacity" : "new_opacity", 0.0f);
					}
				}
				rs->material_set_param(e.pair_material, "opacity", group_opacity);
				rs->canvas_item_clear(e.pair_item);
				rs->canvas_item_add_rect(e.pair_item, bounds, Color(1, 1, 1, 1));
			}
		}
	}
}

void ViewTransitions::_build_visuals(HtmlView &p_view) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	if (!overlay_item.is_valid()) {
		overlay_item = rs->canvas_item_create();
		rs->canvas_item_set_parent(overlay_item, p_view.get_canvas_item());
	}
	// What the page's canvas shows behind the transition's images: its background colour (the root element's, or the body's when the root has
	// none), as in Chrome; the images of a cross-fade add up to opaque, one of a slide does not.
	if (!backdrop_item.is_valid()) {
		const LayoutTree &tree = p_view.layout_tree;
		Color canvas_color(0, 0, 0, 0);
		if (tree.boxes.size() >= 2) {
			const BoxId root = tree.root();
			const ComputedStyle *st = tree.boxes[root].style;
			if (st && st->background_color.a > 0.0f) {
				canvas_color = st->background_color;
			} else {
				for (BoxId c = tree.boxes[root].first_child; c != INVALID_BOX; c = tree.boxes[c].next_sibling) {
					const Box &cb = tree.boxes[c];
					if (cb.node != INVALID_NODE && p_view.dom.is_alive(cb.node) && p_view.dom.get(cb.node).tag == SNAME("body") && cb.style && cb.style->background_color.a > 0.0f) {
						canvas_color = cb.style->background_color;
						break;
					}
				}
			}
		}
		if (canvas_color.a > 0.0f) {
			backdrop_item = rs->canvas_item_create();
			rs->canvas_item_set_parent(backdrop_item, overlay_item);
			rs->canvas_item_add_rect(backdrop_item, Rect2(Vector2(), p_view.get_size()), canvas_color);
		}
	}
	for (Entry &e : entries) {
		e.group_item = rs->canvas_item_create();
		rs->canvas_item_set_parent(e.group_item, overlay_item);
		if (e.old_snapshot.item.is_valid()) {
			rs->canvas_item_set_parent(e.old_snapshot.item, e.group_item);
		}
		if (e.new_snapshot.item.is_valid()) {
			rs->canvas_item_set_parent(e.new_snapshot.item, e.group_item);
		}
	}
	rs->canvas_item_set_visible(overlay_item, true);
	// The page itself goes to a holder of its own, which stays hidden while the transition draws.
	if (!content_holder.is_valid()) {
		content_holder = rs->canvas_item_create();
		rs->canvas_item_set_parent(content_holder, p_view.get_canvas_item());
		rs->canvas_item_set_visible(content_holder, false);
	}
	p_view.painter.clear();
	p_view.paint_forced = true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Running

// The old state: the page without its named elements, and each named element, captured into the entries (the root first). False when two
// elements share a name (or one is called root): there is nothing to animate.
bool ViewTransitions::_capture_old(HtmlView &p_view) {
	LocalVector<Named> before;
	before_ok = _collect_named(p_view, before);
	entries.clear();
	Entry root;
	root.name = "root";
	root.is_root = true;
	const Vector2 view_size = p_view.get_size();
	const Vector2 scroll_before = p_view.document_scroll;
	if (before_ok) {
		root.has_old = true;
		root.old_viewport_rect = Rect2(Vector2(), view_size);
		_capture(p_view, before, -1, Rect2(Vector2(), view_size), root.old_snapshot);
		root.old_snapshot.rect = Rect2(Vector2(), view_size);
		entries.push_back(root);
		for (uint32_t i = 0; i < before.size(); i++) {
			Entry e;
			e.name = before[i].name;
			e.has_old = true;
			e.old_viewport_rect = Rect2(before[i].rect.position - scroll_before, before[i].rect.size);
			_capture(p_view, before, i, before[i].rect, e.old_snapshot);
			entries.push_back(e);
		}
	}
	return before_ok;
}

// What an update callback returned that says it is not done: a Signal to wait for, or the state a GDScript coroutine returns when it awaits
// (`func change(): await get_tree().create_timer(0.3).timeout ...`), which emits `completed`.
static bool awaitable_result(const Variant &p_result, Object *&r_object, StringName &r_signal) {
	if (p_result.get_type() == Variant::SIGNAL) {
		const Signal signal = p_result;
		r_object = signal.get_object();
		r_signal = signal.get_name();
		return r_object != nullptr;
	}
	if (p_result.get_type() == Variant::OBJECT) {
		Object *object = p_result;
		if (object && object->has_signal(SNAME("completed"))) {
			r_object = object;
			r_signal = SNAME("completed");
			return true;
		}
	}
	return false;
}

Ref<HtmlViewTransition> ViewTransitions::start(HtmlView &p_view, const Callable &p_update, const PackedStringArray &p_types) {
	if (queued) {
		_drop_queued(p_view, true); // a new transition skips the one that did not begin: its callback still runs, at the next frame
	}
	if (active) {
		_end(p_view, true, false); // A new transition skips the one that runs: it ends at once, in the state it is in. It updates next.
	}
	Ref<HtmlViewTransition> transition;
	transition.instantiate();
	transition->view_id = p_view.get_instance_id();
	for (const String &t : p_types) {
		if (!t.is_empty() && !transition->types.has(t)) {
			transition->types.push_back(t);
		}
	}
	if (update_running || p_view.dom.get_document_element() == INVALID_NODE) {
		// Called from its own update callback, or no document: the callback runs, nothing animates.
		if (p_update.is_valid()) {
			p_update.call();
		}
		transition->_mark_update_done();
		transition->_mark_finished(true);
		return transition;
	}
	// Nothing is captured yet. The transition is current from now on (and `:active-view-transition` matches), the old state is the page as it is at the
	// next frame, the callback runs after it was captured, and the new state is captured once the callback is done.
	current = transition;
	queued = true;
	queued_update = p_update;
	_sync_state(p_view);
	p_view.queue_update();
	return transition;
}

// The next frame of a transition that start() queued: the old state, the callback, then the new state.
void ViewTransitions::_begin_queued(HtmlView &p_view) {
	queued = false;
	Ref<HtmlViewTransition> transition = current;
	const Callable update = queued_update;
	queued_update = Callable();
	p_view.update_now();
	_capture_old(p_view);

	// The change. A callback that returns something to wait for (a coroutine that awaits, a Signal) keeps the page on the old state until it is
	// done: the new state is only captured then.
	update_running = true;
	Variant result;
	if (update.is_valid()) {
		result = update.call();
	}
	update_running = false;
	if (current != transition) {
		return; // the callback skipped it, or started another one that took over
	}
	Object *awaited = nullptr;
	StringName awaited_signal;
	if (before_ok && awaitable_result(result, awaited, awaited_signal)) {
		transition->pending_result = result;
		if (awaited->connect(awaited_signal, Callable(transition.ptr(), SNAME("_update_awaited")), Object::CONNECT_ONE_SHOT) == OK) {
			active = true;
			pending_update = true;
			pending_since = OS::get_singleton()->get_ticks_msec();
			_freeze(p_view);
			return;
		}
		transition->pending_result = Variant();
	}
	transition->_mark_update_done();
	_begin_animation(p_view, transition);
}

// A transition that has not begun is skipped (p_run_update: it is replaced or skipped by script, so its callback runs next frame; not when the page itself goes).
void ViewTransitions::_drop_queued(HtmlView &p_view, bool p_run_update) {
	queued = false;
	Ref<HtmlViewTransition> transition = current;
	const Callable update = queued_update;
	queued_update = Callable();
	current.unref();
	_sync_state(p_view);
	if (transition.is_null()) {
		return;
	}
	if (p_run_update && update.is_valid()) {
		Orphan o;
		o.transition = transition;
		o.update = update;
		orphans.push_back(o);
		p_view.queue_update();
	} else {
		transition->_mark_update_done();
		transition->_mark_finished(true);
	}
}

void ViewTransitions::_run_orphans(HtmlView &p_view) {
	while (!orphans.is_empty()) {
		const Orphan o = orphans[0];
		orphans.remove_at(0);
		const bool was_running = update_running;
		update_running = true; // a startViewTransition() from it just runs the callback
		o.update.call();
		update_running = was_running;
		o.transition->_mark_update_done();
		o.transition->_mark_finished(true);
	}
}

// The document element's view transition state (:active-view-transition, :active-view-transition-type()) follows the current transition.
void ViewTransitions::_sync_state(HtmlView &p_view) {
	const bool on = current.is_valid() && (queued || active || swapping) && !current->finished;
	p_view.dom.set_view_transition(on, on ? current->types : Vector<String>());
	p_view.queue_update();
}

void ViewTransitions::types_changed(HtmlView &p_view, HtmlViewTransition *p_transition) {
	if (current.ptr() == p_transition) {
		_sync_state(p_view);
	}
}

// The page stays as it was while the update callback is not done: the old images are drawn where the elements were, the page itself, which
// carries on changing, goes to a holder that is not shown.
void ViewTransitions::_freeze(HtmlView &p_view) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	if (!overlay_item.is_valid()) {
		overlay_item = rs->canvas_item_create();
		rs->canvas_item_set_parent(overlay_item, p_view.get_canvas_item());
	}
	rs->canvas_item_set_visible(overlay_item, true);
	for (Entry &e : entries) {
		if (e.old_snapshot.item.is_valid()) {
			rs->canvas_item_set_transform(e.old_snapshot.item, Transform2D(0.0f, e.old_viewport_rect.position));
			rs->material_set_param(e.old_snapshot.material, "opacity", 1.0f);
			rs->canvas_item_set_visible(e.old_snapshot.item, true);
		}
	}
	if (!content_holder.is_valid()) {
		content_holder = rs->canvas_item_create();
		rs->canvas_item_set_parent(content_holder, p_view.get_canvas_item());
		rs->canvas_item_set_visible(content_holder, false);
	}
	p_view.painter.clear();
	p_view.paint_forced = true;
	p_view.queue_update();
}

void ViewTransitions::update_finished(HtmlView &p_view, HtmlViewTransition *p_transition) {
	p_transition->_mark_update_done();
	if (!pending_update || current.ptr() != p_transition) {
		return; // skipped meanwhile: the page has its new state, nothing animates
	}
	pending_update = false;
	Ref<HtmlViewTransition> transition = current;
	p_view.update_now();
	_begin_animation(p_view, transition);
}

// The new state: captured, the pseudo-elements built, the animations on their way.
void ViewTransitions::_begin_animation(HtmlView &p_view, const Ref<HtmlViewTransition> &p_transition) {
	const Vector2 view_size = p_view.get_size();
	p_view.update_now();
	LocalVector<Named> after;
	const bool after_ok = before_ok && _collect_named(p_view, after);
	if (!after_ok) {
		// A name twice (or the document is gone): no transition, the page shows its new state.
		if (active) {
			_end(p_view, true, true);
			return;
		}
		for (Entry &e : entries) {
			_free_snapshot(e.old_snapshot);
			_free_snapshot(e.new_snapshot);
		}
		entries.clear();
		RenderingServer *rs = RenderingServer::get_singleton();
		if (rs && overlay_item.is_valid()) {
			rs->free_rid(overlay_item);
		}
		overlay_item = RID();
		current.unref();
		_sync_state(p_view);
		p_transition->_mark_finished(true);
		return;
	}
	const Vector2 scroll_after = p_view.document_scroll;
	{
		Entry &r = entries[0];
		r.has_new = true;
		r.new_viewport_rect = Rect2(Vector2(), view_size);
		_capture(p_view, after, -1, Rect2(Vector2(), view_size), r.new_snapshot);
		r.new_snapshot.rect = Rect2(Vector2(), view_size);
	}
	for (uint32_t i = 0; i < after.size(); i++) {
		Entry *found = nullptr;
		for (Entry &e : entries) {
			if (!e.is_root && e.name == after[i].name) {
				found = &e;
			}
		}
		if (!found) {
			Entry e;
			e.name = after[i].name;
			entries.push_back(e);
			found = &entries[entries.size() - 1];
		}
		found->has_new = true;
		found->new_viewport_rect = Rect2(after[i].rect.position - scroll_after, after[i].rect.size);
		_capture(p_view, after, i, after[i].rect, found->new_snapshot);
	}
	PackedStringArray names;
	for (const Entry &e : entries) {
		names.push_back(e.name);
	}
	p_transition->names = names;

	// The pseudo-elements: rules, tree, style, snapshots in place.
	current = p_transition;
	active = true;
	frames = 0;
	_install_sheet(p_view);
	_build_tree(p_view);
	for (Entry &e : entries) {
		_set_geometry(p_view, e);
	}
	_build_visuals(p_view);
	p_view.update_now();
	live_serial = p_view.display_list_serial;
	_sync_visuals(p_view);
	p_transition->_mark_ready();
}

// Dispatches `pageswap` or `pagereveal` at the document element: they do not bubble and cannot be cancelled, and carry the transition (or none).
void ViewTransitions::_dispatch_page_event(HtmlView &p_view, const char *p_type, const Ref<HtmlViewTransition> &p_transition) {
	const NodeId root = p_view.dom.get_document_element();
	if (root == INVALID_NODE) {
		return;
	}
	Ref<HtmlEvent> ev = p_view._new_event(p_type, root, false, false);
	ev->view_transition = p_transition;
	p_view.dispatch_event(ev, root);
}

// A page is about to replace the one the view shows.
void ViewTransitions::before_load(HtmlView &p_view, const String &p_html) {
	if (navigating) {
		return; // a page was already on its way: the old state stays the first page's, the one the player saw
	}
	if (queued) {
		_drop_queued(p_view, false); // the document the callback belongs to is going
	}
	if (active) {
		overlay_root = INVALID_NODE; // the page it added its elements to is going
		_end(p_view, true, false);
	}
	const bool loads_page = !p_html.is_empty() && p_html != p_view.html_source && !p_view.suppress_navigation_transition;
	// A reload and a hot reload are no navigation: no events. The new page's `pagereveal` is due once the old page is gone.
	reveal_due = false;
	struct DueOnExit {
		bool &flag;
		bool value;
		~DueOnExit() { flag = value; }
	} due_on_exit{ reveal_due, loads_page };
	if (!loads_page || p_view.dom.get_document_element() == INVALID_NODE || p_view.layout_tree.boxes.size() < 2) {
		return; // nothing to leave, or the same page again (a reload does not get a transition)
	}
	// The page is being left: `pageswap`, with the transition when the page opted in (its `types` first). A handler can change the page (give the
	// element that leaves a view-transition-name), add types, or skip the transition; the old state is captured after it.
	Ref<HtmlViewTransition> transition;
	if (p_view.style_engine.get_view_transition_navigation() && RenderingServer::get_singleton()) {
		transition.instantiate();
		transition->view_id = p_view.get_instance_id();
		transition->types = p_view.style_engine.get_view_transition_types();
		current = transition;
		swapping = true;
		_sync_state(p_view);
	}
	_dispatch_page_event(p_view, "pageswap", transition);
	swapping = false;
	if (transition.is_null()) {
		return;
	}
	if (current != transition || transition->is_finished()) {
		current.unref(); // a handler skipped it
		_sync_state(p_view);
		return;
	}
	p_view.update_now(); // what the handlers changed, and the types, are in the old state
	if (!_capture_old(p_view)) {
		entries.clear();
		current.unref();
		_sync_state(p_view);
		transition->_mark_finished(true);
		return;
	}
	active = true;
	pending_update = true;
	navigating = true;
	pending_since = OS::get_singleton()->get_ticks_msec();
	_freeze(p_view);
}

// The new page has had its first update.
void ViewTransitions::navigation_commit(HtmlView &p_view) {
	if (p_view.updating) {
		return;
	}
	if (p_view.dom.get_document_element() == INVALID_NODE || p_view.layout_tree.boxes.size() < 2) {
		return; // not laid out yet
	}
	if (!navigating || !pending_update) {
		if (reveal_due && !navigating) {
			reveal_due = false;
			_dispatch_page_event(p_view, "pagereveal", Ref<HtmlViewTransition>());
		}
		return;
	}
	navigating = false;
	reveal_due = false;
	Ref<HtmlViewTransition> transition = current;
	if (!p_view.style_engine.get_view_transition_navigation()) {
		_end(p_view, true, true); // the new page did not opt in: it shows at once
		_dispatch_page_event(p_view, "pagereveal", Ref<HtmlViewTransition>());
		return;
	}
	// The transition is the new page's now: its types are the ones this page names, and `pagereveal` can change them or skip it.
	transition->types = p_view.style_engine.get_view_transition_types();
	_sync_state(p_view);
	_dispatch_page_event(p_view, "pagereveal", transition);
	if (!active || current != transition) {
		return; // a handler skipped it: the page is showing
	}
	pending_update = false;
	transition->_mark_update_done();
	_begin_animation(p_view, transition);
	if (active && current == transition) {
		p_view.emit_signal(SNAME("view_transition_started"), transition);
	}
}

void ViewTransitions::tick(HtmlView &p_view) {
	_run_orphans(p_view);
	if (queued) {
		_begin_queued(p_view);
	}
	if (reveal_due && !navigating) {
		navigation_commit(p_view); // `pagereveal` of a page that did not replace one with a transition
	}
	if (!active) {
		return;
	}
	if (pending_update && navigating) {
		navigation_commit(p_view);
		if (pending_update && OS::get_singleton()->get_ticks_msec() - pending_since > 4000) {
			_end(p_view, true, true);
		}
		return;
	}
	if (pending_update) {
		// A callback that never completes would hold the page on the old state for good: browsers give up after four seconds.
		if (OS::get_singleton()->get_ticks_msec() - pending_since > 4000) {
			WARN_PRINT(html_author_message(p_view.get_base_path(), 0, 0, "view transition", "the update callback did not complete in four seconds, so the transition is skipped.", "Make the callback of start_view_transition() return, or await something that finishes."));
			_end(p_view, true, true);
		}
		return;
	}
	if (p_view.display_list_serial != live_serial) {
		live_serial = p_view.display_list_serial;
		_refresh_new(p_view);
		p_view.update_now(); // the groups' new geometry
	}
	_sync_visuals(p_view);
	frames++;
	if (frames < 2) {
		return;
	}
	for (const Entry &e : entries) {
		for (const NodeId n : { e.group, e.old_element, e.new_element }) {
			if (n != INVALID_NODE && p_view.dom.is_alive(n) && p_view.style_engine.node_has_running_animation(n)) {
				return;
			}
		}
	}
	_end(p_view, false, true);
}

void ViewTransitions::skip(HtmlView &p_view, HtmlViewTransition *p_transition) {
	if (queued && current.ptr() == p_transition) {
		_drop_queued(p_view, true); // it finishes after its callback has run, next frame
	} else if (swapping && current.ptr() == p_transition) {
		p_transition->_mark_finished(true); // before_load() sees it
	} else if (active && current.ptr() == p_transition) {
		_end(p_view, true, true);
	} else {
		p_transition->_mark_finished(true);
	}
}

void ViewTransitions::_end(HtmlView &p_view, bool p_skipped, bool p_repaint) {
	Ref<HtmlViewTransition> transition = current;
	RenderingServer *rs = RenderingServer::get_singleton();
	if (overlay_root != INVALID_NODE && p_view.dom.is_alive(overlay_root)) {
		p_view.notify_subtree_removed(overlay_root);
		p_view.dom.destroy_subtree(overlay_root);
	}
	overlay_root = INVALID_NODE;
	for (Entry &e : entries) {
		_free_snapshot(e.old_snapshot);
		_free_snapshot(e.new_snapshot);
		if (rs) {
			for (const RID &rid : { e.pair_item, e.pair_material, e.group_item }) {
				if (rid.is_valid()) {
					rs->free_rid(rid);
				}
			}
		}
	}
	entries.clear();
	if (rs) {
		if (backdrop_item.is_valid()) {
			rs->free_rid(backdrop_item);
		}
		if (overlay_item.is_valid()) {
			rs->free_rid(overlay_item);
		}
		if (content_holder.is_valid()) {
			rs->free_rid(content_holder);
		}
	}
	backdrop_item = RID();
	overlay_item = RID();
	content_holder = RID();
	active = false;
	current.unref();
	_sync_state(p_view);
	// The page draws itself again, under the view's own item.
	p_view.painter.clear();
	p_view.paint_forced = true;
	p_view.queue_update();
	if (p_repaint) {
		// Draw the page into the view's own item now: the holder and the page's items under it are gone, and left to the next
		// frame's update the frame this ends in would show nothing at all (task 231).
		p_view._update(false);
	}
	const bool was_pending = pending_update;
	pending_update = false;
	navigating = false;
	if (transition.is_valid()) {
		if (!was_pending) {
			transition->_mark_update_done();
		}
		transition->_mark_finished(p_skipped);
	}
}

void ViewTransitions::clear(HtmlView &p_view) {
	if (queued) {
		_drop_queued(p_view, false);
	}
	orphans.clear();
	if (active) {
		overlay_root = INVALID_NODE; // The DOM is gone with the document.
		_end(p_view, true, false);
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs) {
		for (RID *shader : { &over_shader, &pair_shader }) {
			if (shader->is_valid()) {
				rs->free_rid(*shader);
			}
			*shader = RID();
		}
	}
}
