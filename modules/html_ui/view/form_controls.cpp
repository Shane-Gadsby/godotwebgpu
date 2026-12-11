/**************************************************************************/
/*  form_controls.cpp                                                     */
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

// Native form controls for HtmlView: see form_controls.h.

#include "form_controls.h"

#include "html_view.h"

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/os/keyboard.h"
#include "core/os/os.h"
#include "scene/gui/popup_menu.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"
#include "servers/text/text_server.h"

namespace HtmlUI {

// ---------------------------------------------------------------------------------------------------------------------
// Small helpers

namespace {

const Color ACCENT = Color(0.0f, 0.4588f, 1.0f, 1.0f); // Chrome's default accent colour, #0075ff
const Color CONTROL_BORDER = Color(0.4627f, 0.4627f, 0.4627f, 1.0f); // #767676
const Color PLACEHOLDER_DEFAULT = Color(0.4588f, 0.4588f, 0.4588f, 1.0f); // #757575
const Color SELECTION_DEFAULT = Color(0.70f, 0.84f, 1.0f, 1.0f);
const float CARET_BLINK_HALF_PERIOD = 0.53f;
const float SELECT_ARROW_WIDTH = 18.0f;

struct Names {
	StringName input{ "input" }, textarea{ "textarea" }, select{ "select" }, option{ "option" }, optgroup{ "optgroup" }, progress{ "progress" }, meter{ "meter" };
	StringName button{ "button" }, form{ "form" }, label{ "label" };
	StringName type{ "type" }, value{ "value" }, checked{ "checked" }, name{ "name" }, disabled{ "disabled" }, readonly{ "readonly" };
	StringName min{ "min" }, max{ "max" }, step{ "step" }, maxlength{ "maxlength" }, placeholder{ "placeholder" }, selected{ "selected" };
	StringName for_attr{ "for" }, wrap{ "wrap" }, label_attr{ "label" }, low{ "low" }, high{ "high" }, optimum{ "optimum" }, form_attr{ "form" };
};
const Names &names() {
	static Names n;
	return n;
}

String attr_of(const Dom &p_dom, NodeId p_node, const StringName &p_name) {
	const String *v = p_dom.get_attribute(p_node, p_name);
	return v ? *v : String();
}

bool has_attr(const Dom &p_dom, NodeId p_node, const StringName &p_name) {
	return p_dom.has_attribute(p_node, p_name);
}

double number_attr(const Dom &p_dom, NodeId p_node, const StringName &p_name, double p_default) {
	const String *v = p_dom.get_attribute(p_node, p_name);
	if (!v) {
		return p_default;
	}
	const String s = v->strip_edges();
	if (!s.is_valid_float()) {
		return p_default;
	}
	return s.to_float();
}

String format_number(double p_value) {
	p_value = Math::snapped(p_value, 1e-9);
	if (Math::is_equal_approx(p_value, Math::round(p_value)) && Math::abs(p_value) < 1e15) {
		return itos((int64_t)Math::round(p_value));
	}
	String s = String::num(p_value, 9);
	if (s.contains(".")) {
		while (s.ends_with("0")) {
			s = s.substr(0, s.length() - 1);
		}
		if (s.ends_with(".")) {
			s = s.substr(0, s.length() - 1);
		}
	}
	return s;
}

String collapse_whitespace(const String &p_text) {
	String out;
	bool space = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0x0c) {
			space = true;
			continue;
		}
		if (space && !out.is_empty()) {
			out += " ";
		}
		space = false;
		out += String::chr(c);
	}
	return out;
}

bool is_combining(char32_t p_c) {
	return (p_c >= 0x0300 && p_c <= 0x036F) || (p_c >= 0x1AB0 && p_c <= 0x1AFF) || (p_c >= 0x20D0 && p_c <= 0x20FF) || p_c == 0x200D || (p_c >= 0xFE00 && p_c <= 0xFE0F) || (p_c >= 0x1F3FB && p_c <= 0x1F3FF);
}

// 0 white space, 1 word character, 2 punctuation.
int char_class(char32_t p_c) {
	if (p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\r' || p_c == 0xA0) {
		return 0;
	}
	if (p_c == '_' || (p_c >= '0' && p_c <= '9') || (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || p_c >= 0x80) {
		return 1;
	}
	return 2;
}

PaintOp make_box(BoxId p_box, const Rect2 &p_rect, float p_radius, const Color &p_fill, float p_border_width = 0.0f, const Color &p_border = Color()) {
	PaintOp op;
	op.type = PAINT_BOX;
	op.box = p_box;
	op.shape.rect = p_rect;
	const float r = MIN(p_radius, MIN(p_rect.size.x, p_rect.size.y) * 0.5f);
	for (int i = 0; i < 4; i++) {
		op.shape.radii[i] = Vector2(r, r);
		if (p_border_width > 0.0f) {
			op.border_widths[i] = p_border_width;
			op.border_colors[i] = p_border;
			op.border_styles[i] = BORDER_SOLID;
		}
	}
	op.color = p_fill;
	return op;
}

void push_clip_op(Vector<PaintOp> &r_ops, BoxId p_box, const Rect2 &p_rect) {
	PaintOp op;
	op.type = PAINT_PUSH_CLIP;
	op.box = p_box;
	op.shape.rect = p_rect;
	r_ops.push_back(op);
}

void pop_clip_op(Vector<PaintOp> &r_ops) {
	PaintOp op;
	op.type = PAINT_POP_CLIP;
	r_ops.push_back(op);
}

// A line segment with round caps, drawn as a rotated capsule in its own layer (strokes of check marks and chevrons).
void add_segment(Vector<PaintOp> &r_ops, BoxId p_box, const Vector2 &p_from, const Vector2 &p_to, float p_width, const Color &p_color) {
	const Vector2 d = p_to - p_from;
	const float len = d.length();
	PaintOp layer;
	layer.type = PAINT_PUSH_LAYER;
	layer.box = p_box;
	layer.opacity = 1.0f;
	layer.transform = Transform2D(d.angle(), (p_from + p_to) * 0.5f);
	r_ops.push_back(layer);
	r_ops.push_back(make_box(p_box, Rect2(-len * 0.5f - p_width * 0.5f, -p_width * 0.5f, len + p_width, p_width), p_width * 0.5f, p_color));
	PaintOp pop;
	pop.type = PAINT_POP_LAYER;
	r_ops.push_back(pop);
}

// The OS clipboard through the DisplayServer; where the platform has none (headless), a process-wide stand-in so copy and
// paste still work between fields.
String &fallback_clipboard() {
	static String text;
	return text;
}

void clipboard_write(const String &p_text) {
	DisplayServer *ds = DisplayServer::get_singleton();
	if (ds && ds->has_feature(DisplayServerEnums::FEATURE_CLIPBOARD)) {
		ds->clipboard_set(p_text);
	} else {
		fallback_clipboard() = p_text;
	}
}

String clipboard_read() {
	DisplayServer *ds = DisplayServer::get_singleton();
	if (ds && ds->has_feature(DisplayServerEnums::FEATURE_CLIPBOARD)) {
		return ds->clipboard_get();
	}
	return fallback_clipboard();
}

bool is_disabled(const Dom &p_dom, NodeId p_node) {
	return (p_dom.get(p_node).state & STATE_DISABLED) || p_dom.has_attribute(p_node, names().disabled);
}

// Writes an attribute without marking style or layout dirty: only the paint changes (a typed value, a range thumb).
void write_attr_quiet(HtmlView &p_view, Dom &p_dom, NodeId p_node, const StringName &p_name, const String &p_value) {
	Node &node = p_dom.get_mut(p_node);
	for (Attribute &a : node.attributes) {
		if (a.name == p_name) {
			if (a.value == p_value) {
				return;
			}
			a.value = p_value;
			a.span = SourceSpan();
			a.value_span = SourceSpan();
			p_dom.mark_dirty(p_node, DIRTY_PAINT);
			p_view.queue_update();
			return;
		}
	}
	p_dom.set_attribute(p_node, p_name, p_value);
	p_view.queue_update();
}

// HTML Standard 4.10.5.1.13: the range input's sanitised value (min, max, step and the default at the midpoint).
struct RangeParams {
	double min = 0.0, max = 100.0, step = 1.0;
	bool any = false;
};

RangeParams range_params(const Dom &p_dom, NodeId p_node) {
	RangeParams p;
	p.min = number_attr(p_dom, p_node, names().min, 0.0);
	p.max = number_attr(p_dom, p_node, names().max, 100.0);
	if (p.max < p.min) {
		p.max = p.min;
	}
	const String step = attr_of(p_dom, p_node, names().step).strip_edges().to_lower();
	if (step == "any") {
		p.any = true;
	} else if (step.is_valid_float() && step.to_float() > 0.0) {
		p.step = step.to_float();
	}
	return p;
}

double range_snap(const RangeParams &p_params, double p_value) {
	double v = CLAMP(p_value, p_params.min, p_params.max);
	if (!p_params.any) {
		v = p_params.min + Math::round((v - p_params.min) / p_params.step) * p_params.step;
		if (v > p_params.max) {
			v -= p_params.step; // The largest value allowed by the step that is not above max.
		}
		v = MAX(v, p_params.min);
	}
	return v;
}

double range_value(const Dom &p_dom, NodeId p_node) {
	const RangeParams p = range_params(p_dom, p_node);
	double v = p.min + (p.max - p.min) / 2.0;
	const String *s = p_dom.get_attribute(p_node, names().value);
	if (s && s->strip_edges().is_valid_float()) {
		v = s->strip_edges().to_float();
	}
	return range_snap(p, v);
}

NodeId first_text_child(const Dom &p_dom, NodeId p_node, bool &r_only) {
	NodeId found = INVALID_NODE;
	int count = 0;
	for (NodeId c = p_dom.get(p_node).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		count++;
		if (p_dom.get(c).type == NODE_TEXT && found == INVALID_NODE) {
			found = c;
		}
	}
	r_only = count == 1 && found != INVALID_NODE;
	return found;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// The select popup's Godot-side glue: signals need an Object.

class FormPopupHelper : public Object {
	GDCLASS(FormPopupHelper, Object);

	FormControls *owner = nullptr;
	ObjectID view_id;
	NodeId node = INVALID_NODE;
	uint32_t generation = 0;
	LocalVector<NodeId> options;

	void _chosen(int p_id) {
		HtmlView *view = Object::cast_to<HtmlView>(ObjectDB::get_instance(view_id));
		if (!view || !owner || p_id < 0 || p_id >= (int)options.size()) {
			return;
		}
		Dom &dom = view->get_dom();
		if (!dom.is_alive(node, generation) || !dom.is_alive(options[p_id])) {
			return;
		}
		owner->select_option(*view, node, options[p_id], true);
		view->queue_update();
	}

	void _hidden() {
		if (owner) {
			owner->_close_popup();
		}
	}

	void _free_self() { memdelete(this); }

protected:
	static void _bind_methods() {}

public:
	void setup(FormControls *p_owner, HtmlView *p_view, NodeId p_node, uint32_t p_generation, const LocalVector<NodeId> &p_options) {
		owner = p_owner;
		view_id = p_view->get_instance_id();
		node = p_node;
		generation = p_generation;
		options = p_options;
	}
	void attach(PopupMenu *p_popup) {
		p_popup->connect("id_pressed", callable_mp(this, &FormPopupHelper::_chosen));
		p_popup->connect("popup_hide", callable_mp(this, &FormPopupHelper::_hidden), CONNECT_DEFERRED);
	}
	void release() {
		owner = nullptr;
		callable_mp(this, &FormPopupHelper::_free_self).call_deferred();
	}
};

// ---------------------------------------------------------------------------------------------------------------------
// Classification

FormControls::Kind FormControls::kind_of(const Dom &p_dom, NodeId p_node) {
	if (p_node == INVALID_NODE || !p_dom.is_alive(p_node) || p_dom.get(p_node).type != NODE_ELEMENT) {
		return KIND_NONE;
	}
	const StringName &tag = p_dom.get(p_node).tag;
	const Names &n = names();
	if (tag == n.input) {
		const String *t = p_dom.get_attribute(p_node, n.type);
		const String type = t ? t->strip_edges().to_lower() : String();
		if (type.is_empty() || type == "text" || type == "password" || type == "number" || type == "email" || type == "search" || type == "url" || type == "tel") {
			return KIND_TEXT;
		}
		if (type == "checkbox") {
			return KIND_CHECKBOX;
		}
		if (type == "radio") {
			return KIND_RADIO;
		}
		if (type == "range") {
			return KIND_RANGE;
		}
		if (type == "button" || type == "submit" || type == "reset") {
			return KIND_BUTTON;
		}
		return KIND_NONE;
	}
	if (tag == n.textarea) {
		return KIND_TEXTAREA;
	}
	if (tag == n.select) {
		return KIND_SELECT;
	}
	if (tag == n.progress) {
		return KIND_PROGRESS;
	}
	if (tag == n.meter) {
		return KIND_METER;
	}
	return KIND_NONE;
}

bool FormControls::is_text_field(const Dom &p_dom, NodeId p_node) {
	const Kind k = kind_of(p_dom, p_node);
	return k == KIND_TEXT || k == KIND_TEXTAREA;
}

// HTML Standard 4.10.2: labelable elements (button, input unless hidden, meter, output, progress, select, textarea).
bool FormControls::is_labelable(const Dom &p_dom, NodeId p_node) {
	if (p_node == INVALID_NODE || !p_dom.is_alive(p_node) || p_dom.get(p_node).type != NODE_ELEMENT) {
		return false;
	}
	const StringName &tag = p_dom.get(p_node).tag;
	const Names &n = names();
	if (tag == n.input) {
		return attr_of(p_dom, p_node, n.type).strip_edges().to_lower() != "hidden";
	}
	return tag == n.button || tag == n.meter || tag == n.progress || tag == n.select || tag == n.textarea || tag == StringName("output");
}

NodeId FormControls::find_form(const Dom &p_dom, NodeId p_node) {
	if (const String *id = p_dom.get_attribute(p_node, names().form_attr)) {
		NodeId f = const_cast<Dom &>(p_dom).get_element_by_id(StringName(*id));
		if (f != INVALID_NODE && p_dom.get(f).tag == names().form) {
			return f;
		}
		return INVALID_NODE;
	}
	for (NodeId f = p_dom.get(p_node).parent; f != INVALID_NODE; f = p_dom.get(f).parent) {
		if (p_dom.get(f).type == NODE_ELEMENT && p_dom.get(f).tag == names().form) {
			return f;
		}
	}
	return INVALID_NODE;
}

// ---------------------------------------------------------------------------------------------------------------------
// State and values

FormControls::~FormControls() {
	_close_popup();
}

void FormControls::clear() {
	states.clear();
	_close_popup();
}

void FormControls::_close_popup() {
	if (popup_id.is_valid()) {
		Object *o = ObjectDB::get_instance(popup_id);
		popup_id = ObjectID();
		if (PopupMenu *pm = Object::cast_to<PopupMenu>(o)) {
			pm->queue_free();
		}
	}
	if (popup_helper_id.is_valid()) {
		FormPopupHelper *h = Object::cast_to<FormPopupHelper>(ObjectDB::get_instance(popup_helper_id));
		popup_helper_id = ObjectID();
		if (h) {
			h->release();
		}
	}
}

FormControls::State &FormControls::_state(const Dom &p_dom, NodeId p_node) {
	State *s = states.getptr(p_node);
	if (s && s->generation != p_dom.get(p_node).generation) {
		states.erase(p_node);
		s = nullptr;
	}
	if (!s) {
		State fresh;
		fresh.generation = p_dom.get(p_node).generation;
		states[p_node] = fresh;
		s = states.getptr(p_node);
	}
	if (!s->initialised) {
		s->initialised = true;
		if (is_text_field(p_dom, p_node)) {
			s->caret = s->anchor = _get_text_value(p_dom, p_node).length();
		}
	}
	return *s;
}

const FormControls::State *FormControls::_find_state(const Dom &p_dom, NodeId p_node) const {
	const State *s = states.getptr(p_node);
	if (!s || s->generation != p_dom.get(p_node).generation) {
		return nullptr;
	}
	return s;
}

String FormControls::_get_text_value(const Dom &p_dom, NodeId p_node) const {
	if (p_dom.get(p_node).tag == names().textarea) {
		return p_dom.get_text_content(p_node);
	}
	return attr_of(p_dom, p_node, names().value);
}

void FormControls::_write_text_value(HtmlView &p_view, NodeId p_node, const String &p_value) {
	Dom &dom = p_view.dom;
	const bool was_empty = _get_text_value(dom, p_node).is_empty();
	const bool toggles = was_empty != p_value.is_empty(); // :placeholder-shown depends on it: restyle.
	if (dom.get(p_node).tag == names().textarea) {
		bool only = false;
		const NodeId text = first_text_child(dom, p_node, only);
		if (only && !toggles) {
			dom.get_mut(text).text = p_value;
			dom.mark_dirty(p_node, DIRTY_PAINT);
		} else {
			dom.set_text_content(p_node, p_value);
		}
	} else if (toggles) {
		dom.set_attribute(p_node, names().value, p_value);
	} else {
		write_attr_quiet(p_view, dom, p_node, names().value, p_value);
	}
	p_view.queue_update();
}

String FormControls::_display_string(const Dom &p_dom, NodeId p_node, const String &p_value) {
	if (p_dom.get(p_node).tag == names().input && attr_of(p_dom, p_node, names().type).strip_edges().to_lower() == "password") {
		String s;
		for (int i = 0; i < p_value.length(); i++) {
			s += String::chr(0x2022);
		}
		return s;
	}
	return p_value;
}

void FormControls::_touch(HtmlView &p_view, NodeId p_node) {
	p_view.dom.mark_dirty(p_node, DIRTY_PAINT);
	p_view.queue_update();
}

String FormControls::get_value(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	if (!dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT) {
		return String();
	}
	if (dom.get(p_node).tag == names().option) {
		return option_value(dom, p_node);
	}
	switch (kind_of(dom, p_node)) {
		case KIND_TEXT:
		case KIND_TEXTAREA:
			return _get_text_value(dom, p_node);
		case KIND_RANGE:
			return format_number(range_value(dom, p_node));
		case KIND_CHECKBOX:
		case KIND_RADIO: {
			const String *v = dom.get_attribute(p_node, names().value);
			return v ? *v : String("on");
		}
		case KIND_SELECT: {
			const NodeId o = selected_option(dom, p_node);
			return o == INVALID_NODE ? String() : option_value(dom, o);
		}
		default:
			return attr_of(dom, p_node, names().value);
	}
}

void FormControls::set_value(HtmlView &p_view, NodeId p_node, const String &p_value) {
	Dom &dom = p_view.dom;
	if (!dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT) {
		return;
	}
	switch (kind_of(dom, p_node)) {
		case KIND_TEXT:
		case KIND_TEXTAREA: {
			String v = p_value;
			if (dom.get(p_node).tag != names().textarea) {
				v = v.replace("\r\n", " ").replace("\n", " ").replace("\r", " ");
			} else {
				v = v.replace("\r\n", "\n").replace("\r", "\n");
			}
			_write_text_value(p_view, p_node, v);
			State &st = _state(dom, p_node);
			st.caret = st.anchor = v.length();
			st.want_scroll = true;
			st.undo.clear();
			st.redo.clear();
			_touch(p_view, p_node);
		} break;
		case KIND_RANGE: {
			const RangeParams p = range_params(dom, p_node);
			const String s = p_value.strip_edges();
			const double v = s.is_valid_float() ? s.to_float() : p.min + (p.max - p.min) / 2.0;
			write_attr_quiet(p_view, dom, p_node, names().value, format_number(range_snap(p, v)));
			_touch(p_view, p_node);
		} break;
		case KIND_SELECT: {
			LocalVector<NodeId> options;
			collect_options(dom, p_node, options);
			for (NodeId o : options) {
				if (option_value(dom, o) == p_value) {
					select_option(p_view, p_node, o, false);
					break;
				}
			}
		} break;
		default:
			dom.set_attribute(p_node, names().value, p_value);
			p_view.note_node_changed(p_node);
			break;
	}
}

bool FormControls::get_checked(HtmlView &p_view, NodeId p_node) const {
	const Dom &dom = p_view.dom;
	if (!dom.is_alive(p_node)) {
		return false;
	}
	return (dom.get(p_node).state & STATE_CHECKED) != 0;
}

void FormControls::set_checked(HtmlView &p_view, NodeId p_node, bool p_checked) {
	Dom &dom = p_view.dom;
	const Kind k = kind_of(dom, p_node);
	if (k == KIND_RADIO && p_checked) {
		check_radio(p_view, p_node);
	} else if (k == KIND_CHECKBOX || k == KIND_RADIO) {
		p_view._set_checked(p_node, p_checked);
	}
	p_view.queue_update();
}

void FormControls::check_radio(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	const String group = attr_of(dom, p_node, names().name);
	if (!group.is_empty()) {
		const NodeId form = find_form(dom, p_node);
		for (NodeId o = dom.next_in_tree_order(dom.get_document(), dom.get_document()); o != INVALID_NODE; o = dom.next_in_tree_order(o, dom.get_document())) {
			if (o != p_node && kind_of(dom, o) == KIND_RADIO && attr_of(dom, o, names().name) == group && find_form(dom, o) == form && (dom.get(o).state & STATE_CHECKED)) {
				p_view._set_checked(o, false);
			}
		}
	}
	p_view._set_checked(p_node, true);
}

// ---- <select> ----

void FormControls::collect_options(const Dom &p_dom, NodeId p_select, LocalVector<NodeId> &r_options) {
	for (NodeId n = p_dom.next_in_tree_order(p_select, p_select); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, p_select)) {
		if (p_dom.get(n).type == NODE_ELEMENT && p_dom.get(n).tag == names().option) {
			r_options.push_back(n);
		}
	}
}

NodeId FormControls::selected_option(const Dom &p_dom, NodeId p_select) {
	LocalVector<NodeId> options;
	collect_options(p_dom, p_select, options);
	NodeId selected = INVALID_NODE;
	for (NodeId o : options) {
		if (p_dom.has_attribute(o, names().selected)) {
			selected = o; // With several `selected`, the last one wins (a select without `multiple`).
		}
	}
	if (selected != INVALID_NODE) {
		return selected;
	}
	for (NodeId o : options) {
		if (!p_dom.has_attribute(o, names().disabled)) {
			return o;
		}
	}
	return options.is_empty() ? INVALID_NODE : options[0];
}

String FormControls::option_value(const Dom &p_dom, NodeId p_option) {
	if (const String *v = p_dom.get_attribute(p_option, names().value)) {
		return *v;
	}
	return collapse_whitespace(p_dom.get_text_content(p_option));
}

String FormControls::option_label(const Dom &p_dom, NodeId p_option) {
	const String l = p_dom.get_display_attribute(p_option, names().label_attr); // localisation
	if (!l.is_empty()) {
		return l;
	}
	return collapse_whitespace(p_dom.get_display_text_content(p_option));
}

bool FormControls::select_option(HtmlView &p_view, NodeId p_select, NodeId p_option, bool p_fire) {
	Dom &dom = p_view.dom;
	if (kind_of(dom, p_select) != KIND_SELECT || !dom.is_alive(p_option)) {
		return false;
	}
	const NodeId before = selected_option(dom, p_select);
	LocalVector<NodeId> options;
	collect_options(dom, p_select, options);
	bool found = false;
	for (NodeId o : options) {
		if (o == p_option) {
			found = true;
		}
	}
	if (!found) {
		return false;
	}
	for (NodeId o : options) {
		if (o == p_option) {
			dom.set_attribute(o, names().selected, String());
		} else if (dom.has_attribute(o, names().selected)) {
			dom.remove_attribute(o, names().selected);
		}
	}
	_touch(p_view, p_select);
	if (before != p_option && p_fire) {
		p_view._fire("input", p_select, true, false);
		p_view._fire("change", p_select, true, false);
	}
	return before != p_option;
}

// ---------------------------------------------------------------------------------------------------------------------
// Text geometry (from the last prepare())

int FormControls::_line_of(const State &p_state, int p_index) const {
	int line = 0;
	for (int i = 0; i < p_state.lines.size(); i++) {
		if (p_state.lines[i].start <= p_index) {
			line = i;
		}
	}
	return line;
}

float FormControls::_x_of(const State &p_state, int p_index) const {
	if (p_state.lines.is_empty()) {
		return p_state.content.position.x;
	}
	const Line &l = p_state.lines[_line_of(p_state, p_index)];
	if (!l.rid.is_valid()) {
		return l.x;
	}
	const CaretInfo ci = TS->shaped_text_get_carets(l.rid, CLAMP(p_index, l.start, l.end));
	return l.x + ci.l_caret.position.x;
}

// The index in the displayed string nearest to a point in layout space.
int FormControls::_index_at(const State &p_state, const Vector2 &p_pos) const {
	if (p_state.lines.is_empty()) {
		return 0;
	}
	int li = 0;
	if (p_state.lines.size() > 1 && p_state.line_height > 0.0f) {
		li = CLAMP((int)Math::floor((p_pos.y - p_state.lines[0].top) / p_state.line_height), 0, p_state.lines.size() - 1);
	}
	const Line &l = p_state.lines[li];
	if (!l.rid.is_valid()) {
		return l.start;
	}
	int idx = (int)TS->shaped_text_hit_test_position(l.rid, p_pos.x - l.x);
	idx = CLAMP(idx, l.start, l.end);
	// The caret does not sit after a line's hard break or its wrap point: that is the next line's start.
	if (li + 1 < p_state.lines.size() && idx >= l.end && l.end > l.start) {
		idx = l.end - 1;
	}
	return idx;
}

int FormControls::_move_horizontal(const Dom &p_dom, NodeId p_node, const String &p_value, int p_from, bool p_forward, bool p_word) const {
	const int len = p_value.length();
	int i = CLAMP(p_from, 0, len);
	if (!p_word) {
		if (p_forward) {
			if (i < len) {
				i++;
				while (i < len && is_combining(p_value[i])) {
					i++;
				}
			}
		} else if (i > 0) {
			i--;
			while (i > 0 && is_combining(p_value[i])) {
				i--;
			}
		}
		return i;
	}
	if (p_forward) {
		while (i < len && char_class(p_value[i]) == 0) {
			i++;
		}
		if (i < len) {
			const int c = char_class(p_value[i]);
			while (i < len && char_class(p_value[i]) == c) {
				i++;
			}
		}
	} else {
		while (i > 0 && char_class(p_value[i - 1]) == 0) {
			i--;
		}
		if (i > 0) {
			const int c = char_class(p_value[i - 1]);
			while (i > 0 && char_class(p_value[i - 1]) == c) {
				i--;
			}
		}
	}
	return i;
}

void FormControls::_set_caret(HtmlView &p_view, NodeId p_node, State &p_state, int p_caret, bool p_extend) {
	const int len = _get_text_value(p_view.dom, p_node).length();
	p_state.caret = CLAMP(p_caret, 0, len);
	if (!p_extend) {
		p_state.anchor = p_state.caret;
	}
	p_state.anchor = CLAMP(p_state.anchor, 0, len);
	p_state.want_scroll = true;
	p_state.blink = 0.0;
	p_state.caret_on = true;
	_touch(p_view, p_node);
	_update_ime_position(p_view, p_node, p_state);
}

// ---------------------------------------------------------------------------------------------------------------------
// Editing

// Replaces [p_from, p_to) of the value with p_insert, honouring readonly, maxlength and the field's character rules.
bool FormControls::_replace_range(HtmlView &p_view, NodeId p_node, State &p_state, int p_from, int p_to, const String &p_insert, bool p_fire) {
	Dom &dom = p_view.dom;
	if (is_disabled(dom, p_node) || has_attr(dom, p_node, names().readonly)) {
		return false;
	}
	const bool multiline = dom.get(p_node).tag == names().textarea;
	const String value = _get_text_value(dom, p_node);
	p_from = CLAMP(p_from, 0, value.length());
	p_to = CLAMP(p_to, p_from, value.length());

	String ins = p_insert.replace("\r\n", "\n").replace("\r", "\n");
	if (!multiline) {
		ins = ins.replace("\n", " ");
		if (attr_of(dom, p_node, names().type).strip_edges().to_lower() == "number") {
			String f;
			for (int i = 0; i < ins.length(); i++) {
				const char32_t c = ins[i];
				if ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.' || c == 'e' || c == 'E') {
					f += String::chr(c);
				}
			}
			ins = f;
		}
	}
	// maxlength counts UTF-16 code units in HTML; code points are the same for everything outside the astral planes.
	const String *ml = dom.get_attribute(p_node, names().maxlength);
	if (ml && ml->strip_edges().is_valid_int() && ml->strip_edges().to_int() >= 0) {
		const int room = MAX(0, (int)ml->strip_edges().to_int() - (value.length() - (p_to - p_from)));
		if (ins.length() > room) {
			ins = ins.substr(0, room);
		}
	}
	if (ins.is_empty() && p_from == p_to) {
		return false;
	}
	const String nv = value.substr(0, p_from) + ins + value.substr(p_to);
	// Undo history: a run of single characters typed one after the other is one step.
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	const bool typing = ins.length() == 1 && p_from == p_to;
	if (!(typing && p_state.last_edit_typing && now - p_state.last_edit_ms < 1000 && p_state.last_edit_caret == p_from)) {
		State::Snapshot snap;
		snap.value = value;
		snap.caret = p_state.caret;
		p_state.undo.push_back(snap);
		if (p_state.undo.size() > 100) {
			p_state.undo.remove_at(0);
		}
	}
	p_state.redo.clear();
	p_state.last_edit_typing = typing;
	p_state.last_edit_ms = now;
	p_state.last_edit_caret = p_from + ins.length();
	_write_text_value(p_view, p_node, nv);
	p_state.caret = p_state.anchor = p_from + ins.length();
	p_state.want_scroll = true;
	p_state.preferred_x = -1.0f;
	p_state.blink = 0.0;
	p_state.caret_on = true;
	_touch(p_view, p_node);
	_update_ime_position(p_view, p_node, p_state);
	if (p_fire) {
		p_view._fire("input", p_node, true, false);
	}
	return true;
}

void FormControls::_commit_change(HtmlView &p_view, NodeId p_node) {
	const String v = _get_text_value(p_view.dom, p_node);
	if (v != p_view.focus_value) {
		p_view.focus_value = v;
		p_view._fire("change", p_node, true, false);
	}
}

void FormControls::_submit_implicitly(HtmlView &p_view, NodeId p_node) {
	// HTML Standard 4.10.21.2: Enter in a text field clicks the form's default button; with none, it submits when the
	// form has only one field that blocks implicit submission.
	Dom &dom = p_view.dom;
	const NodeId form = find_form(dom, p_node);
	if (form == INVALID_NODE) {
		return;
	}
	NodeId submit = INVALID_NODE;
	int blockers = 0;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type != NODE_ELEMENT || find_form(dom, n) != form) {
			continue;
		}
		const Kind k = kind_of(dom, n);
		if (k == KIND_TEXT) {
			blockers++;
		}
		if (submit == INVALID_NODE) {
			if (dom.get(n).tag == names().button) {
				const String t = attr_of(dom, n, names().type).strip_edges().to_lower();
				if (t.is_empty() || t == "submit") {
					submit = n;
				}
			} else if (k == KIND_BUTTON && attr_of(dom, n, names().type).strip_edges().to_lower() == "submit") {
				submit = n;
			}
		}
	}
	if (submit != INVALID_NODE) {
		if (!is_disabled(dom, submit)) {
			p_view.click_node(submit);
		}
	} else if (blockers <= 1) {
		p_view._fire("submit", form, true, true);
	}
}

bool FormControls::_text_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event) {
	Dom &dom = p_view.dom;
	State &st = _state(dom, p_node);
	const bool multiline = dom.get(p_node).tag == names().textarea;
	const bool readonly = has_attr(dom, p_node, names().readonly);
	const bool password = !multiline && attr_of(dom, p_node, names().type).strip_edges().to_lower() == "password";
	const String value = _get_text_value(dom, p_node);
	const int len = value.length();
	st.caret = CLAMP(st.caret, 0, len);
	st.anchor = CLAMP(st.anchor, 0, len);
	const int lo = MIN(st.caret, st.anchor);
	const int hi = MAX(st.caret, st.anchor);
	const bool shift = p_event->is_shift_pressed();
	const bool ctrl = p_event->is_command_or_control_pressed();
	const bool alt = p_event->is_alt_pressed();
	const Key kc = p_event->get_keycode();

	switch (kc) {
		case Key::LEFT:
		case Key::RIGHT: {
			const bool fwd = kc == Key::RIGHT;
			if (!shift && lo != hi && !ctrl) {
				_set_caret(p_view, p_node, st, fwd ? hi : lo, false);
			} else {
				_set_caret(p_view, p_node, st, _move_horizontal(dom, p_node, value, st.caret, fwd, ctrl || alt), shift);
			}
			st.preferred_x = -1.0f;
			return true;
		}
		case Key::UP:
		case Key::DOWN: {
			const bool down = kc == Key::DOWN;
			if (!multiline) {
				if (attr_of(dom, p_node, names().type).strip_edges().to_lower() == "number" && !shift) {
					return _number_step_key(p_view, p_node, st, down ? -1 : 1);
				}
				_set_caret(p_view, p_node, st, down ? len : 0, shift);
				return true;
			}
			if (st.lines.is_empty()) {
				// No shaping (no font): move by logical lines, keeping the column.
				int ls = st.caret;
				while (ls > 0 && value[ls - 1] != '\n') {
					ls--;
				}
				const int col = st.caret - ls;
				int to = len;
				if (down) {
					int le = st.caret;
					while (le < len && value[le] != '\n') {
						le++;
					}
					if (le < len) {
						int ne = le + 1;
						while (ne < len && value[ne] != '\n') {
							ne++;
						}
						to = MIN(le + 1 + col, ne);
					}
				} else if (ls > 0) {
					int ps = ls - 1;
					while (ps > 0 && value[ps - 1] != '\n') {
						ps--;
					}
					to = MIN(ps + col, ls - 1);
				} else {
					to = 0;
				}
				_set_caret(p_view, p_node, st, to, shift);
				return true;
			}
			const int li = _line_of(st, st.caret);
			const int target = li + (down ? 1 : -1);
			if (target < 0) {
				_set_caret(p_view, p_node, st, 0, shift);
			} else if (target >= st.lines.size()) {
				_set_caret(p_view, p_node, st, len, shift);
			} else {
				const float x = st.preferred_x >= 0.0f ? st.preferred_x : _x_of(st, st.caret);
				const Line &l = st.lines[target];
				const int idx = _index_at(st, Vector2(x, l.top + st.line_height * 0.5f));
				const float keep = x;
				_set_caret(p_view, p_node, st, idx, shift);
				st.preferred_x = keep;
			}
			return true;
		}
		case Key::HOME:
		case Key::END: {
			const bool end = kc == Key::END;
			int target = end ? len : 0;
			if (multiline && !ctrl && st.lines.is_empty()) {
				// No shaping: the logical line.
				int s = st.caret, e = st.caret;
				while (s > 0 && value[s - 1] != '\n') {
					s--;
				}
				while (e < len && value[e] != '\n') {
					e++;
				}
				target = end ? e : s;
			} else if (multiline && !ctrl) {
				const Line &l = st.lines[_line_of(st, st.caret)];
				target = end ? l.end : l.start;
				if (end && target > l.start && target <= len && target > 0 && st.shown.length() >= target && st.shown[target - 1] == '\n') {
					target--;
				}
				target = CLAMP(target, 0, len);
			}
			_set_caret(p_view, p_node, st, target, shift);
			st.preferred_x = -1.0f;
			return true;
		}
		case Key::PAGEUP:
		case Key::PAGEDOWN: {
			if (!multiline || st.lines.is_empty() || st.line_height <= 0.0f) {
				_set_caret(p_view, p_node, st, kc == Key::PAGEUP ? 0 : len, shift);
				return true;
			}
			const int page = MAX(1, (int)(st.content.size.y / st.line_height) - 1);
			const int li = CLAMP(_line_of(st, st.caret) + (kc == Key::PAGEDOWN ? page : -page), 0, st.lines.size() - 1);
			const float x = st.preferred_x >= 0.0f ? st.preferred_x : _x_of(st, st.caret);
			const int idx = _index_at(st, Vector2(x, st.lines[li].top + st.line_height * 0.5f));
			_set_caret(p_view, p_node, st, idx, shift);
			st.preferred_x = x;
			return true;
		}
		case Key::BACKSPACE:
		case Key::KEY_DELETE: {
			if (readonly) {
				return true;
			}
			if (lo != hi) {
				_replace_range(p_view, p_node, st, lo, hi, String(), true);
			} else if (kc == Key::BACKSPACE) {
				const int from = _move_horizontal(dom, p_node, value, st.caret, false, ctrl);
				_replace_range(p_view, p_node, st, from, st.caret, String(), true);
			} else {
				const int to = _move_horizontal(dom, p_node, value, st.caret, true, ctrl);
				_replace_range(p_view, p_node, st, st.caret, to, String(), true);
			}
			return true;
		}
		case Key::ENTER:
		case Key::KP_ENTER: {
			if (multiline) {
				if (!readonly) {
					_replace_range(p_view, p_node, st, lo, hi, "\n", true);
				}
			} else {
				_commit_change(p_view, p_node);
				_submit_implicitly(p_view, p_node);
			}
			return true;
		}
		case Key::A:
			if (ctrl) {
				st.anchor = 0;
				_set_caret(p_view, p_node, st, len, true);
				return true;
			}
			break;
		case Key::C:
		case Key::X:
		case Key::INSERT:
			if (kc == Key::INSERT ? (ctrl && !shift) : ctrl) {
				if (!password && lo != hi) {
					clipboard_write(value.substr(lo, hi - lo));
				}
				if (kc == Key::X && !password && !readonly && lo != hi) {
					_replace_range(p_view, p_node, st, lo, hi, String(), true);
				}
				return true;
			}
			if (kc == Key::INSERT && shift) {
				if (!readonly) {
					_replace_range(p_view, p_node, st, lo, hi, clipboard_read(), true);
				}
				return true;
			}
			break;
		case Key::Z:
		case Key::Y:
			if (ctrl && !readonly) {
				return _undo_redo(p_view, p_node, st, kc == Key::Y || shift);
			}
			break;
		case Key::V:
			if (ctrl) {
				if (!readonly) {
					_replace_range(p_view, p_node, st, lo, hi, clipboard_read(), true);
				}
				return true;
			}
			break;
		case Key::TAB:
		case Key::ESCAPE:
			return false;
		default:
			break;
	}
	const char32_t u = p_event->get_unicode();
	if (u >= 32 && u != 127 && !p_event->is_ctrl_pressed() && !p_event->is_meta_pressed()) {
		if (!readonly) {
			_replace_range(p_view, p_node, st, lo, hi, String::chr(u), true);
		}
		return true;
	}
	return false;
}

bool FormControls::_undo_redo(HtmlView &p_view, NodeId p_node, State &p_state, bool p_redo) {
	Vector<State::Snapshot> &from = p_redo ? p_state.redo : p_state.undo;
	Vector<State::Snapshot> &to = p_redo ? p_state.undo : p_state.redo;
	if (from.is_empty() || is_disabled(p_view.dom, p_node)) {
		return true;
	}
	State::Snapshot target = from[from.size() - 1];
	from.remove_at(from.size() - 1);
	State::Snapshot now;
	now.value = _get_text_value(p_view.dom, p_node);
	now.caret = p_state.caret;
	to.push_back(now);
	_write_text_value(p_view, p_node, target.value);
	p_state.caret = p_state.anchor = CLAMP(target.caret, 0, target.value.length());
	p_state.last_edit_typing = false;
	p_state.want_scroll = true;
	_touch(p_view, p_node);
	p_view._fire("input", p_node, true, false);
	return true;
}

bool FormControls::_number_step_key(HtmlView &p_view, NodeId p_node, State &p_state, int p_direction) {
	Dom &dom = p_view.dom;
	if (is_disabled(dom, p_node) || has_attr(dom, p_node, names().readonly)) {
		return true;
	}
	double step = number_attr(dom, p_node, names().step, 1.0);
	if (step <= 0.0) {
		step = 1.0;
	}
	const bool has_min = has_attr(dom, p_node, names().min);
	const bool has_max = has_attr(dom, p_node, names().max);
	const double mn = number_attr(dom, p_node, names().min, 0.0);
	const double mx = number_attr(dom, p_node, names().max, 0.0);
	const String cur = _get_text_value(dom, p_node).strip_edges();
	double v = cur.is_valid_float() ? cur.to_float() : 0.0;
	const double base = has_min ? mn : 0.0;
	double n = (v - base) / step;
	if (Math::is_equal_approx(n, Math::round(n))) {
		n = Math::round(n) + p_direction;
	} else {
		n = p_direction > 0 ? Math::ceil(n) : Math::floor(n);
	}
	v = base + n * step;
	if (has_max && v > mx) {
		v = base + Math::floor((mx - base) / step + 1e-9) * step; // the largest value the step allows
	}
	if (has_min) {
		v = MAX(v, mn);
	}
	const String nv = format_number(v);
	_write_text_value(p_view, p_node, nv);
	p_state.caret = p_state.anchor = nv.length();
	p_state.want_scroll = true;
	_touch(p_view, p_node);
	p_view._fire("input", p_node, true, false);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Range, radio and select keys

bool FormControls::_range_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event) {
	Dom &dom = p_view.dom;
	const RangeParams p = range_params(dom, p_node);
	const double step = p.any ? (p.max - p.min) / 100.0 : p.step;
	double v = range_value(dom, p_node);
	const double before = v;
	switch (p_event->get_keycode()) {
		case Key::LEFT:
		case Key::DOWN:
			v -= step;
			break;
		case Key::RIGHT:
		case Key::UP:
			v += step;
			break;
		case Key::PAGEDOWN:
			v -= MAX(step, (p.max - p.min) / 10.0);
			break;
		case Key::PAGEUP:
			v += MAX(step, (p.max - p.min) / 10.0);
			break;
		case Key::HOME:
			v = p.min;
			break;
		case Key::END:
			v = p.max;
			break;
		default:
			return false;
	}
	v = range_snap(p, v);
	if (v != before) {
		write_attr_quiet(p_view, dom, p_node, names().value, format_number(v));
		_touch(p_view, p_node);
		p_view._fire("input", p_node, true, false);
		p_view._fire("change", p_node, true, false);
	}
	return true;
}

bool FormControls::_set_range_from_x(HtmlView &p_view, NodeId p_node, float p_x, bool p_fire) {
	Dom &dom = p_view.dom;
	HashMap<NodeId, BoxId>::ConstIterator it = p_view.layout_tree.node_to_box.find(p_node);
	if (!it) {
		return false;
	}
	const Rect2 c = p_view.layout_tree.boxes[it->value].content_rect();
	const float r = MIN(8.0f, c.size.y * 0.5f);
	const float usable = MAX(1.0f, c.size.x - 2.0f * r);
	const double t = CLAMP((p_x - c.position.x - r) / usable, 0.0f, 1.0f);
	const RangeParams p = range_params(dom, p_node);
	const double v = range_snap(p, p.min + t * (p.max - p.min));
	const String nv = format_number(v);
	if (nv == format_number(range_value(dom, p_node))) {
		return false;
	}
	write_attr_quiet(p_view, dom, p_node, names().value, nv);
	_touch(p_view, p_node);
	if (p_fire) {
		p_view._fire("input", p_node, true, false);
	}
	return true;
}

bool FormControls::_select_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event) {
	Dom &dom = p_view.dom;
	LocalVector<NodeId> options;
	collect_options(dom, p_node, options);
	const Key kc = p_event->get_keycode();
	if (kc == Key::SPACE || kc == Key::ENTER || kc == Key::KP_ENTER || (kc == Key::DOWN && p_event->is_alt_pressed()) || (kc == Key::UP && p_event->is_alt_pressed())) {
		_open_select_popup(p_view, p_node);
		return true;
	}
	if (options.is_empty()) {
		return false;
	}
	const NodeId cur = selected_option(dom, p_node);
	int idx = 0;
	for (uint32_t i = 0; i < options.size(); i++) {
		if (options[i] == cur) {
			idx = i;
		}
	}
	int step = 0;
	int target = idx;
	switch (kc) {
		case Key::UP:
		case Key::LEFT:
			step = -1;
			break;
		case Key::DOWN:
		case Key::RIGHT:
			step = 1;
			break;
		case Key::HOME:
			target = -1;
			step = 1;
			break;
		case Key::END:
			target = options.size();
			step = -1;
			break;
		default: {
			// Type-ahead: the next option that starts with the typed character.
			const char32_t u = p_event->get_unicode();
			if (u < 32 || p_event->is_ctrl_pressed() || p_event->is_meta_pressed()) {
				return false;
			}
			const String c = String::chr(u).to_lower();
			for (int k = 1; k <= (int)options.size(); k++) {
				const int i = (idx + k) % options.size();
				if (!dom.has_attribute(options[i], names().disabled) && option_label(dom, options[i]).to_lower().begins_with(c)) {
					select_option(p_view, p_node, options[i], true);
					break;
				}
			}
			return true;
		}
	}
	for (int i = target + step; i >= 0 && i < (int)options.size(); i += step) {
		if (!dom.has_attribute(options[i], names().disabled)) {
			select_option(p_view, p_node, options[i], true);
			break;
		}
	}
	return true;
}

void FormControls::_open_select_popup(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	if (!p_view.is_inside_tree() || is_disabled(dom, p_node)) {
		return;
	}
	_close_popup();
	LocalVector<NodeId> options;
	collect_options(dom, p_node, options);
	if (options.is_empty()) {
		return;
	}
	PopupMenu *pm = memnew(PopupMenu);
	const NodeId selected = selected_option(dom, p_node);
	for (uint32_t i = 0; i < options.size(); i++) {
		pm->add_radio_check_item(option_label(dom, options[i]), i);
		pm->set_item_checked(i, options[i] == selected);
		pm->set_item_disabled(i, dom.has_attribute(options[i], names().disabled));
	}
	FormPopupHelper *helper = memnew(FormPopupHelper);
	helper->setup(this, &p_view, p_node, dom.get(p_node).generation, options);
	helper->attach(pm);
	popup_id = pm->get_instance_id();
	popup_helper_id = helper->get_instance_id();
	p_view.add_child(pm);
	const Rect2 r = p_view._rect_of(p_node, true);
	pm->popup_on_parent(Rect2i(Point2i(p_view.get_global_position() + r.position + Vector2(0, r.size.y)), Size2i((int)r.size.x, 0)));
}

// ---------------------------------------------------------------------------------------------------------------------
// Keyboard entry point

bool FormControls::key_down(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event) {
	Dom &dom = p_view.dom;
	if (p_node == INVALID_NODE || !dom.is_alive(p_node) || is_disabled(dom, p_node)) {
		return false;
	}
	switch (kind_of(dom, p_node)) {
		case KIND_TEXT:
		case KIND_TEXTAREA:
			return _text_key(p_view, p_node, p_event);
		case KIND_RANGE:
			return _range_key(p_view, p_node, p_event);
		case KIND_SELECT:
			return _select_key(p_view, p_node, p_event);
		case KIND_RADIO: {
			// Arrow keys move through the group, checking as they go.
			int dir = 0;
			switch (p_event->get_keycode()) {
				case Key::LEFT:
				case Key::UP:
					dir = -1;
					break;
				case Key::RIGHT:
				case Key::DOWN:
					dir = 1;
					break;
				default:
					return false;
			}
			const String group = attr_of(dom, p_node, names().name);
			if (group.is_empty()) {
				return true;
			}
			const NodeId form = find_form(dom, p_node);
			LocalVector<NodeId> members;
			for (NodeId o = dom.next_in_tree_order(dom.get_document(), dom.get_document()); o != INVALID_NODE; o = dom.next_in_tree_order(o, dom.get_document())) {
				if (kind_of(dom, o) == KIND_RADIO && attr_of(dom, o, names().name) == group && find_form(dom, o) == form && !is_disabled(dom, o)) {
					members.push_back(o);
				}
			}
			int at = -1;
			for (uint32_t i = 0; i < members.size(); i++) {
				if (members[i] == p_node) {
					at = i;
				}
			}
			if (at < 0 || members.size() < 2) {
				return true;
			}
			const NodeId next = members[(at + dir + members.size()) % members.size()];
			check_radio(p_view, next);
			p_view.focus_node(next, true);
			p_view._fire("input", next, true, false);
			p_view._fire("change", next, true, false);
			return true;
		}
		default:
			return false;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Pointer

bool FormControls::mouse_press(HtmlView &p_view, NodeId p_node, const Ref<InputEventMouseButton> &p_event) {
	Dom &dom = p_view.dom;
	if (p_event->get_button_index() != MouseButton::LEFT) {
		return false;
	}
	// The control under the pointer (or the nearest ancestor that is one).
	NodeId node = p_node;
	Kind kind = KIND_NONE;
	for (; node != INVALID_NODE && dom.is_alive(node) && dom.get(node).type == NODE_ELEMENT; node = dom.get(node).parent) {
		kind = kind_of(dom, node);
		if (kind != KIND_NONE) {
			break;
		}
	}
	if (kind == KIND_NONE || is_disabled(dom, node)) {
		return false;
	}
	HashMap<NodeId, BoxId>::ConstIterator it = p_view.layout_tree.node_to_box.find(node);
	if (!it) {
		return false;
	}
	const Vector2 pos = p_event->get_position() + p_view._scroll_of_ancestors(it->value);
	if (kind == KIND_SELECT) {
		_open_select_popup(p_view, node);
		return true;
	}
	if (kind == KIND_RANGE) {
		State &st = _state(dom, node);
		st.range_dragging = true;
		st.range_changed = _set_range_from_x(p_view, node, pos.x, true);
		return true;
	}
	if (kind != KIND_TEXT && kind != KIND_TEXTAREA) {
		return false;
	}
	if (!p_view._alive(p_view.focused) || p_view.focused.id != node) {
		return false;
	}
	State &st = _state(dom, node);
	const String value = _get_text_value(dom, node);
	const int len = value.length();
	const int idx = MIN(len, _index_at(st, pos));
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (now - st.last_press_ms < 600 && st.last_press_pos.distance_to(p_event->get_position()) < 6.0f) {
		st.click_count++;
	} else {
		st.click_count = 1;
	}
	if (p_event->is_double_click() && st.click_count < 2) {
		st.click_count = 2;
	}
	st.last_press_ms = now;
	st.last_press_pos = p_event->get_position();
	st.dragging = true;
	if (st.click_count == 2) {
		int s = idx, e = idx;
		const int c = idx < len ? char_class(value[idx]) : (idx > 0 ? char_class(value[idx - 1]) : 0);
		if (idx >= len && idx > 0) {
			s = idx - 1;
			e = idx;
		}
		while (s > 0 && char_class(value[s - 1]) == c) {
			s--;
		}
		while (e < len && char_class(value[e]) == c) {
			e++;
		}
		st.word_anchor_start = s;
		st.word_anchor_end = e;
		st.anchor = s;
		_set_caret(p_view, node, st, e, true);
	} else if (st.click_count >= 3) {
		// A paragraph (a textarea line up to its newline), or everything in an input.
		int s = 0, e = len;
		if (kind == KIND_TEXTAREA) {
			s = idx;
			while (s > 0 && value[s - 1] != '\n') {
				s--;
			}
			e = idx;
			while (e < len && value[e] != '\n') {
				e++;
			}
		}
		st.word_anchor_start = s;
		st.word_anchor_end = e;
		st.anchor = s;
		_set_caret(p_view, node, st, e, true);
	} else {
		if (p_event->is_shift_pressed()) {
			_set_caret(p_view, node, st, idx, true);
		} else {
			_set_caret(p_view, node, st, idx, false);
		}
		st.word_anchor_start = st.word_anchor_end = idx;
	}
	st.preferred_x = -1.0f;
	return true;
}

void FormControls::mouse_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event) {
	Dom &dom = p_view.dom;
	// Events fired below run script, which may add states: walk a copy of the keys.
	LocalVector<NodeId> active;
	for (const KeyValue<NodeId, State> &kv : states) {
		if (kv.value.dragging || kv.value.range_dragging) {
			active.push_back(kv.key);
		}
	}
	for (NodeId node : active) {
		State *sp = states.getptr(node);
		if (!sp || !dom.is_alive(node, sp->generation)) {
			continue;
		}
		State &st = *sp;
		if (!p_event->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
			st.dragging = false;
			st.range_dragging = false;
			continue;
		}
		HashMap<NodeId, BoxId>::ConstIterator it = p_view.layout_tree.node_to_box.find(node);
		if (!it) {
			continue;
		}
		const Vector2 pos = p_event->get_position() + p_view._scroll_of_ancestors(it->value);
		if (st.range_dragging) {
			if (_set_range_from_x(p_view, node, pos.x, true)) {
				st.range_changed = true;
			}
			continue;
		}
		const int idx = MIN(_get_text_value(dom, node).length(), _index_at(st, pos));
		if (st.click_count >= 2) {
			// Dragging after a double or triple click selects whole words (or lines).
			const String value = _get_text_value(dom, node);
			int s = idx, e = idx;
			if (st.click_count == 2) {
				const int len = value.length();
				const int c = idx < len ? char_class(value[idx]) : 0;
				while (s > 0 && char_class(value[s - 1]) == c) {
					s--;
				}
				while (e < len && char_class(value[e]) == c) {
					e++;
				}
			}
			if (idx < st.word_anchor_start) {
				st.anchor = st.word_anchor_end;
				_set_caret(p_view, node, st, st.click_count == 2 ? s : idx, true);
			} else {
				st.anchor = st.word_anchor_start;
				_set_caret(p_view, node, st, st.click_count == 2 ? e : MAX(idx, st.word_anchor_end), true);
			}
		} else if (idx != st.caret) {
			_set_caret(p_view, node, st, idx, true);
		}
	}
}

void FormControls::mouse_release(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event) {
	if (p_event->get_button_index() != MouseButton::LEFT) {
		return;
	}
	Dom &dom = p_view.dom;
	LocalVector<NodeId> changed;
	for (KeyValue<NodeId, State> &kv : states) {
		State &st = kv.value;
		st.dragging = false;
		if (st.range_dragging) {
			st.range_dragging = false;
			if (st.range_changed && dom.is_alive(kv.key, st.generation)) {
				changed.push_back(kv.key);
			}
			st.range_changed = false;
		}
	}
	for (NodeId node : changed) {
		p_view._fire("change", node, true, false); // after the loop: a listener may touch the states
	}
	if (p_view._alive(p_view.focused) && _is_editable(dom, p_view.focused.id)) {
		_show_virtual_keyboard(p_view, p_view.focused.id, _state(dom, p_view.focused.id));
	}
}

bool FormControls::wheel(HtmlView &p_view, NodeId p_node, const Vector2 &p_delta) {
	Dom &dom = p_view.dom;
	if (kind_of(dom, p_node) != KIND_TEXTAREA || p_delta.y == 0.0f) {
		return false;
	}
	State *st = states.getptr(p_node);
	if (!st || st->generation != dom.get(p_node).generation || st->lines.is_empty()) {
		return false;
	}
	const float total = st->lines.size() * st->line_height;
	const float max_scroll = MAX(0.0f, total - st->content.size.y);
	if (max_scroll <= 0.0f) {
		return false;
	}
	const float before = st->scroll_y;
	st->scroll_y = CLAMP(st->scroll_y + p_delta.y, 0.0f, max_scroll);
	st->want_scroll = false;
	if (st->scroll_y == before) {
		return false;
	}
	_touch(p_view, p_node);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Focus, IME, virtual keyboard

// A field the user can type into: not disabled, not read-only (a read-only field takes no IME and no keyboard).
bool FormControls::_is_editable(const Dom &p_dom, NodeId p_node) const {
	return is_text_field(p_dom, p_node) && !is_disabled(p_dom, p_node) && !has_attr(p_dom, p_node, names().readonly);
}

// Tells the display server where the IME's candidate window goes: under the caret's line (LineEdit puts it under the line it
// edits), with the field's box as the rectangle it must not cover. Called whenever the caret may have moved, and every frame
// the focused field is ticked, because the layout under a caret set this frame is only built afterwards.
void FormControls::_update_ime_position(HtmlView &p_view, NodeId p_node, State &p_state) {
	DisplayServer *ds = DisplayServer::get_singleton();
	Window *w = p_view.get_window();
	if (!ds || !w || !p_view.is_inside_tree() || !ds->has_feature(DisplayServerEnums::FEATURE_IME)) {
		return;
	}
	const DisplayServerEnums::WindowID wid = w->get_window_id();
	if (wid == DisplayServerEnums::INVALID_WINDOW_ID) {
		return;
	}
	const Rect2 box = p_view._rect_of(p_node, true);
	// The caret's rectangle is in layout space; the box above has the scrolling of the ancestors applied.
	const Vector2 scrolled = box.position - p_view._rect_of(p_node, false).position;
	const bool has_caret = p_state.caret_rect.size.y > 0.0f;
	const float x = has_caret ? p_state.caret_rect.position.x + scrolled.x : box.position.x;
	const float y = has_caret ? p_state.caret_rect.position.y + p_state.caret_rect.size.y + scrolled.y : box.position.y + box.size.y;
	Point2 pos = Point2(x, y) + p_view.get_global_position();
	Rect2i rect = Rect2i(Point2i(p_view.get_global_position() + box.position), Size2i(box.size));
	if (w->get_embedder()) {
		pos += p_view.get_viewport()->get_popup_base_transform().get_origin();
		rect.position += Point2i(p_view.get_viewport()->get_popup_base_transform().get_origin());
	}
	pos = w->get_screen_transform().xform(pos);
	rect = w->get_screen_transform().xform(rect);
	if (p_state.ime_sent && p_state.ime_sent_pos == pos && p_state.ime_sent_rect == rect) {
		return;
	}
	p_state.ime_sent = true;
	p_state.ime_sent_pos = pos;
	p_state.ime_sent_rect = rect;
	print_verbose(vformat("HtmlView: IME candidate window at %s, field rectangle %s", pos, rect));
	ds->window_set_ime_active(true, wid);
	ds->window_set_ime_position(pos, wid);
	ds->window_set_ime_rect(rect, wid);
}

void FormControls::_close_ime(HtmlView &p_view, State *p_state) {
	if (p_state) {
		p_state->ime_sent = false;
	}
	DisplayServer *ds = DisplayServer::get_singleton();
	Window *w = p_view.get_window();
	if (!ds || !w || !ds->has_feature(DisplayServerEnums::FEATURE_IME)) {
		return;
	}
	const DisplayServerEnums::WindowID wid = w->get_window_id();
	if (wid == DisplayServerEnums::INVALID_WINDOW_ID) {
		return;
	}
	ds->window_set_ime_position(Point2i(), wid);
	ds->window_set_ime_rect(Rect2i(), wid);
	ds->window_set_ime_active(false, wid);
}

void FormControls::_show_virtual_keyboard(HtmlView &p_view, NodeId p_node, const State &p_state) {
	DisplayServer *ds = DisplayServer::get_singleton();
	if (!ds || !ds->has_feature(DisplayServerEnums::FEATURE_VIRTUAL_KEYBOARD)) {
		return;
	}
	const Dom &dom = p_view.dom;
	DisplayServerEnums::VirtualKeyboardType type = DisplayServerEnums::KEYBOARD_TYPE_DEFAULT;
	if (dom.get(p_node).tag == names().textarea) {
		type = DisplayServerEnums::KEYBOARD_TYPE_MULTILINE;
	} else {
		const String t = attr_of(dom, p_node, names().type).strip_edges().to_lower();
		if (t == "email") {
			type = DisplayServerEnums::KEYBOARD_TYPE_EMAIL_ADDRESS;
		} else if (t == "number") {
			type = DisplayServerEnums::KEYBOARD_TYPE_NUMBER_DECIMAL;
		} else if (t == "password") {
			type = DisplayServerEnums::KEYBOARD_TYPE_PASSWORD;
		} else if (t == "url") {
			type = DisplayServerEnums::KEYBOARD_TYPE_URL;
		} else if (t == "tel") {
			type = DisplayServerEnums::KEYBOARD_TYPE_PHONE;
		}
	}
	int max_len = -1;
	const String *ml = dom.get_attribute(p_node, names().maxlength);
	if (ml && ml->strip_edges().is_valid_int()) {
		max_len = ml->strip_edges().to_int();
	}
	const Rect2 r = p_view._rect_of(p_node, true);
	const Rect2 screen(p_view.get_global_position() + r.position, r.size);
	const int a = MIN(p_state.caret, p_state.anchor), b = MAX(p_state.caret, p_state.anchor);
	ds->virtual_keyboard_show(_get_text_value(dom, p_node), screen, type, max_len, a, b);
}

void FormControls::focus_changed(HtmlView &p_view, NodeId p_old, NodeId p_new) {
	Dom &dom = p_view.dom;
	if (p_old != INVALID_NODE && dom.is_alive(p_old) && is_text_field(dom, p_old)) {
		State *st = states.getptr(p_old);
		if (st) {
			st->dragging = false;
			st->ime_text = String(); // Already committed by HtmlView::_set_focus (ime_commit), as LineEdit::unedit() does.
			st->ime_selection = Vector2i();
		}
		_close_ime(p_view, st);
		DisplayServer *ds = DisplayServer::get_singleton();
		if (ds && ds->has_feature(DisplayServerEnums::FEATURE_VIRTUAL_KEYBOARD)) {
			ds->virtual_keyboard_hide();
		}
		if (vk_height != 0 || vk_node != INVALID_NODE) {
			vk_height = 0;
			vk_node = INVALID_NODE;
			p_view.vk_inset = 0.0f;
		}
		_touch(p_view, p_old);
	}
	if (p_old != INVALID_NODE && dom.is_alive(p_old) && kind_of(dom, p_old) == KIND_SELECT) {
		_close_popup();
	}
	if (p_new != INVALID_NODE && dom.is_alive(p_new) && is_text_field(dom, p_new)) {
		State &st = _state(dom, p_new);
		st.blink = 0.0;
		st.caret_on = true;
		st.want_scroll = true;
		st.dragging = false;
		const int len = _get_text_value(dom, p_new).length();
		if (p_view.keyboard_modality && dom.get(p_new).tag == names().input) {
			// Tabbing into a field selects its text, like every browser.
			st.anchor = 0;
			st.caret = len;
		} else {
			st.caret = CLAMP(st.caret, 0, len);
			st.anchor = CLAMP(st.anchor, 0, len);
		}
		if (_is_editable(dom, p_new)) {
			_update_ime_position(p_view, p_new, st);
			// A press that focused the field shows the keyboard on its release (mouse_release), like LineEdit: on the web the
			// keyboard is an element of the page that takes focus, and the release would hand the focus back to the canvas.
			Input *input = Input::get_singleton();
			if (!input || !input->is_mouse_button_pressed(MouseButton::LEFT)) {
				_show_virtual_keyboard(p_view, p_new, st);
			}
		}
		_touch(p_view, p_new);
	}
}

// What the display server says the IME is composing: Linux (IBus, Fcitx), Windows, macOS, Android and the web all report
// it through MainLoop::NOTIFICATION_OS_IME_UPDATE. Like LineEdit, the pre-edit text is drawn at the caret and underlined
// but never written to the value; the commit arrives afterwards as key events that carry the text (so `input` fires once,
// for the commit), and the pre-edit text is empty again by then.
void FormControls::ime_update(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	if (!p_view._alive(p_view.focused) || !_is_editable(dom, p_view.focused.id)) {
		return;
	}
	String t;
	Vector2i sel;
	if (p_view.ime_test_override) {
		t = p_view.ime_test_text;
		sel = p_view.ime_test_selection;
	} else {
		DisplayServer *ds = DisplayServer::get_singleton();
		if (!ds) {
			return;
		}
		t = ds->ime_get_text();
		sel = ds->ime_get_selection();
	}
	const NodeId node = p_view.focused.id;
	State &st = _state(dom, node);
	if (t == st.ime_text && sel == st.ime_selection) {
		return;
	}
	// A composition that starts while the window is not the focused one belongs to another window (LineEdit ignores it too).
	const Window *w = p_view.get_window();
	if (w && !p_view.ime_test_override && !w->has_focus() && !t.is_empty()) {
		return;
	}
	st.ime_text = t;
	st.ime_selection = sel;
	if (!t.is_empty()) {
		const int lo = MIN(st.caret, st.anchor), hi = MAX(st.caret, st.anchor);
		if (lo != hi) {
			_replace_range(p_view, node, st, lo, hi, String(), true);
		}
	}
	st.want_scroll = true;
	_touch(p_view, node);
	_update_ime_position(p_view, node, st);
}

String FormControls::preedit_text(NodeId p_node) const {
	const State *st = states.getptr(p_node);
	return st ? st->ime_text : String();
}

Vector<Rect2> FormControls::preedit_underlines(NodeId p_node) const {
	const State *st = states.getptr(p_node);
	return st ? st->ime_rects : Vector<Rect2>();
}

// LineEdit::apply_ime(): the pre-edit text of a field that loses focus becomes part of its value.
void FormControls::ime_commit(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	if (!dom.is_alive(p_node) || !is_text_field(dom, p_node)) {
		return;
	}
	State *st = states.getptr(p_node);
	if (!st || st->ime_text.is_empty()) {
		return;
	}
	const String text = st->ime_text;
	st->ime_text = String();
	st->ime_selection = Vector2i();
	const int lo = MIN(st->caret, st->anchor), hi = MAX(st->caret, st->anchor);
	_replace_range(p_view, p_node, *st, lo, hi, text, true);
}

// A virtual keyboard that edits a hidden element of the page (the web's) hands over that element's whole value. The caret
// goes to 0, as in LineEdit, because the platform then moves it with arrow key presses to where the keyboard says it is.
void FormControls::keyboard_text(HtmlView &p_view, const String &p_text, bool p_emit) {
	Dom &dom = p_view.dom;
	if (!p_view._alive(p_view.focused) || !_is_editable(dom, p_view.focused.id)) {
		return;
	}
	const NodeId node = p_view.focused.id;
	State &st = _state(dom, node);
	if (p_text != _get_text_value(dom, node)) {
		_replace_range(p_view, node, st, 0, _get_text_value(dom, node).length(), p_text, p_emit);
	}
	st.caret = st.anchor = 0;
	st.want_scroll = true;
	_touch(p_view, node);
}

void FormControls::tick(HtmlView &p_view, double p_delta) {
	if (!p_view._alive(p_view.focused)) {
		return;
	}
	const NodeId node = p_view.focused.id;
	if (!is_text_field(p_view.dom, node)) {
		return;
	}
	State *st = states.getptr(node);
	if (!st || st->generation != p_view.dom.get(node).generation) {
		return;
	}
	st->blink += p_delta;
	if (st->blink >= CARET_BLINK_HALF_PERIOD) {
		st->blink = Math::fmod(st->blink, (double)CARET_BLINK_HALF_PERIOD);
		st->caret_on = !st->caret_on;
		if (st->anchor == st->caret) {
			_touch(p_view, node);
		}
	}
	if (!_is_editable(p_view.dom, node)) {
		return;
	}
	// The caret's layout is built after the edit that moved it: tell the IME where the caret is now (a no-op unless it moved).
	_update_ime_position(p_view, node, *st);
	_follow_virtual_keyboard(p_view, node);
}

// The virtual keyboard covers the bottom of the window: the view treats that strip as outside itself (HtmlView::vk_inset,
// which shortens the document's visible height too, so the page can scroll up far enough) and scrolls the focused field
// above it, once when the keyboard appears or changes size and once for each newly focused field.
void FormControls::_follow_virtual_keyboard(HtmlView &p_view, NodeId p_node) {
	DisplayServer *ds = DisplayServer::get_singleton();
	int height = p_view.vk_height_override >= 0 ? p_view.vk_height_override : 0;
	if (p_view.vk_height_override < 0) {
		if (!ds || !ds->has_feature(DisplayServerEnums::FEATURE_VIRTUAL_KEYBOARD)) {
			return;
		}
		height = ds->virtual_keyboard_get_height();
	}
	if (height == vk_height && p_node == vk_node) {
		return;
	}
	vk_height = height;
	vk_node = p_node;
	float inset = 0.0f;
	if (height > 0) {
		// The keyboard's top edge, from the window's bottom, in this view's own coordinates.
		const Window *w = p_view.get_window();
		const Viewport *vp = p_view.get_viewport();
		if (w && vp) {
			const Vector2 top_in_window(0.0f, (float)w->get_size().y - (float)height);
			const Vector2 top_local = p_view.get_global_transform_with_canvas().affine_inverse().xform(vp->get_final_transform().affine_inverse().xform(top_in_window));
			inset = CLAMP(p_view.get_size().y - top_local.y, 0.0f, p_view.get_size().y);
		} else {
			inset = MIN((float)height, p_view.get_size().y);
		}
	}
	p_view.vk_inset = inset;
	p_view.queue_update();
	if (inset > 0.0f) {
		p_view.scroll_node_into_view(p_node);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Selection API

void FormControls::set_selection(HtmlView &p_view, NodeId p_node, int p_start, int p_end) {
	Dom &dom = p_view.dom;
	if (!is_text_field(dom, p_node)) {
		return;
	}
	State &st = _state(dom, p_node);
	const int len = _get_text_value(dom, p_node).length();
	st.anchor = CLAMP(p_start, 0, len);
	st.caret = CLAMP(p_end, 0, len);
	st.want_scroll = true;
	_touch(p_view, p_node);
}

Vector2i FormControls::get_selection(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	if (!is_text_field(dom, p_node)) {
		return Vector2i();
	}
	State &st = _state(dom, p_node);
	const int len = _get_text_value(dom, p_node).length();
	return Vector2i(CLAMP(MIN(st.caret, st.anchor), 0, len), CLAMP(MAX(st.caret, st.anchor), 0, len));
}

String FormControls::get_selected_text(HtmlView &p_view, NodeId p_node) {
	const Vector2i s = get_selection(p_view, p_node);
	return _get_text_value(p_view.dom, p_node).substr(s.x, s.y - s.x);
}

int FormControls::get_caret(HtmlView &p_view, NodeId p_node) {
	if (!is_text_field(p_view.dom, p_node)) {
		return 0;
	}
	return CLAMP(_state(p_view.dom, p_node).caret, 0, _get_text_value(p_view.dom, p_node).length());
}

void FormControls::activate_label(HtmlView &p_view, NodeId p_label, NodeId p_clicked) {
	Dom &dom = p_view.dom;
	NodeId control = INVALID_NODE;
	if (const String *target = dom.get_attribute(p_label, names().for_attr)) {
		control = dom.get_element_by_id(StringName(*target));
		if (!is_labelable(dom, control)) {
			control = INVALID_NODE;
		}
	} else {
		for (NodeId c = dom.next_in_tree_order(p_label, p_label); c != INVALID_NODE; c = dom.next_in_tree_order(c, p_label)) {
			if (is_labelable(dom, c)) {
				control = c;
				break;
			}
		}
	}
	if (control == INVALID_NODE || control == p_clicked || is_disabled(dom, control)) {
		return;
	}
	switch (kind_of(dom, control)) {
		case KIND_TEXT:
		case KIND_TEXTAREA:
		case KIND_SELECT:
		case KIND_RANGE:
			p_view.focus_node(control, false);
			break;
		default:
			p_view.click_node(control);
			break;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// prepare(): shape text, place the caret, the selection and the scroll

void FormControls::prepare(const Dom &p_dom, const StyleResult &p_styles, LayoutTree &p_tree, NodeId p_focused, bool p_layout_fresh) {
	// Forget the state of elements that are gone.
	LocalVector<NodeId> dead;
	for (const KeyValue<NodeId, State> &kv : states) {
		if (!p_dom.is_alive(kv.key, kv.value.generation)) {
			dead.push_back(kv.key);
		}
	}
	for (NodeId n : dead) {
		states.erase(n);
	}
	if (!TextServerManager::get_singleton() || TextServerManager::get_singleton()->get_primary_interface().is_null()) {
		return;
	}
	for (uint32_t b = 1; b < p_tree.boxes.size(); b++) {
		Box &box = p_tree.boxes[b];
		if (box.type != BOX_REPLACED || box.node == INVALID_NODE || box.anonymous || box.pseudo != PSEUDO_ELEMENT_NONE || !p_dom.is_alive(box.node)) {
			continue;
		}
		const Kind kind = kind_of(p_dom, box.node);
		if (kind != KIND_TEXT && kind != KIND_TEXTAREA && kind != KIND_BUTTON && kind != KIND_SELECT) {
			continue;
		}
		State &st = _state(p_dom, box.node);
		_build_text(p_dom, p_styles, p_tree, b, box.node, kind, st, p_focused, p_layout_fresh);
	}
}

void FormControls::_build_text(const Dom &p_dom, const StyleResult &p_styles, LayoutTree &p_tree, BoxId p_box, NodeId p_node, Kind p_kind, State &p_state, NodeId p_focused, bool p_fresh) {
	Box &box = p_tree.boxes[p_box];
	const ComputedStyle *style = box.style;
	TextServer *ts = TS.ptr();
	State &st = p_state;
	const bool editable = p_kind == KIND_TEXT || p_kind == KIND_TEXTAREA;
	const bool multiline = p_kind == KIND_TEXTAREA;
	const bool focused = p_focused == p_node;
	st.focused = focused;
	if (!style) {
		return;
	}

	// What is shown.
	String value;
	switch (p_kind) {
		case KIND_TEXT:
		case KIND_TEXTAREA:
			value = _get_text_value(p_dom, p_node);
			break;
		case KIND_BUTTON: {
			value = p_dom.get_display_attribute(p_node, names().value); // localisation
			if (value.is_empty()) {
				const String t = attr_of(p_dom, p_node, names().type).strip_edges().to_lower();
				value = t == "submit" ? "Submit" : (t == "reset" ? "Reset" : "");
			}
		} break;
		default: {
			const NodeId o = selected_option(p_dom, p_node);
			value = o == INVALID_NODE ? String() : option_label(p_dom, o);
		} break;
	}
	const int vlen = value.length();
	st.caret = CLAMP(st.caret, 0, vlen);
	st.anchor = CLAMP(st.anchor, 0, vlen);
	st.has_ime = editable && focused && !st.ime_text.is_empty();
	st.placeholder_shown = editable && vlen == 0 && !st.has_ime && !p_dom.get_display_attribute(p_node, names().placeholder).is_empty();
	String shown;
	int ime_at = 0;
	if (st.placeholder_shown) {
		shown = p_dom.get_display_attribute(p_node, names().placeholder); // localisation
	} else {
		shown = editable ? _display_string(p_dom, p_node, value) : value;
		if (st.has_ime) {
			ime_at = st.caret;
			shown = shown.substr(0, ime_at) + st.ime_text + shown.substr(ime_at);
		}
	}
	if (!multiline) {
		shown = shown.replace("\r\n", " ").replace("\n", " ").replace("\r", " ");
	} else {
		shown = shown.replace("\r\n", "\n");
	}

	// Geometry.
	Rect2 content = box.content_rect();
	if (p_kind == KIND_SELECT) {
		// The arrow's strip is on the left of a right-to-left control.
		content.position.x += style->direction == DIRECTION_RTL ? SELECT_ARROW_WIDTH : 2.0f;
		content.size.x = MAX(0.0f, content.size.x - SELECT_ARROW_WIDTH - 2.0f);
	}
	const bool geometry_changed = content.size != st.content.size || Math::abs(content.position.x - st.content.position.x) > 0.01f || Math::abs(content.position.y - st.content.position.y) > 0.01f;
	st.content = content;

	// Colours (pseudo-element styles read here: paint has no style result).
	st.text_color = style->color;
	st.placeholder_color = PLACEHOLDER_DEFAULT;
	st.selection_bg = SELECTION_DEFAULT;
	st.has_selection_fg = false;
	if (const ComputedStyle *ph = p_styles.get_pseudo(p_node, PSEUDO_ELEMENT_PLACEHOLDER)) {
		st.placeholder_color = ph->color;
	}
	if (const ComputedStyle *sel = p_styles.get_pseudo(p_node, PSEUDO_ELEMENT_SELECTION)) {
		if (sel->background_color.a > 0.0f) {
			st.selection_bg = sel->background_color;
		}
		if (sel->color != style->color) {
			st.selection_fg = sel->color;
			st.has_selection_fg = true;
		}
	}

	// (Re)shape when the text, the width or the layout changed.
	const bool mine = st.full.is_valid() && box.paragraph == st.full;
	const bool rebuild = p_fresh || !mine || shown != st.shown || (multiline && Math::abs(content.size.x - st.built_width) > 0.01f) || !st.shaped_ok;
	if (rebuild) {
		if (mine) {
			for (int i = 0; i < box.text_fragments.size(); i++) {
				if (box.text_fragments[i].shaped.is_valid()) {
					ts->free_rid(box.text_fragments.write[i].shaped);
				}
			}
			ts->free_rid(box.paragraph);
		}
		box.text_fragments.clear();
		box.paragraph = RID();
		st.full = RID();
		st.lines.clear();
		st.shaped_ok = false;
		st.shown = shown;
		st.built_width = content.size.x;

		Ref<Font> font = FontResolver::resolve(*style);
		if (font.is_null()) {
			st.selection_rects.clear();
			st.ime_rects.clear();
			st.caret_rect = Rect2();
			return;
		}
		const int size = MAX(1, (int)Math::round(style->font_size));
		float asc = Math::round(font->get_ascent(size));
		float desc = Math::round(font->get_descent(size));
		if (desc < font->get_descent(size) && asc >= 1.0f) {
			desc += 1.0f;
			asc -= 1.0f;
		}
		st.ascent = asc;
		st.text_height = asc + desc;
		st.line_height = asc + desc;
		if (multiline) {
			const float lh = style->computed_line_height();
			if (lh > 0.0f && !Math::is_nan(lh)) {
				st.line_height = lh;
			}
		}
		RID full = ts->create_shaped_text();
		ts->shaped_text_add_string(full, shown, font->get_rids(), size, font->get_opentype_features(), String());
		box.paragraph = full;
		st.full = full;

		const int len = shown.length();
		Vector<Vector2i> ranges;
		if (multiline) {
			const bool nowrap = attr_of(p_dom, p_node, names().wrap).to_lower() == "off";
			const PackedInt32Array br = ts->shaped_text_get_line_breaks(full, nowrap ? 1e9 : MAX(1.0f, content.size.x), 0, TextServer::BREAK_MANDATORY | TextServer::BREAK_WORD_BOUND | TextServer::BREAK_GRAPHEME_BOUND);
			for (int i = 0; i + 1 < br.size(); i += 2) {
				ranges.push_back(Vector2i(br[i], br[i + 1]));
			}
			if (ranges.is_empty() || (len > 0 && shown[len - 1] == '\n')) {
				ranges.push_back(Vector2i(len, len));
			}
		} else {
			ranges.push_back(Vector2i(0, len));
		}
		for (const Vector2i &r : ranges) {
			Line l;
			l.start = r.x;
			l.end = r.y;
			l.rid = ts->shaped_text_substr(full, r.x, r.y - r.x);
			l.width = l.rid.is_valid() ? (float)ts->shaped_text_get_width(l.rid) : 0.0f;
			st.lines.push_back(l);
			TextFragment f;
			f.shaped = l.rid;
			f.text_start = r.x;
			f.text_end = r.y;
			box.text_fragments.push_back(f);
		}
		st.text_width = st.lines.is_empty() ? 0.0f : st.lines[0].width;
		st.shaped_ok = true;
	}
	if (!st.shaped_ok) {
		return;
	}

	// Scroll, so the caret is visible.
	const int caret_disp = st.has_ime ? st.caret + CLAMP(st.ime_selection.x, 0, st.ime_text.length()) : (st.placeholder_shown ? 0 : st.caret);
	for (int i = 0; i < st.lines.size(); i++) {
		st.lines.write[i].x = content.position.x;
	}
	if (!multiline) {
		const float cw = content.size.x;
		float caret_x = 0.0f;
		if (editable && !st.lines.is_empty() && st.lines[0].rid.is_valid()) {
			caret_x = (float)ts->shaped_text_get_carets(st.lines[0].rid, CLAMP(caret_disp, 0, st.shown.length())).l_caret.position.x;
		}
		const float max_scroll = MAX(0.0f, st.text_width + 1.0f - cw);
		if (editable && focused && (st.want_scroll || geometry_changed)) {
			if (caret_x < st.scroll_x) {
				st.scroll_x = caret_x;
			}
			if (caret_x > st.scroll_x + cw - 1.0f) {
				st.scroll_x = caret_x - cw + 1.0f;
			}
		}
		st.scroll_x = CLAMP(st.scroll_x, 0.0f, max_scroll);
		float offset = -st.scroll_x;
		if (st.text_width <= cw) {
			const bool rtl = style->direction == DIRECTION_RTL;
			switch (style->text_align) {
				case TEXT_ALIGN_START:
					offset = rtl ? cw - st.text_width : offset;
					break;
				case TEXT_ALIGN_CENTER:
				case TEXT_ALIGN_WEBKIT_CENTER:
					offset = (cw - st.text_width) * 0.5f;
					break;
				case TEXT_ALIGN_RIGHT:
				case TEXT_ALIGN_WEBKIT_RIGHT:
					offset = cw - st.text_width;
					break;
				case TEXT_ALIGN_END:
					offset = rtl ? offset : cw - st.text_width;
					break;
				default:
					break;
			}
		}
		const float top = content.position.y + Math::floor((content.size.y - st.line_height) * 0.5f);
		for (int i = 0; i < st.lines.size(); i++) {
			st.lines.write[i].x = content.position.x + offset;
			st.lines.write[i].top = top;
		}
		st.scroll_y = 0.0f;
	} else {
		const float total = st.lines.size() * st.line_height;
		const float max_scroll = MAX(0.0f, total - content.size.y);
		if (focused && st.want_scroll) {
			const int li = _line_of(st, caret_disp);
			const float line_top = li * st.line_height;
			if (line_top < st.scroll_y) {
				st.scroll_y = line_top;
			}
			if (line_top + st.line_height > st.scroll_y + content.size.y) {
				st.scroll_y = line_top + st.line_height - content.size.y;
			}
		}
		st.scroll_y = CLAMP(st.scroll_y, 0.0f, max_scroll);
		st.scroll_x = 0.0f;
		for (int i = 0; i < st.lines.size(); i++) {
			st.lines.write[i].top = content.position.y + i * st.line_height - st.scroll_y;
		}
	}
	if (focused) {
		st.want_scroll = false;
	}
	for (int i = 0; i < st.lines.size() && i < box.text_fragments.size(); i++) {
		const Line &l = st.lines[i];
		TextFragment &f = box.text_fragments.write[i];
		f.rect = Rect2(l.x, l.top, l.width, st.line_height);
		f.baseline = l.top + Math::floor((st.line_height - st.text_height) * 0.5f) + st.ascent;
	}

	// Caret, selection and the IME underline.
	st.selection_rects.clear();
	st.ime_rects.clear();
	st.caret_rect = Rect2();
	if (editable && focused) {
		if (st.has_ime) {
			// The pre-edit text is underlined; the clause being converted gets a thicker line (LineEdit's three caret widths).
			const int a = ime_at, b = ime_at + st.ime_text.length();
			const int clause_a = ime_at + CLAMP(st.ime_selection.x, 0, st.ime_text.length());
			const int clause_b = clause_a + CLAMP(st.ime_selection.y, 0, st.ime_text.length() - (clause_a - ime_at));
			for (int i = 0; i < st.lines.size(); i++) {
				const Line &l = st.lines[i];
				const int s = MAX(a, l.start), e = MIN(b, l.end);
				if (s < e && l.rid.is_valid()) {
					const Vector<Vector2> xs = ts->shaped_text_get_selection(l.rid, s, e);
					for (const Vector2 &x : xs) {
						st.ime_rects.push_back(Rect2(l.x + x.x, l.top + st.line_height - 1.0f, x.y - x.x, 1.0f));
					}
				}
				const int cs = MAX(clause_a, l.start), ce = MIN(clause_b, l.end);
				if (cs < ce && l.rid.is_valid()) {
					const Vector<Vector2> xs = ts->shaped_text_get_selection(l.rid, cs, ce);
					for (const Vector2 &x : xs) {
						st.ime_rects.push_back(Rect2(l.x + x.x, l.top + st.line_height - 3.0f, x.y - x.x, 3.0f));
					}
				}
			}
		} else if (st.caret != st.anchor && !st.placeholder_shown) {
			const int a = MIN(st.caret, st.anchor), b = MAX(st.caret, st.anchor);
			for (int i = 0; i < st.lines.size(); i++) {
				const Line &l = st.lines[i];
				const int s = MAX(a, l.start), e = MIN(b, l.end);
				if (s < e && l.rid.is_valid()) {
					const Vector<Vector2> xs = ts->shaped_text_get_selection(l.rid, s, e);
					for (const Vector2 &x : xs) {
						st.selection_rects.push_back(Rect2(l.x + x.x, l.top, x.y - x.x, st.line_height));
					}
				}
			}
		}
		const int li = _line_of(st, caret_disp);
		if (li < st.lines.size()) {
			st.caret_rect = Rect2(_x_of(st, caret_disp), st.lines[li].top, 1.0f, st.line_height);
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Painting

bool FormControls::paint_control(const Dom &p_dom, const LayoutTree &p_tree, BoxId p_box, Vector<PaintOp> &r_ops) const {
	const Box &box = p_tree.boxes[p_box];
	if (box.type != BOX_REPLACED || box.node == INVALID_NODE || !p_dom.is_alive(box.node)) {
		return false;
	}
	const Kind kind = kind_of(p_dom, box.node);
	switch (kind) {
		case KIND_CHECKBOX:
		case KIND_RADIO:
			_paint_checkbox(p_dom, p_tree, p_box, kind == KIND_RADIO, r_ops);
			return true;
		case KIND_RANGE:
			_paint_range(p_dom, p_tree, p_box, r_ops);
			return true;
		case KIND_PROGRESS:
		case KIND_METER:
			_paint_progress(p_dom, p_tree, p_box, kind == KIND_METER, r_ops);
			return true;
		case KIND_TEXT:
		case KIND_TEXTAREA:
		case KIND_BUTTON:
		case KIND_SELECT:
			_paint_text(p_dom, p_tree, p_box, kind, r_ops);
			return true;
		default:
			return false;
	}
}

void FormControls::_paint_text(const Dom &p_dom, const LayoutTree &p_tree, BoxId p_box, Kind p_kind, Vector<PaintOp> &r_ops) const {
	const Box &box = p_tree.boxes[p_box];
	const State *st = _find_state(p_dom, box.node);
	if (p_kind == KIND_SELECT) {
		// The arrow, in the strip the text does not use.
		const Rect2 c = box.content_rect();
		const bool rtl = box.style && box.style->direction == DIRECTION_RTL;
		const Vector2 centre(rtl ? c.position.x + SELECT_ARROW_WIDTH * 0.5f : c.position.x + c.size.x - SELECT_ARROW_WIDTH * 0.5f, c.position.y + c.size.y * 0.5f);
		const Color arrow = is_disabled(p_dom, box.node) ? Color(0.4f, 0.4f, 0.4f, 1.0f) : Color(0.063f, 0.063f, 0.063f, 1.0f);
		add_segment(r_ops, p_box, centre + Vector2(-3.5f, -1.5f), centre + Vector2(0.0f, 2.0f), 1.5f, arrow);
		add_segment(r_ops, p_box, centre + Vector2(0.0f, 2.0f), centre + Vector2(3.5f, -1.5f), 1.5f, arrow);
	}
	if (!st || !st->shaped_ok) {
		return;
	}
	push_clip_op(r_ops, p_box, st->content);
	for (const Rect2 &r : st->selection_rects) {
		r_ops.push_back(make_box(p_box, r, 0.0f, st->selection_bg));
	}
	const Color color = st->placeholder_shown ? st->placeholder_color : st->text_color;
	for (int i = 0; i < box.text_fragments.size(); i++) {
		PaintOp op;
		op.type = PAINT_TEXT;
		op.box = p_box;
		op.text_fragment = i;
		op.color = color;
		r_ops.push_back(op);
	}
	if (st->has_selection_fg) {
		for (const Rect2 &r : st->selection_rects) {
			push_clip_op(r_ops, p_box, r);
			for (int i = 0; i < box.text_fragments.size(); i++) {
				PaintOp op;
				op.type = PAINT_TEXT;
				op.box = p_box;
				op.text_fragment = i;
				op.color = st->selection_fg;
				r_ops.push_back(op);
			}
			pop_clip_op(r_ops);
		}
	}
	for (const Rect2 &r : st->ime_rects) {
		r_ops.push_back(make_box(p_box, r, 0.0f, st->text_color));
	}
	const bool readonly = has_attr(p_dom, box.node, names().readonly);
	if ((p_kind == KIND_TEXT || p_kind == KIND_TEXTAREA) && st->focused && st->caret_on && st->caret == st->anchor && !readonly && st->caret_rect.size.y > 0.0f && !(st->has_ime && st->ime_selection.y > 0)) {
		r_ops.push_back(make_box(p_box, st->caret_rect, 0.0f, st->text_color));
	}
	pop_clip_op(r_ops);
}

void FormControls::_paint_checkbox(const Dom &p_dom, const LayoutTree &p_tree, BoxId p_box, bool p_radio, Vector<PaintOp> &r_ops) const {
	const Box &box = p_tree.boxes[p_box];
	const ComputedStyle *style = box.style;
	const Rect2 c = box.content_rect();
	const Rect2 r = c.size.x > 0 && c.size.y > 0 ? c : box.border_rect;
	const bool checked = (p_dom.get(box.node).state & STATE_CHECKED) != 0;
	const bool disabled = is_disabled(p_dom, box.node);
	// An author who styled the box (border or background) gets that instead of the native frame.
	const bool framed = style && (box.border.top > 0.0f || style->background_color.a > 0.0f);
	const float k = MIN(r.size.x, r.size.y) / 13.0f;
	const float fade = disabled ? 0.3f : 1.0f;
	Color accent = ACCENT;
	accent.a = fade;
	Color border = CONTROL_BORDER;
	border.a = fade;
	Color fill = Color(1, 1, 1, disabled ? 0.3f : 1.0f);
	if (!framed) {
		if (p_radio) {
			r_ops.push_back(make_box(p_box, r, r.size.x, fill, 1.0f, checked ? accent : border));
		} else if (checked) {
			r_ops.push_back(make_box(p_box, r, 2.0f * k, accent, 1.0f, accent));
		} else {
			r_ops.push_back(make_box(p_box, r, 2.0f * k, fill, 1.0f, border));
		}
	}
	if (!checked) {
		return;
	}
	if (p_radio) {
		r_ops.push_back(make_box(p_box, r.grow(-3.0f * k), r.size.x, accent));
	} else {
		const Color mark = Color(1, 1, 1, fade);
		const Vector2 o = r.position;
		add_segment(r_ops, p_box, o + Vector2(3.2f, 6.9f) * k, o + Vector2(5.6f, 9.3f) * k, 1.7f * k, mark);
		add_segment(r_ops, p_box, o + Vector2(5.6f, 9.3f) * k, o + Vector2(9.9f, 4.4f) * k, 1.7f * k, mark);
	}
}

void FormControls::_paint_range(const Dom &p_dom, const LayoutTree &p_tree, BoxId p_box, Vector<PaintOp> &r_ops) const {
	const Box &box = p_tree.boxes[p_box];
	const Rect2 c = box.content_rect();
	if (c.size.x <= 0 || c.size.y <= 0) {
		return;
	}
	const bool disabled = is_disabled(p_dom, box.node);
	const RangeParams p = range_params(p_dom, box.node);
	const double v = range_value(p_dom, box.node);
	const double t = p.max > p.min ? (v - p.min) / (p.max - p.min) : 0.0;
	const float r = MIN(8.0f, c.size.y * 0.5f);
	const float thumb_x = c.position.x + r + (float)t * MAX(0.0f, c.size.x - 2.0f * r);
	const float cy = c.position.y + c.size.y * 0.5f;
	Color accent = disabled ? Color(0.7f, 0.7f, 0.7f, 1.0f) : ACCENT;
	const Color track = disabled ? Color(0.85f, 0.85f, 0.85f, 1.0f) : Color(0.7f, 0.7f, 0.7f, 1.0f);
	const Rect2 bar(c.position.x + 1.0f, cy - 2.0f, MAX(0.0f, c.size.x - 2.0f), 4.0f);
	r_ops.push_back(make_box(p_box, bar, 2.0f, track));
	r_ops.push_back(make_box(p_box, Rect2(bar.position, Vector2(MAX(0.0f, thumb_x - bar.position.x), 4.0f)), 2.0f, accent));
	r_ops.push_back(make_box(p_box, Rect2(thumb_x - r, cy - r, r * 2.0f, r * 2.0f), r, accent));
}

void FormControls::_paint_progress(const Dom &p_dom, const LayoutTree &p_tree, BoxId p_box, bool p_meter, Vector<PaintOp> &r_ops) const {
	const Box &box = p_tree.boxes[p_box];
	const Rect2 c = box.content_rect();
	if (c.size.x <= 0 || c.size.y <= 0) {
		return;
	}
	const float radius = c.size.y * 0.5f;
	// A right-to-left bar fills from the right.
	const bool rtl = box.style && box.style->direction == DIRECTION_RTL;
	auto from_start = [&](Rect2 p_r) {
		if (rtl) {
			p_r.position.x = c.position.x + c.size.x - (p_r.position.x - c.position.x) - p_r.size.x;
		}
		return p_r;
	};
	r_ops.push_back(make_box(p_box, c, radius, Color(0.902f, 0.902f, 0.902f, 1.0f), 1.0f, Color(0.8f, 0.8f, 0.8f, 1.0f)));
	if (!p_meter) {
		// <progress>: value / max, or an indeterminate bar when there is no value.
		const double mx = MAX(0.0001, number_attr(p_dom, box.node, names().max, 1.0));
		if (has_attr(p_dom, box.node, names().value)) {
			const double v = CLAMP(number_attr(p_dom, box.node, names().value, 0.0) / mx, 0.0, 1.0);
			if (v > 0.0) {
				r_ops.push_back(make_box(p_box, from_start(Rect2(c.position, Vector2(MAX(c.size.y, (float)v * c.size.x), c.size.y))), radius, ACCENT));
			}
		} else {
			r_ops.push_back(make_box(p_box, from_start(Rect2(c.position.x + c.size.x * 0.3f, c.position.y, c.size.x * 0.35f, c.size.y)), radius, ACCENT));
		}
		return;
	}
	// <meter>: green in the optimum region, yellow next to it, red furthest (HTML Standard 4.10.14).
	const double mn = number_attr(p_dom, box.node, names().min, 0.0);
	const double mx = MAX(mn, number_attr(p_dom, box.node, names().max, 1.0));
	const double v = CLAMP(number_attr(p_dom, box.node, names().value, 0.0), mn, mx);
	const double low = CLAMP(number_attr(p_dom, box.node, names().low, mn), mn, mx);
	const double high = CLAMP(number_attr(p_dom, box.node, names().high, mx), low, mx);
	const double opt = CLAMP(number_attr(p_dom, box.node, names().optimum, (mn + mx) * 0.5), mn, mx);
	int region = 1; // 0 low, 1 middle, 2 high
	if (v < low) {
		region = 0;
	} else if (v > high) {
		region = 2;
	}
	const int opt_region = opt < low ? 0 : (opt > high ? 2 : 1);
	Color color = Color(0.063f, 0.639f, 0.247f, 1.0f);
	if (region != opt_region) {
		color = Math::abs(region - opt_region) == 1 && opt_region != 1 ? Color(0.98f, 0.8f, 0.0f, 1.0f) : (region == 1 ? Color(0.98f, 0.8f, 0.0f, 1.0f) : Color(0.9f, 0.2f, 0.15f, 1.0f));
	}
	const double t = mx > mn ? (v - mn) / (mx - mn) : 0.0;
	if (t > 0.0) {
		r_ops.push_back(make_box(p_box, from_start(Rect2(c.position, Vector2(MAX(c.size.y, (float)t * c.size.x), c.size.y))), radius, color));
	}
}

} // namespace HtmlUI
