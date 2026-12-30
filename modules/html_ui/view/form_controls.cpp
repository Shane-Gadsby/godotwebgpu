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

#include "../layout/layout_frame.h"
#include "../layout/paragraph_cache.h"
#include "../paint/display_list_builder.h"
#include "html_view.h"

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/os/keyboard.h"
#include "core/os/os.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"
#include "servers/text/text_server.h"

namespace HtmlUI {

// ---------------------------------------------------------------------------------------------------------------------
// Small helpers

namespace {

bool is_list_box_select(const Dom &p_dom, NodeId p_select) {
	if (p_dom.has_attribute(p_select, SNAME("multiple"))) {
		return true;
	}
	const String *s = p_dom.get_attribute(p_select, SNAME("size"));
	return s && s->strip_edges().is_valid_int() && s->strip_edges().to_int() > 1;
}

const Color PLACEHOLDER_DEFAULT = Color(0.4588f, 0.4588f, 0.4588f, 1.0f); // #757575
// Chrome 159's selection in the focused field (Linux): a dark blue with white text, a deeper blue in the dark scheme.
const Color SELECTION_DEFAULT = Color(51.0f / 255.0f, 103.0f / 255.0f, 209.0f / 255.0f, 1.0f);
const Color SELECTION_DEFAULT_DARK = Color(11.0f / 255.0f, 63.0f / 255.0f, 169.0f / 255.0f, 1.0f);
const float CARET_BLINK_HALF_PERIOD = 0.53f;

struct Names {
	AttrName input{ "input" }, textarea{ "textarea" }, select{ "select" }, option{ "option" }, optgroup{ "optgroup" }, progress{ "progress" }, meter{ "meter" };
	AttrName button{ "button" }, form{ "form" }, label{ "label" };
	AttrName type{ "type" }, value{ "value" }, checked{ "checked" }, name{ "name" }, disabled{ "disabled" }, readonly{ "readonly" };
	AttrName min{ "min" }, max{ "max" }, step{ "step" }, maxlength{ "maxlength" }, placeholder{ "placeholder" }, selected{ "selected" };
	AttrName for_attr{ "for" }, wrap{ "wrap" }, label_attr{ "label" }, low{ "low" }, high{ "high" }, optimum{ "optimum" }, form_attr{ "form" };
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

bool is_disabled(const Dom &p_dom, NodeId p_node) {
	return (p_dom.get(p_node).state & STATE_DISABLED) || p_dom.has_attribute(p_node, names().disabled);
}

// Writes an attribute without marking style or layout dirty: only the paint changes (a typed value, a range thumb). p_painted: the part that
// shows it, when the control's own paint does not read it.
void write_attr_quiet(HtmlView &p_view, Dom &p_dom, NodeId p_node, const StringName &p_name, const String &p_value, NodeId p_painted = INVALID_NODE) {
	Node &node = p_dom.get_mut(p_node);
	for (uint32_t i = 0; i < node.attributes.size(); i++) {
		Attribute &a = node.attributes[i];
		if (a.name == p_name) {
			if (a.value == p_value) {
				return;
			}
			a.value = p_value;
			p_dom.set_attribute_spans(p_node, i, SourceSpan(), SourceSpan());
			p_view.get_forms().note_changed(p_node); // prepare() works its text out again
			p_dom.note_touched(p_node, p_name); // sync_parts() looks at this control with the next change
			p_dom.mark_dirty(p_painted != INVALID_NODE ? p_painted : p_node, DIRTY_PAINT);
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

// The OS clipboard through the DisplayServer; where the platform has none (headless), a process-wide stand-in so copy and
// paste still work between fields.
static String &fallback_clipboard() {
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
		if (!t) {
			return KIND_TEXT;
		}
		// The type is the attribute's text with the white space around it taken off and in lower case. kind_of() is asked every frame
		// a field has the focus and in paint and key handling, so an ASCII type (every one there is) is compared where it stands, with
		// no string made; one with other characters in it takes the slow way, as it always did.
		const char32_t *c = t->ptr();
		int from = 0, to = t->length();
		while (from < to && c[from] <= 32) {
			from++;
		}
		while (to > from && c[to - 1] <= 32) {
			to--;
		}
		bool ascii = true;
		for (int i = from; i < to; i++) {
			if (c[i] > 127) {
				ascii = false;
				break;
			}
		}
		String slow;
		if (!ascii) {
			slow = t->strip_edges().to_lower();
		}
		const auto is = [&](const char *p_name) {
			if (!ascii) {
				return slow == p_name;
			}
			int i = from;
			for (; i < to && *p_name; i++, p_name++) {
				char32_t ch = c[i];
				if (ch >= 'A' && ch <= 'Z') {
					ch += 'a' - 'A';
				}
				if (ch != (char32_t)*p_name) {
					return false;
				}
			}
			return i == to && !*p_name;
		};
		if (from == to || is("text") || is("password") || is("number") || is("email") || is("search") || is("url") || is("tel")) {
			return KIND_TEXT;
		}
		if (is("checkbox")) {
			return KIND_CHECKBOX;
		}
		if (is("radio")) {
			return KIND_RADIO;
		}
		if (is("range")) {
			return KIND_RANGE;
		}
		if (is("button") || is("submit") || is("reset")) {
			return KIND_BUTTON;
		}
		if (is("date") || is("time") || is("datetime-local") || is("month") || is("week")) {
			return KIND_DATETIME;
		}
		if (is("color")) {
			return KIND_COLOR;
		}
		if (is("file")) {
			return KIND_FILE;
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
	return tag == n.button || tag == n.meter || tag == n.progress || tag == n.select || tag == n.textarea || tag == SNAME("output");
}

// The form element p_node is in or names with `form`, whoever wrote either.
static NodeId enclosing_form(const Dom &p_dom, NodeId p_node) {
	if (const String *id = p_dom.get_attribute(p_node, names().form_attr)) {
		NodeId f = p_dom.get_referenced_element(p_node, StringName(*id));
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

NodeId FormControls::find_form(const Dom &p_dom, NodeId p_node) {
	// A confined mod's control is no part of a form of the game's: not its validity, its submission or its radio groups.
	const NodeId form = enclosing_form(p_dom, p_node);
	return p_dom.reaches_out(p_node, form) ? INVALID_NODE : form;
}

// ---------------------------------------------------------------------------------------------------------------------
// State and values

FormControls::~FormControls() {
}

void FormControls::clear() {
	states.clear();
	parts_version = UINT64_MAX;
	popup_node = INVALID_NODE;
	popup_highlight = INVALID_NODE;
	bubble_node = INVALID_NODE;
	defaults.clear();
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
			states.mark(p_node);
			dom.mark_dirty(p_node, DIRTY_PAINT);
		} else {
			dom.set_text_content(p_node, p_value);
		}
	} else if (toggles) {
		dom.set_attribute(p_node, names().value, p_value);
	} else {
		write_attr_quiet(p_view, dom, p_node, names().value, p_value);
	}
	if (const ComputedStyle *fs = p_view.style_result.get(dom, p_node)) {
		if (fs->field_sizing_content) {
			dom.mark_dirty(p_node, DIRTY_LAYOUT); // field-sizing: content: the box is as big as what is typed
		}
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

// The caret appeared or went (a blink): nothing of the control's value, validity or accessibility changed, only the paint of it.
void FormControls::_touch_caret(HtmlView &p_view, NodeId p_node) {
	p_view.dom.mark_dirty(p_node, DIRTY_PAINT);
	p_view.queue_update();
}

void FormControls::_touch(HtmlView &p_view, NodeId p_node) {
	states.mark(p_node);
	p_view.dom.mark_dirty(p_node, DIRTY_PAINT);
	p_view.queue_update();
	p_view.a11y_mark_dirty(); // the caret and the selection are in the accessibility tree
	if (will_validate(p_view.dom, p_node)) {
		refresh_validity(p_view, p_node);
	}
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
		case KIND_FILE: {
			const Vector<String> files = get_files(p_node);
			return files.is_empty() ? String() : "C:\\fakepath\\" + files[0].get_file();
		}
		case KIND_COLOR: {
			return color_value(dom, p_node); // sanitised: #rrggbb, #rrggbbaa with `alpha`, black when it is none
		}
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
			const String nv = format_number(range_snap(p, v));
			const String *have = dom.get_attribute(p_node, names().value);
			if (have && *have == nv) {
				break; // the value it has: no thumb to move, nothing to repaint or validate
			}
			// What shows the value is where the thumb is: the part before it, not the control, asks to be painted (task 1008).
			const NodeId filled = _find_part(dom, p_node, HTML_FORM_PART("slider-progress"));
			write_attr_quiet(p_view, dom, p_node, names().value, nv, filled);
			parts_wanted = true; // The next update places the thumb. No value of a range is invalid.
			dom.mark_dirty(filled != INVALID_NODE ? filled : p_node, DIRTY_PAINT);
			p_view.queue_update();
			p_view.a11y_mark_dirty();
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
			if (o != p_node && kind_of(dom, o) == KIND_RADIO && attr_of(dom, o, names().name) == group && find_form(dom, o) == form && dom.get(o).inert == dom.get(p_node).inert && (dom.get(o).state & STATE_CHECKED)) {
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
	if (is_list_box_select(p_dom, p_select)) {
		return INVALID_NODE; // a list box starts with nothing selected; only a drop-down picks its first option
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
	return _index_at_frame(p_state, p_state.to_logical.point(p_pos));
}

// The same for a point in the control's own frame (what the lines are measured in).
int FormControls::_index_at_frame(const State &p_state, const Vector2 &p_pos) const {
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
	const uint64_t now = p_view.interaction_msec();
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
	if (form == INVALID_NODE || dom.reaches_out(p_node, form)) {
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
		request_submit(p_view, form, INVALID_NODE);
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
	Key kc = p_event->get_keycode();
	if (frame_vertical(st.flow) && (kc == Key::LEFT || kc == Key::RIGHT || kc == Key::UP || kc == Key::DOWN)) {
		// The arrow keys follow the page, the editing the control's own frame: along the line is up and down in a vertical control, and
		// across the lines left and right. (A number field's up and down keep stepping the value.)
		const bool number = !multiline && (kc == Key::UP || kc == Key::DOWN) && attr_of(dom, p_node, names().type).strip_edges().to_lower() == "number";
		if (!number) {
			const Vector2 page = kc == Key::LEFT ? Vector2(-1, 0) : kc == Key::RIGHT ? Vector2(1, 0)
					: kc == Key::UP													 ? Vector2(0, -1)
																					 : Vector2(0, 1);
			const Vector2 v = st.to_logical.vec(page);
			kc = v.x > 0.5f ? Key::RIGHT : v.x < -0.5f ? Key::LEFT
					: v.y > 0.5f					   ? Key::DOWN
													   : Key::UP;
		}
	}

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
					const String before = _get_text_value(dom, p_node);
					_number_step_key(p_view, p_node, st, down ? -1 : 1);
					if (_get_text_value(dom, p_node) != before) {
						p_view._fire("change", p_node, true, false); // Blink fires `change` with every step, `input` first
					}
					return true;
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
				const int idx = _index_at_frame(st, Vector2(x, l.top + st.line_height * 0.5f));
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
			const int idx = _index_at_frame(st, Vector2(x, st.lines[li].top + st.line_height * 0.5f));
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

// A range's track, the filled part before the thumb, the thumb and the rest of the track: a flex row whose two spacers grow
// by the fraction the value is along the range, so the thumb sits where the value says whatever its own width is.
void FormControls::_sync_range(HtmlView &p_view, NodeId p_node) {
	static const PartSpec specs[] = { { "slider-track", -1 }, { "slider-progress", 0 }, { "slider-thumb", 0 }, { "slider-rest", 0 } };
	LocalVector<NodeId> ids;
	_ensure_parts(p_view, p_node, specs, 4, ids);
	const double mn = number_attr(p_view.dom, p_node, names().min, 0.0);
	const double mx = MAX(mn, number_attr(p_view.dom, p_node, names().max, 100.0));
	const double v = range_value(p_view.dom, p_node);
	const double t = mx > mn ? CLAMP((v - mn) / (mx - mn), 0.0, 1.0) : 0.0;
	_set_part_number(p_view, ids[1], "flex-grow", t);
	_set_part_number(p_view, ids[3], "flex-grow", 1.0 - t);
}

// Along which way a slider's track runs: the track is the control's line, so in a vertical control it runs down the page, or up it in
// a sideways-lr one and in a right-to-left one (the other way round when both), and the minimum is at its start.
static bool range_runs_down(const ComputedStyle *p_style, uint8_t p_frame) {
	const bool rtl = p_style && p_style->direction == DIRECTION_RTL;
	return (p_frame != FRAME_SLR) != rtl;
}

bool FormControls::_range_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event) {
	Dom &dom = p_view.dom;
	const RangeParams p = range_params(dom, p_node);
	const double step = p.any ? (p.max - p.min) / 100.0 : p.step;
	double v = range_value(dom, p_node);
	const double before = v;
	// The track runs right to left in a right-to-left slider, so the arrows point the way the thumb moves (Up and Down do not change).
	const ComputedStyle *rs = p_view._style_of(p_node);
	const bool rtl = rs && rs->direction == DIRECTION_RTL;
	// A vertical slider (Chrome 159): Down moves along a track that runs down the page and Up along one that runs up it; Right adds and Left
	// subtracts, the other way round in sideways-lr, whatever the direction.
	NodeBoxMap::ConstIterator fit = p_view.layout_tree.node_to_box.find(p_node);
	const uint8_t frame = fit ? p_view.layout_tree.boxes[fit->value].frame : (uint8_t)FRAME_H;
	const bool vertical = frame_vertical(frame);
	const bool down = range_runs_down(rs, frame);
	switch (p_event->get_keycode()) {
		case Key::LEFT:
			v += vertical ? (frame == FRAME_SLR ? step : -step) : (rtl ? step : -step);
			break;
		case Key::DOWN:
			v += vertical && !down ? -step : (vertical ? step : -step);
			break;
		case Key::RIGHT:
			v += vertical ? (frame == FRAME_SLR ? -step : step) : (rtl ? -step : step);
			break;
		case Key::UP:
			v += vertical && !down ? step : (vertical ? -step : step);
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
		_sync_range(p_view, p_node);
		_touch(p_view, p_node);
		p_view._fire("input", p_node, true, false);
		p_view._fire("change", p_node, true, false);
	}
	return true;
}

bool FormControls::_set_range_from_point(HtmlView &p_view, NodeId p_node, Vector2 p_point, bool p_fire) {
	Dom &dom = p_view.dom;
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(p_node);
	if (!it) {
		return false;
	}
	const uint8_t frame = p_view.layout_tree.boxes[it->value].frame;
	const bool vertical = frame_vertical(frame);
	// The thumb travels the track less its own width: where the pointer puts its centre is the value.
	Rect2 c = p_view.layout_tree.boxes[it->value].content_rect();
	float thumb_w = 16.0f;
	const NodeId track = _find_part(dom, p_node, HTML_FORM_PART("slider-track"));
	const NodeId thumb = _find_part(dom, p_node, HTML_FORM_PART("slider-thumb"));
	NodeBoxMap::ConstIterator tit = track != INVALID_NODE ? p_view.layout_tree.node_to_box.find(track) : NodeBoxMap::ConstIterator();
	if (tit) {
		c = p_view.layout_tree.boxes[tit->value].content_rect(); // the thumb travels inside the track's border
	}
	NodeBoxMap::ConstIterator hit = thumb != INVALID_NODE ? p_view.layout_tree.node_to_box.find(thumb) : NodeBoxMap::ConstIterator();
	if (hit) {
		const Box &tb = p_view.layout_tree.boxes[hit->value];
		// the margin box: Chrome's thumb overhangs the track (and its border) by two pixels at each end
		thumb_w = vertical ? tb.border_rect.size.y + tb.margin.top + tb.margin.bottom : tb.border_rect.size.x + tb.margin.left + tb.margin.right;
	}
	const float r = thumb_w * 0.5f;
	const float usable = MAX(1.0f, (vertical ? c.size.y : c.size.x) - 2.0f * r);
	const ComputedStyle *rs = p_view._style_of(p_node);
	double t = CLAMP(((vertical ? p_point.y - c.position.y : p_point.x - c.position.x) - r) / usable, 0.0f, 1.0f);
	if (vertical ? !range_runs_down(rs, frame) : (rs && rs->direction == DIRECTION_RTL)) {
		t = 1.0 - t; // the minimum is at the far end
	}
	const RangeParams p = range_params(dom, p_node);
	const double v = range_snap(p, p.min + t * (p.max - p.min));
	const String nv = format_number(v);
	if (nv == format_number(range_value(dom, p_node))) {
		return false;
	}
	write_attr_quiet(p_view, dom, p_node, names().value, nv);
	_sync_range(p_view, p_node);
	_touch(p_view, p_node);
	if (p_fire) {
		p_view._fire("input", p_node, true, false);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Keyboard entry point

bool FormControls::key_down(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event) {
	Dom &dom = p_view.dom;
	if (p_node == INVALID_NODE || !dom.is_alive(p_node) || is_disabled(dom, p_node)) {
		return false;
	}
	if (p_view.rare.is_made() && p_view.rare->context_menu.field != INVALID_NODE && _menu_key(p_view, p_event)) {
		return true; // the context menu of a text field is open: it takes the arrows, Enter and Escape
	}
	const Kind key_kind = kind_of(dom, p_node);
	if (popup_node == p_node && (key_kind == KIND_DATETIME || key_kind == KIND_COLOR)) {
		return _picker_key(p_view, p_node, p_event);
	}
	switch (key_kind) {
		case KIND_DATETIME:
			return _datetime_key(p_view, p_node, p_event);
		case KIND_COLOR:
			return _color_key(p_view, p_node, p_event);
		case KIND_FILE:
			if (p_event->get_keycode() == Key::SPACE || p_event->get_keycode() == Key::ENTER) {
				_open_file_dialog(p_view, p_node);
				return true;
			}
			return false;
		case KIND_TEXT: {
			if (_dl_key(p_view, p_node, p_event)) {
				return true;
			}
			const String before = _get_text_value(dom, p_node);
			const bool handled = _text_key(p_view, p_node, p_event);
			if (_get_text_value(dom, p_node) != before) {
				_dl_refresh(p_view, p_node); // the suggestions follow what is typed
			}
			return handled;
		}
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
				if (kind_of(dom, o) == KIND_RADIO && attr_of(dom, o, names().name) == group && find_form(dom, o) == form && dom.get(o).inert == dom.get(p_node).inert && !is_disabled(dom, o)) {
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

bool FormControls::pad_step(HtmlView &p_view, NodeId p_node, Key p_key) {
	Dom &dom = p_view.dom;
	if (p_node == INVALID_NODE || !dom.is_alive(p_node) || is_disabled(dom, p_node) || popup_node == p_node) {
		return false;
	}
	const bool sideways = p_key == Key::LEFT || p_key == Key::RIGHT;
	bool owns = false;
	switch (kind_of(dom, p_node)) {
		case KIND_RANGE: {
			NodeBoxMap::ConstIterator fit = p_view.layout_tree.node_to_box.find(p_node);
			const bool vertical = fit && frame_vertical(p_view.layout_tree.boxes[fit->value].frame);
			owns = vertical ? !sideways : sideways;
		} break;
		case KIND_SELECT: {
			const String *size = dom.get_attribute(p_node, SNAME("size"));
			const bool list = dom.has_attribute(p_node, SNAME("multiple")) || (size && size->strip_edges().is_valid_int() && size->strip_edges().to_int() > 1);
			owns = sideways && !list;
		} break;
		default:
			break;
	}
	if (!owns) {
		return false;
	}
	Ref<InputEventKey> key;
	key.instantiate();
	key->set_keycode(p_key);
	key->set_pressed(true);
	return key_down(p_view, p_node, key);
}

// ---------------------------------------------------------------------------------------------------------------------
// Pointer

bool FormControls::mouse_press(HtmlView &p_view, NodeId p_node, NodeId p_hit, const Ref<InputEventMouseButton> &p_event) {
	Dom &dom = p_view.dom;
	if (p_event->get_button_index() != MouseButton::LEFT) {
		return false;
	}
	if (context_menu_press(p_view, p_hit)) {
		return true; // an item of the context menu of a text field
	}
	// The resize corner of a textarea or a scrollable box: the drag starts on the part's host.
	if (p_node != INVALID_NODE && dom.is_alive(p_node) && dom.get(p_node).internal && dom.get(p_node).tag == SNAME("-godot-pe-resizer") && dom.get(p_node).parent != INVALID_NODE) {
		return _start_resize(p_view, dom.get(p_node).parent, p_event->get_position());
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
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(node);
	if (!it) {
		return false;
	}
	const Vector2 pos = p_event->get_position() + p_view._scroll_of_ancestors(it->value);
	if (kind == KIND_TEXTAREA && p_hit != INVALID_NODE && dom.get(p_hit).internal && dom.get(p_hit).tag == SNAME("-godot-pe-resizer")) {
		return _start_resize(p_view, node, p_event->get_position());
	}
	switch_skip_click = INVALID_NODE;
	if (kind == KIND_CHECKBOX && dom.has_attribute(node, SNAME("switch"))) {
		_switch_press(p_view, node, p_event->get_position());
		return false; // the press still focuses, activates and clicks as a checkbox's does
	}
	if (kind == KIND_TEXT && p_hit != INVALID_NODE && dom.get(p_hit).internal) {
		const StringName &pt = dom.get(p_hit).tag;
		if (pt == SNAME("-godot-pe-inner-spin-button")) {
			return _spin_press(p_view, node, p_hit, pos);
		}
		const NodeId row = _dl_row_of(dom, p_hit);
		if (row != INVALID_NODE && popup_node == node) {
			_dl_choose(p_view, node, row);
			return true;
		}
		if (pt == SNAME("-godot-pe-calendar-picker-indicator")) {
			// The arrow of a field with suggestions: the list, all of it unless something typed narrows it; a second press closes it.
			p_view.focus_node(node, true);
			if (popup_node == node) {
				close_popup(p_view);
			} else {
				_dl_show(p_view, node, false);
			}
			return true;
		}
		if (pt == SNAME("-godot-pe-search-cancel-button")) {
			// The click clears the field (Blink's SearchFieldCancelButtonElement): on release, over the button, and the field keeps the focus.
			p_view.focus_node(node, true);
			cancel_node = node;
			cancel_part = p_hit;
			return true;
		}
	}
	if (kind == KIND_DATETIME || kind == KIND_COLOR || kind == KIND_FILE) {
		return _picker_press(p_view, node, p_hit, p_event->get_position());
	}
	if (kind == KIND_SELECT) {
		// A click on an option of the open picker chooses it; anywhere else on the select opens or closes the picker.
		if (popup_node == node) {
			for (NodeId o = p_hit; o != INVALID_NODE && o != node; o = dom.get(o).parent) {
				if (dom.get(o).tag == names().option && !dom.get(o).internal) {
					if (_option_usable(dom, o)) {
						select_option(p_view, node, o, true);
						close_popup(p_view);
					}
					return true;
				}
			}
			if (dom.get(p_hit).internal) {
				for (NodeId o = p_hit; o != INVALID_NODE && o != node; o = dom.get(o).parent) {
					if (dom.get(o).tag == SNAME("-godot-pe-picker")) {
						return true; // The picker's own padding or scroll bar.
					}
				}
			}
			close_popup(p_view);
			return true;
		}
		if (is_list_box_select(dom, node)) {
			return _list_press(p_view, node, p_hit, p_event);
		}
		_open_select_popup(p_view, node);
		return true;
	}
	if (kind == KIND_RANGE) {
		State &st = _state(dom, node);
		st.range_dragging = true;
		st.range_changed = _set_range_from_point(p_view, node, pos, true);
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
	const uint64_t now = p_view.interaction_msec();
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

bool FormControls::_switch_press(HtmlView &p_view, NodeId p_node, const Vector2 &p_pos) {
	Dom &dom = p_view.dom;
	const NodeId track = _find_part(dom, p_node, HTML_FORM_PART("switch-track"));
	const NodeId thumb = _find_part(dom, p_node, HTML_FORM_PART("switch-thumb"));
	if (track == INVALID_NODE || thumb == INVALID_NODE || is_disabled(dom, p_node)) {
		return false;
	}
	NodeBoxMap::ConstIterator tr = p_view.layout_tree.node_to_box.find(track);
	NodeBoxMap::ConstIterator th = p_view.layout_tree.node_to_box.find(thumb);
	if (!tr || !th) {
		return false;
	}
	const Box &tb = p_view.layout_tree.boxes[tr->value];
	const Box &hb = p_view.layout_tree.boxes[th->value];
	switch_travel = MAX(0.0f, tb.border_rect.size.x - tb.border.left - tb.border.right - hb.border_rect.size.x - 4.0f);
	switch_start = (p_view.dom.get(p_node).state & STATE_CHECKED) ? switch_travel : 0.0f;
	switch_offset = switch_start;
	switch_press_x = p_pos.x;
	switch_moved = false;
	switch_node = p_node;
	return true;
}

// The thumb follows the pointer once it has moved a few pixels: its transform is set inline, without the transition, until the button is let go.
void FormControls::_switch_drag(HtmlView &p_view, const Vector2 &p_pos) {
	Dom &dom = p_view.dom;
	if (switch_node == INVALID_NODE || !dom.is_alive(switch_node)) {
		switch_node = INVALID_NODE;
		return;
	}
	const float dx = p_pos.x - switch_press_x;
	if (!switch_moved && Math::abs(dx) < 3.0f) {
		return;
	}
	switch_moved = true;
	const ComputedStyle *st = p_view.style_result.get(dom, switch_node);
	const bool rtl = st && st->direction == DIRECTION_RTL;
	switch_offset = CLAMP(switch_start + (rtl ? -dx : dx), 0.0f, switch_travel);
	const NodeId thumb = _find_part(dom, switch_node, HTML_FORM_PART("switch-thumb"));
	if (thumb != INVALID_NODE) {
		_set_part_style(p_view, thumb, vformat("transition:none;transform:translateX(%spx)", String::num((rtl ? -switch_offset : switch_offset), 2)));
	}
}

bool FormControls::take_switch_drag(NodeId p_node) {
	if (switch_skip_click != p_node || p_node == INVALID_NODE) {
		return false;
	}
	switch_skip_click = INVALID_NODE;
	return true;
}

void FormControls::mouse_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event) {
	Dom &dom = p_view.dom;
	if (switch_node != INVALID_NODE) {
		if (!p_event->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
			switch_node = INVALID_NODE;
		} else {
			_switch_drag(p_view, p_event->get_position());
		}
	}
	if (resize_node != INVALID_NODE) {
		if (!p_event->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
			resize_node = INVALID_NODE;
		} else {
			_resize_to(p_view, p_event->get_position());
		}
	}
	if (color_drag_node != INVALID_NODE) {
		if (!p_event->get_button_mask().has_flag(MouseButtonMask::LEFT) || !dom.is_alive(color_drag_node)) {
			color_drag_node = INVALID_NODE;
		} else {
			_color_pointer(p_view, color_drag_node, color_drag_part, p_event->get_position());
		}
	}
	// Events fired below run script, which may add states: walk a copy of the keys.
	LocalVector<NodeId> active;
	const StateMap &const_states = states; // (a walk that writes nothing stamps no state)
	for (const KeyValue<NodeId, State> &kv : const_states) {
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
		NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(node);
		if (!it) {
			continue;
		}
		const Vector2 pos = p_event->get_position() + p_view._scroll_of_ancestors(it->value);
		if (st.range_dragging) {
			if (_set_range_from_point(p_view, node, pos, true)) {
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
	resize_node = INVALID_NODE;
	if (switch_node != INVALID_NODE) {
		const NodeId node = switch_node;
		switch_node = INVALID_NODE;
		if (switch_moved && dom.is_alive(node)) {
			const bool want = switch_offset > switch_travel / 2.0f;
			const NodeId thumb = _find_part(dom, node, HTML_FORM_PART("switch-thumb"));
			if (thumb != INVALID_NODE) {
				_set_part_style(p_view, thumb, String()); // back to the style sheet's position: the thumb slides on from where it was let go
			}
			switch_skip_click = node;
			if (want != ((dom.get(node).state & STATE_CHECKED) != 0)) {
				p_view._set_checked(node, want);
				p_view._fire("input", node, true, false);
				p_view._fire("change", node, true, false);
			}
			p_view.queue_update();
		}
	}
	if (cancel_node != INVALID_NODE) {
		const NodeId node = cancel_node;
		const NodeId part = cancel_part;
		cancel_node = cancel_part = INVALID_NODE;
		NodeBoxMap::ConstIterator pit = p_view.layout_tree.node_to_box.find(part);
		if (dom.is_alive(node) && pit && p_view.layout_tree.boxes[pit->value].border_rect.has_point(p_event->get_position() + p_view._scroll_of_ancestors(pit->value)) && !_get_text_value(dom, node).is_empty()) {
			State &cst = _state(dom, node);
			_write_text_value(p_view, node, String());
			cst.caret = cst.anchor = 0;
			_touch(p_view, node);
			p_view._fire("input", node, true, false);
		}
	}
	if (spin_node != INVALID_NODE) {
		const NodeId node = spin_node;
		spin_node = INVALID_NODE;
		if (spin_stepped && dom.is_alive(node)) {
			p_view._fire("change", node, true, false);
		}
	}
	if (color_drag_node != INVALID_NODE) {
		const NodeId node = color_drag_node;
		color_drag_node = INVALID_NODE;
		if (dom.is_alive(node)) {
			p_view._fire("change", node, true, false);
		}
	}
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
	const Rect2 caret = p_state.to_page.rect(p_state.caret_rect);
	const float x = has_caret ? caret.position.x + scrolled.x : box.position.x;
	const float y = has_caret ? caret.position.y + caret.size.y + scrolled.y : box.position.y + box.size.y;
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
	if (popup_node != INVALID_NODE && p_new != popup_node) {
		close_popup(p_view);
	}
	if (p_view.rare.is_made() && p_view.rare->context_menu.field != INVALID_NODE && p_new != p_view.rare->context_menu.field) {
		context_menu_close(p_view);
	}
	for (const NodeId n : { p_old, p_new }) {
		if (n != INVALID_NODE && dom.is_alive(n) && kind_of(dom, n) == KIND_DATETIME) {
			_state(dom, n).dt_typed = String();
			_sync_datetime(p_view, n); // the active field shows or hides its highlight
		}
	}
	if (bubble_node != INVALID_NODE && p_new != bubble_node) {
		hide_bubble(p_view); // the message goes when the focus does
	}
	if (p_old != INVALID_NODE && dom.is_alive(p_old) && will_validate(dom, p_old)) {
		// Leaving a control whose value the user changed: :user-invalid and :user-valid apply from here on.
		State &os = _state(dom, p_old);
		if (os.edited_since_focus) {
			os.interacted = true;
			os.edited_since_focus = false;
		}
		update_validity(p_view, p_old);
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
	const bool ime_test = p_view.rare.is_made() && p_view.rare->ime_test_override;
	if (ime_test) {
		t = p_view.rare->ime_test_text;
		sel = p_view.rare->ime_test_selection;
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
	if (w && !ime_test && !w->has_focus() && !t.is_empty()) {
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
	Vector<Rect2> rects;
	if (st) {
		for (const Rect2 &r : st->ime_rects) {
			rects.push_back(st->to_page.rect(r));
		}
	}
	return rects;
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

// Blink's spin button: the press steps once, the first repeat comes after 250 ms and the rest every 50 ms while the button is held.
bool FormControls::_spin_press(HtmlView &p_view, NodeId p_control, NodeId p_part, const Vector2 &p_pos) {
	const int half = _spin_half(p_view, p_part, p_pos);
	p_view.focus_node(p_control, true);
	if (is_disabled(p_view.dom, p_control) || has_attr(p_view.dom, p_control, names().readonly) || half == 0) {
		return true;
	}
	spin_node = p_control;
	spin_dir = half;
	spin_clock = 0.0;
	spin_next = 0.25;
	spin_stepped = true;
	_number_step_key(p_view, p_control, _state(p_view.dom, p_control), half);
	return true;
}

// -1 for the lower half of the spin button (down), 1 for the upper (up), 0 when the part has no box.
int FormControls::_spin_half(HtmlView &p_view, NodeId p_part, const Vector2 &p_pos) const {
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(p_part);
	if (!it) {
		return 0;
	}
	const Rect2 r = p_view.layout_tree.boxes[it->value].border_rect;
	return p_pos.y < r.position.y + r.size.y / 2.0f ? 1 : -1;
}

void FormControls::hover_parts(HtmlView &p_view, NodeId p_node, const Vector2 &p_pos) {
	Dom &dom = p_view.dom;
	NodeId part = INVALID_NODE;
	if (p_node != INVALID_NODE && dom.is_alive(p_node) && dom.get(p_node).internal && dom.get(p_node).tag == SNAME("-godot-pe-inner-spin-button")) {
		part = p_node;
	}
	static const StringName half_attr("data-godot-half");
	if (part == INVALID_NODE) {
		if (spin_hover_part != INVALID_NODE && dom.is_alive(spin_hover_part) && dom.has_attribute(spin_hover_part, half_attr)) {
			dom.remove_attribute(spin_hover_part, half_attr);
		}
		spin_hover_part = INVALID_NODE;
		return;
	}
	if (spin_hover_part != INVALID_NODE && spin_hover_part != part && dom.is_alive(spin_hover_part) && dom.has_attribute(spin_hover_part, half_attr)) {
		dom.remove_attribute(spin_hover_part, half_attr);
	}
	spin_hover_part = part;
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(part);
	const Vector2 pos = it ? p_pos + p_view._scroll_of_ancestors(it->value) : p_pos;
	const String want = _spin_half(p_view, part, pos) > 0 ? "up" : "down";
	const String *cur = dom.get_attribute(part, half_attr);
	if (!cur || *cur != want) {
		dom.set_attribute(part, half_attr, want);
	}
}

void FormControls::tick(HtmlView &p_view, double p_delta) {
	if (p_view.rare.is_made() && p_view.rare->context_menu.paste_field != INVALID_NODE) {
		_paste_poll(p_view); // a paste from the context menu that waits for the clipboard (the web)
	}
	if (spin_node != INVALID_NODE) {
		if (!p_view.dom.is_alive(spin_node)) {
			spin_node = INVALID_NODE;
		} else {
			spin_clock += p_delta;
			while (spin_node != INVALID_NODE && spin_clock >= spin_next) {
				spin_next += 0.05;
				_number_step_key(p_view, spin_node, _state(p_view.dom, spin_node), spin_dir);
			}
		}
	}
	if (bubble_node != INVALID_NODE && p_view.interaction_msec() - bubble_started_ms > 6000) {
		hide_bubble(p_view);
	}
	if (!p_view._alive(p_view.focused)) {
		return;
	}
	const NodeId node = p_view.focused.id;
	if (!is_text_field(p_view.dom, node)) {
		return;
	}
	State *st = states.peek(node); // (the blink and the IME position are not what prepare() works the text out from)
	if (!st || st->generation != p_view.dom.get(node).generation) {
		return;
	}
	st->blink += p_delta;
	if (!caret_blink_enabled) {
		st->blink = 0.0;
		if (!st->caret_on) {
			st->caret_on = true;
			_touch_caret(p_view, node);
		}
	} else if (st->blink >= CARET_BLINK_HALF_PERIOD) {
		st->blink = Math::fmod(st->blink, (double)CARET_BLINK_HALF_PERIOD);
		st->caret_on = !st->caret_on;
		if (st->anchor == st->caret) {
			_touch_caret(p_view, node); // a blink repaints the field: no validity, no accessibility tree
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

bool FormControls::get_text_access(const Dom &p_dom, NodeId p_node, TextAccess &r_access) const {
	if (!is_text_field(p_dom, p_node)) {
		return false;
	}
	const State *st = _find_state(p_dom, p_node);
	if (!st || !st->full.is_valid() || !st->shaped_ok || st->lines.is_empty()) {
		return false;
	}
	r_access = TextAccess();
	r_access.full = st->full;
	r_access.line_height = st->line_height;
	r_access.multiline = kind_of(p_dom, p_node) == KIND_TEXTAREA;
	if (st->placeholder_shown) {
		// The placeholder is not the field's text: one empty line, and the caret in it.
		r_access.shown = String();
		TextAccess::Line a;
		a.origin = st->to_page.rect(Rect2(st->lines[0].x, st->lines[0].top, st->lines[0].width, st->line_height)).position;
		r_access.lines.push_back(a);
		r_access.caret = 0;
		r_access.anchor = 0;
	} else {
		r_access.shown = st->shown;
		const int len = st->shown.length();
		for (const Line &l : st->lines) {
			TextAccess::Line a;
			a.start = l.start;
			// A line that ends in a hard break holds the break in its range; the assistive technology adds its own.
			a.end = (l.end > l.start && l.end <= len && st->shown[l.end - 1] == '\n') ? l.end - 1 : l.end;
			a.origin = st->to_page.rect(Rect2(l.x, l.top, l.width, st->line_height)).position;
			a.width = l.width;
			r_access.lines.push_back(a);
		}
		// With a composition the pre-edit text is in `shown`, at the caret.
		const int shift = st->has_ime ? CLAMP(st->ime_selection.x, 0, st->ime_text.length()) : 0;
		r_access.caret = CLAMP(st->caret + shift, 0, len);
		r_access.anchor = st->has_ime ? r_access.caret : CLAMP(st->anchor, 0, len);
	}
	uint64_t h = st->shown.hash();
	for (const TextAccess::Line &l : r_access.lines) {
		h = hash_murmur3_one_32((uint32_t)l.start, (uint32_t)h);
		h = hash_murmur3_one_32((uint32_t)l.end, (uint32_t)h);
		h = hash_murmur3_one_real(l.origin.x, (uint32_t)h);
		h = hash_murmur3_one_real(l.origin.y, (uint32_t)h);
	}
	r_access.signature = h;
	return true;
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
		control = dom.get_referenced_element(p_label, StringName(*target));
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
	if (control == INVALID_NODE || control == p_clicked || is_disabled(dom, control) || dom.reaches_out(p_label, control)) {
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

void FormControls::prepare(const Dom &p_dom, const StyleResult &p_styles, LayoutTree &p_tree, NodeId p_focused, bool p_layout_fresh, uint32_t p_style_stamp, bool p_force) {
	// Whether anything a control's text is worked out from may have changed since the last time: the layout, the document's content (a
	// value or placeholder written by a script, an option), a computed style, which control has the focus, or a new tree. When none did,
	// only a control something stamped (the user typed in it, moved its caret, scrolled it) or whose box moved is worked out again.
	const bool stable = prepared && !p_force && !p_layout_fresh && prepared_tree == &p_tree && text_boxes_tree == &p_tree && prepared_content_version == p_dom.get_content_version() && prepared_style_stamp == p_style_stamp && prepared_focus == p_focused;
	prepared = false;
	// Forget the state of elements that are gone (only a change of the document can make one).
	if (!stable) {
		LocalVector<NodeId> dead;
		const StateMap &const_states = states;
		for (const KeyValue<NodeId, State> &kv : const_states) {
			if (!p_dom.is_alive(kv.key, kv.value.generation)) {
				dead.push_back(kv.key);
			}
		}
		for (NodeId n : dead) {
			states.erase(n);
		}
	}
	if (!TextServerManager::get_singleton() || TextServerManager::get_singleton()->get_primary_interface().is_null()) {
		return;
	}
	// The boxes of the text controls are looked for when the layout made a new tree (or another one); between layouts they are the same.
	if (p_layout_fresh || text_boxes_tree != &p_tree) {
		text_boxes.clear();
		text_boxes_tree = &p_tree;
		for (uint32_t b = 1; p_dom.has_seen_text_control() && b < p_tree.boxes.size(); b++) { // (a page that never made a field has none to look for)
			const Box &box = p_tree.boxes[b];
			if (box.type != BOX_REPLACED || box.node == INVALID_NODE || box.anonymous || box.pseudo != PSEUDO_ELEMENT_NONE || !p_dom.is_alive(box.node)) {
				continue;
			}
			const Kind kind = kind_of(p_dom, box.node);
			if (kind == KIND_TEXT || kind == KIND_TEXTAREA || kind == KIND_BUTTON || kind == KIND_SELECT) {
				text_boxes.push_back(b);
			}
		}
	}
	for (const BoxId b : text_boxes) {
		if (b >= p_tree.boxes.size()) {
			continue;
		}
		Box &box = p_tree.boxes[b];
		if (box.type != BOX_REPLACED || box.node == INVALID_NODE || !p_dom.is_alive(box.node)) {
			continue;
		}
		if (stable) {
			const State *known = states.peek(box.node);
			if (known && known->generation == p_dom.get(box.node).generation && !states.is_stale(*known) && known->built_style == box.style && known->built_rect == box.border_rect && box.text_fragments.size() >= known->lines.size() && (known->shaped_ok || !box.style)) {
				continue; // as it was built: the text, the caret and the selection are what they were
			}
		}
		const Kind kind = kind_of(p_dom, box.node);
		State &st = _state(p_dom, box.node);
		_build_text(p_dom, p_styles, p_tree, b, box.node, kind, st, p_focused);
		st.built_style = box.style;
		st.built_rect = box.border_rect;
		states.built(st);
	}
	prepared = true;
	prepared_tree = &p_tree;
	prepared_content_version = p_dom.get_content_version();
	prepared_style_stamp = p_style_stamp;
	prepared_focus = p_focused;
}

// The grapheme boundaries of a shaped line, as x offsets from its visual left edge (0 first, the width last).
static Vector<float> _grapheme_boundaries(TextServer *p_ts, const RID &p_line) {
	Vector<float> out;
	out.push_back(0.0f);
	const Glyph *glyphs = p_ts->shaped_text_get_glyphs(p_line);
	const int count = p_ts->shaped_text_get_glyph_count(p_line);
	float x = 0.0f;
	for (int i = 0; i < count; i++) {
		x += glyphs[i].advance * MAX(1, (int)glyphs[i].repeat);
		if (i + 1 >= count || glyphs[i + 1].count > 0) {
			out.push_back(x);
		}
	}
	return out;
}

// text-overflow: ellipsis on a text control: the lines were laid out as for a clip; here the part that does not fit is cut at a
// grapheme boundary and an ellipsis fragment follows the lines, on the inline-end side (before the text for a right-to-left field).
void FormControls::_apply_ellipsis(Box &p_box, State &p_state, const ComputedStyle &p_style, bool p_active) {
	TextServer *ts = TS.ptr();
	while (p_box.text_fragments.size() > p_state.lines.size()) {
		const int last = p_box.text_fragments.size() - 1;
		if (p_box.text_fragments[last].shaped.is_valid()) {
			HtmlUI::paragraph_cache_release(p_box.text_fragments[last].shaped);
		}
		p_box.text_fragments.remove_at(last);
	}
	p_state.ell_active = false;
	p_state.ell_lines.clear();
	if (!p_active || p_state.lines.is_empty() || p_box.text_fragments.is_empty()) {
		return;
	}
	Ref<Font> font = FontResolver::resolve(p_style);
	if (font.is_null()) {
		return;
	}
	const int size = MAX(1, (int)Math::round(p_style.font_size));
	const Rect2 &content = p_state.content;
	const bool rtl = p_style.direction == DIRECTION_RTL;
	// One line (an input) or every line wider than the box (a textarea that does not wrap): cut at a grapheme boundary, the ellipsis on
	// the inline-end side.
	for (int li = 0; li < p_state.lines.size() && li < p_box.text_fragments.size(); li++) {
		const Line &line = p_state.lines[li];
		if (line.width <= content.size.x + 0.01f) {
			continue;
		}
		RID dots = ts->create_shaped_text();
		ts->shaped_text_add_string(dots, String::chr(0x2026), font->get_rids(), size, font->get_opentype_features(), String());
		const float dots_w = (float)ts->shaped_text_get_width(dots);
		const Vector<float> bounds = _grapheme_boundaries(ts, line.rid);
		const float room = MAX(0.0f, content.size.x - dots_w);
		float cut = 0.0f;
		Rect2 clip;
		if (!rtl) {
			for (int i = 0; i < bounds.size(); i++) {
				if (bounds[i] <= room + 0.01f) {
					cut = bounds[i];
				}
			}
			clip = Rect2(content.position.x, line.top, cut, p_state.line_height);
		} else {
			cut = line.width;
			const float want = line.width - room;
			for (int i = bounds.size() - 1; i >= 0; i--) {
				if (bounds[i] >= want - 0.01f) {
					cut = bounds[i];
				}
			}
			const float left = line.x + cut;
			clip = Rect2(left, line.top, MAX(0.0f, content.position.x + content.size.x - left), p_state.line_height);
		}
		if (p_state.lines.size() == 1) {
			// An input: the clip is the whole content height, as it always was.
			clip.position.y = content.position.y;
			clip.size.y = content.size.y;
			p_state.ell_clip = clip;
		}
		TextFragment f;
		f.shaped = dots;
		f.text_start = f.text_end = 0;
		const TextFragment &first = p_box.text_fragments[li];
		const float x = rtl ? line.x + cut - dots_w : line.x + cut;
		f.rect = Rect2(x, first.rect.position.y, dots_w, first.rect.size.y);
		f.baseline = first.baseline;
		p_box.text_fragments.push_back(f);
		State::EllLine el;
		el.line = li;
		el.clip = clip;
		p_state.ell_lines.push_back(el);
		if (li == 0) {
			p_state.ell_clip = clip;
		}
	}
	p_state.ell_active = !p_state.ell_lines.is_empty();
}

void FormControls::_build_text(const Dom &p_dom, const StyleResult &p_styles, LayoutTree &p_tree, BoxId p_box, NodeId p_node, Kind p_kind, State &p_state, NodeId p_focused) {
	cost_stats.text_builds++;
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
			if (value.is_empty() && !p_dom.has_attribute(p_node, names().value)) { // value="" is an empty label, not the default one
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

	// Geometry. A control that runs down the page (vertical-rl, vertical-lr, sideways-*) is worked out in its own frame, as a horizontal one,
	// and turned into the page's where it is drawn, hit and measured: `to_logical` maps the page to that frame (box-relative), `to_page` back.
	st.flow = box.frame;
	st.to_logical = FrameXf();
	st.to_page = FrameXf();
	if (frame_vertical(st.flow)) {
		FrameXf shift;
		shift.tx = -box.border_rect.position.x;
		shift.ty = -box.border_rect.position.y;
		st.to_logical = shift.then(physical_to_frame(st.flow, box.border_rect.size));
		st.to_page = st.to_logical.inverse();
	}
	Rect2 content = st.to_logical.rect(box.content_rect());
	if (p_kind == KIND_TEXT && box.field_parts) {
		// The number spin button and the search cancel button take their room at the inline end of the text field's content box.
		const bool rtl = style->direction == DIRECTION_RTL;
		float reserved = 0.0f;
		for (NodeId c = p_dom.get(p_node).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
			if (!p_dom.get(c).internal || p_dom.get(c).type != NODE_ELEMENT) {
				continue;
			}
			const StringName &t = p_dom.get(c).tag;
			if (t != SNAME("-godot-pe-inner-spin-button") && t != SNAME("-godot-pe-search-cancel-button") && t != SNAME("-godot-pe-calendar-picker-indicator")) {
				continue;
			}
			NodeBoxMap::ConstIterator pit = p_tree.node_to_box.find(c);
			if (!pit) {
				continue;
			}
			const Box &pb = p_tree.boxes[pit->value];
			const Rect2 part = st.to_logical.rect(pb.border_rect);
			const EdgeSizes part_margin = st.to_logical.edges(pb.margin);
			if (rtl) {
				reserved = MAX(reserved, part.position.x + part.size.x + part_margin.right - content.position.x);
			} else {
				reserved = MAX(reserved, content.position.x + content.size.x - (part.position.x - part_margin.left));
			}
		}
		reserved = CLAMP(reserved, 0.0f, content.size.x);
		content.size.x -= reserved;
		if (rtl) {
			content.position.x += reserved;
		}
	}
	const bool geometry_changed = content.size != st.content.size || Math::abs(content.position.x - st.content.position.x) > 0.01f || Math::abs(content.position.y - st.content.position.y) > 0.01f;
	st.content = content;

	// Colours (pseudo-element styles read here: paint has no style result).
	st.text_color = style->color;
	st.caret_color = style->inherited_ui().caret_auto ? style->color : style->inherited_ui().caret_color;
	st.placeholder_color = PLACEHOLDER_DEFAULT;
	st.selection_bg = style->scheme_dark ? SELECTION_DEFAULT_DARK : SELECTION_DEFAULT;
	st.selection_fg = Color(1, 1, 1, 1);
	st.find_bg = find_match_background(&p_styles, p_node, false);
	st.find_current_bg = find_match_background(&p_styles, p_node, true);
	st.has_selection_fg = true;
	if (const ComputedStyle *ph = p_styles.get_pseudo(p_node, PSEUDO_ELEMENT_PLACEHOLDER)) {
		st.placeholder_color = ph->color;
	}
	if (const ComputedStyle *sel = p_styles.get_pseudo(p_node, PSEUDO_ELEMENT_SELECTION)) {
		// An author ::selection replaces both of Chrome's colours: the background it gives (none when it gives none) and the text colour it
		// gives, else the field's own.
		st.selection_bg = sel->background_color;
		st.selection_fg = sel->color;
		st.has_selection_fg = sel->color != style->color;
	}

	// (Re)shape when the text, the width or the layout changed.
	const bool mine = st.full.is_valid() && box.paragraph == st.full;
	// Not every layout shapes it again: only what shaping reads can (the font, the size, the line height, the writing mode), and a box the
	// layout made new has no paragraph of ours (!mine). The ellipsis, the scroll and the rectangles below are made again every time.
	State::ShapeKey key;
	key.font = FontResolver::resolve(*style);
	key.font_size = style->font_size;
	key.line_height = multiline ? style->computed_line_height() : 0.0f;
	key.writing_mode = (uint8_t)style->writing_mode;
	key.text_orientation = (uint8_t)style->text_orientation;
	key.text_wrap_mode = (uint8_t)style->text_wrap_mode;
	key.nowrap = multiline && attr_of(p_dom, p_node, names().wrap).to_lower() == "off";
	const bool rebuild = !mine || !(key == st.shape_key) || shown != st.shown || (multiline && Math::abs(content.size.x - st.built_width) > 0.01f) || !st.shaped_ok || box.text_fragments.size() < st.lines.size();
	if (rebuild) {
		st.shape_key = key;
		if (mine) {
			for (int i = 0; i < box.text_fragments.size(); i++) {
				if (box.text_fragments[i].shaped.is_valid()) {
					HtmlUI::paragraph_cache_release(box.text_fragments[i].shaped);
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

		Ref<Font> font = key.font;
		if (font.is_null()) {
			st.selection_rects.clear();
			st.ime_rects.clear();
			st.caret_rect = Rect2();
			return;
		}
		const int size = MAX(1, (int)Math::round(style->font_size));
		// The primary face's metrics, as the layout measures them (Font::get_ascent() is the maximum over the fallback faces too, which a
		// text field's line is not: it would sit a pixel or two off the line the layout made room for).
		float asc = 0.0f, desc = 0.0f;
		{
			TypedArray<RID> rids = font->get_rids();
			if (!rids.is_empty()) {
				const float k = style->font_size / 1000.0f;
				asc = Math::round(ts->font_get_ascent(rids[0], 1000) * k);
				desc = Math::round(ts->font_get_descent(rids[0], 1000) * k);
			} else {
				asc = Math::round(font->get_ascent(size));
				desc = Math::round(font->get_descent(size));
			}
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
		{
			// A vertical-rl or vertical-lr control with upright characters shapes them apart with the font's vertical forms (the `vert` feature: brackets,
			// the long vowel mark and the small kana of Japanese turn to their vertical forms), as the layout does for text of the page; they are not kerned.
			const bool upright_runs = (style->writing_mode == WRITING_MODE_VERTICAL_RL || style->writing_mode == WRITING_MODE_VERTICAL_LR) && style->text_orientation != TEXT_ORIENTATION_SIDEWAYS;
			if (!upright_runs || shown.is_empty()) {
				ts->shaped_text_add_string(full, shown, font->get_rids(), size, font->get_opentype_features(), String());
			} else {
				const int n = shown.length();
				int from = 0;
				while (from < n) {
					const bool upright = char_is_upright(shown[from], style->text_orientation);
					int to = from + 1;
					while (to < n && char_is_upright(shown[to], style->text_orientation) == upright) {
						to++;
					}
					Dictionary features = font->get_opentype_features();
					if (upright) {
						features["vert"] = 1;
						features["kern"] = 0;
					}
					ts->shaped_text_add_string(full, shown.substr(from, to - from), font->get_rids(), size, features, String());
					from = to;
				}
			}
		}
		box.paragraph = full;
		st.full = full;

		const int len = shown.length();
		Vector<Vector2i> ranges;
		if (multiline) {
			// A textarea does not wrap with wrap=off, nor with white-space: pre or nowrap (Chrome), which then scroll sideways.
			const bool nowrap = attr_of(p_dom, p_node, names().wrap).to_lower() == "off" || style->text_wrap_mode == TEXT_NOWRAP;
			const PackedInt32Array br = ts->shaped_text_get_line_breaks(full, nowrap ? 1e9 : MAX(1.0f, content.size.x), 0, TextServer::BREAK_MANDATORY | TextServer::BREAK_WORD_BOUND | TextServer::BREAK_ADAPTIVE); // (BREAK_GRAPHEME_BOUND breaks anywhere: a word moves to the next line whole, and only one wider than the line is broken)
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

	// text-overflow: ellipsis (Chrome: a field that is being edited clips instead).
	bool ellipsize = !multiline && style->misc().text_overflow == TEXT_OVERFLOW_ELLIPSIS && !(editable && focused) && !st.has_ime && !st.lines.is_empty() && st.text_width > content.size.x + 0.01f;
	if (multiline && style->misc().text_overflow == TEXT_OVERFLOW_ELLIPSIS && !(editable && focused) && !st.has_ime) {
		for (const Line &l : st.lines) {
			ellipsize = ellipsize || l.width > content.size.x + 0.01f;
		}
	}

	// Scroll, so the caret is visible.
	const int caret_disp = st.has_ime ? st.caret + CLAMP(st.ime_selection.x, 0, st.ime_text.length()) : (st.placeholder_shown ? 0 : st.caret);
	for (int i = 0; i < st.lines.size(); i++) {
		st.lines.write[i].x = content.position.x;
	}
	if (!multiline) {
		const float cw = content.size.x;
		if (ellipsize) {
			st.scroll_x = 0.0f; // a field that lost the focus shows its start again
		}
		const float max_scroll = MAX(0.0f, st.text_width + 1.0f - cw);
		if (editable && focused && (st.want_scroll || geometry_changed)) {
			float caret_x = 0.0f;
			if (!st.lines.is_empty() && st.lines[0].rid.is_valid()) {
				caret_x = (float)ts->shaped_text_get_carets(st.lines[0].rid, CLAMP(caret_disp, 0, st.shown.length())).l_caret.position.x;
			}
			if (caret_x < st.scroll_x) {
				st.scroll_x = caret_x;
			}
			if (caret_x > st.scroll_x + cw - 1.0f) {
				st.scroll_x = caret_x - cw + 1.0f;
			}
		}
		st.scroll_x = CLAMP(st.scroll_x, 0.0f, max_scroll);
		float offset = -st.scroll_x;
		if (ellipsize) {
			// The line starts at its inline-start edge and overflows at the other end.
			offset = style->direction == DIRECTION_RTL ? cw - st.text_width : 0.0f;
		} else if (st.text_width <= cw) {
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
			if (ellipsize && style->direction == DIRECTION_RTL) {
				st.lines.write[i].x = content.position.x + content.size.x - st.lines[i].width; // a line starts at its inline-start edge
			}
		}
	}
	if (focused) {
		st.want_scroll = false;
	}
	const bool prev_ell = st.ell_active;
	struct PrevFrag {
		Rect2 rect;
		float baseline = 0.0f;
		RID shaped;
		bool ellipsis = false;
	};
	LocalVector<PrevFrag> prev_frags;
	if (!rebuild) {
		prev_frags.resize(box.text_fragments.size());
		for (int i = 0; i < box.text_fragments.size(); i++) {
			const TextFragment &f = box.text_fragments[i];
			prev_frags[i] = { f.rect, f.baseline, f.shaped, f.ellipsis };
		}
	}
	for (int i = 0; i < st.lines.size() && i < box.text_fragments.size(); i++) {
		const Line &l = st.lines[i];
		TextFragment &f = box.text_fragments.write[i];
		f.rect = Rect2(l.x, l.top, l.width, st.line_height);
		f.baseline = l.top + Math::floor((st.line_height - st.text_height) * 0.5f) + st.ascent;
		if (st.flow == FRAME_LR) {
			// vertical-lr: glyphs turn a quarter clockwise, so a line's over side is the frame's bottom (the page's right); the half-leading's floor goes there
			// (layout/inline_layout.cpp does the same for the lines it makes) and the baseline is the descent up from it.
			f.baseline = l.top + (st.line_height - st.text_height) - Math::floor((st.line_height - st.text_height) * 0.5f) + (st.text_height - st.ascent);
		}
	}
	_apply_ellipsis(box, st, *style, ellipsize);
	if (frame_vertical(st.flow)) {
		// The lines were placed in the control's own frame; the fragments are the page's (layout/layout_frame.cpp's map_frame_subtree() does
		// the same to the ones the layout makes): every glyph sideways, on the alphabetic baseline.
		// A vertical-rl or vertical-lr control with `text-orientation: mixed` (the default) sets its CJK characters upright, as the layout does
		// for text of the page: the line keeps to the central baseline, and the characters that lie sideways sit on the alphabetic one, where
		// the glyphs of a field always were. The paint reads the characters from the box's text.
		const bool upright_ok = (style->writing_mode == WRITING_MODE_VERTICAL_RL || style->writing_mode == WRITING_MODE_VERTICAL_LR) && style->text_orientation != TEXT_ORIENTATION_SIDEWAYS;
		if (upright_ok) {
			p_tree.boxes[p_box].text = shown;
		}
		const float half_lead = (2.0f * st.ascent - st.text_height) * 0.5f * (st.flow == FRAME_LR ? -1.0f : 1.0f);
		for (int i = 0; i < box.text_fragments.size(); i++) {
			TextFragment &f = box.text_fragments.write[i];
			const float alpha_frame = f.baseline;
			f.rect = st.to_page.rect(f.rect);
			bool now_x = f.baseline_x;
			st.to_page.baseline(alpha_frame, false, f.baseline, now_x);
			f.baseline_x = now_x;
			f.flow = st.flow;
			f.set_alpha_baseline(f.baseline);
			f.central = false;
			f.orientation = TEXT_ORIENTATION_SIDEWAYS;
			if (upright_ok) {
				bool central_x = false;
				st.to_page.baseline(alpha_frame - half_lead, false, f.baseline, central_x);
				f.central = true;
				f.orientation = style->text_orientation;
			}
		}
	}
	bool frags_changed = rebuild || st.ell_active != prev_ell || (int)prev_frags.size() != box.text_fragments.size();
	for (int i = 0; !frags_changed && i < box.text_fragments.size(); i++) {
		const TextFragment &f = box.text_fragments[i];
		const PrevFrag &pf = prev_frags[i];
		frags_changed = f.rect != pf.rect || f.baseline != pf.baseline || f.shaped != pf.shaped || f.ellipsis != pf.ellipsis;
	}
	if (frags_changed) {
		p_tree.damage.mark_subtree(p_box);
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

bool FormControls::find_text(const Dom &p_dom, NodeId p_node, String &r_text) const {
	const Kind kind = kind_of(p_dom, p_node);
	if (kind != KIND_TEXT && kind != KIND_TEXTAREA) {
		return false;
	}
	const State *st = _find_state(p_dom, p_node);
	const bool password = kind == KIND_TEXT && p_dom.get_attribute(p_node, names().type) && p_dom.get_attribute(p_node, names().type)->strip_edges().to_lower() == "password";
	if (st && st->shaped_ok) {
		if (password && !st->placeholder_shown) {
			return false; // the bullets are not text
		}
		r_text = st->shown; // the string the lines were cut from, so a match's offsets are the ones paint reads (the placeholder, while it shows: Chrome finds it)
		return true;
	}
	r_text = _get_text_value(p_dom, p_node);
	if (r_text.is_empty()) {
		r_text = attr_of(p_dom, p_node, names().placeholder);
	} else if (password) {
		return false;
	}
	return true;
}

bool FormControls::paint_control(const Dom &p_dom, const LayoutTree &p_tree, BoxId p_box, Vector<PaintOp> &r_ops, const FindHighlights *p_find) const {
	const Box &box = p_tree.boxes[p_box];
	if (box.type != BOX_REPLACED || box.node == INVALID_NODE || !p_dom.is_alive(box.node)) {
		return false;
	}
	const Kind kind = kind_of(p_dom, box.node);
	switch (kind) {
		case KIND_TEXT:
		case KIND_TEXTAREA:
		case KIND_BUTTON:
			_paint_text(p_dom, p_tree, p_box, kind, r_ops, p_find);
			return true;
		default:
			return false;
	}
}

void FormControls::_paint_text(const Dom &p_dom, const LayoutTree &p_tree, BoxId p_box, Kind p_kind, Vector<PaintOp> &r_ops, const FindHighlights *p_find) const {
	const Box &box = p_tree.boxes[p_box];
	const State *st = _find_state(p_dom, box.node);
	if (!st || !st->shaped_ok) {
		return;
	}
	// What the state measured in the control's frame goes to the page where it is drawn.
	auto R = [&](const Rect2 &p_rect) { return st->to_page.rect(p_rect); };
	push_clip_op(r_ops, p_box, R(st->content));
	// Find in page: Chrome's yellow behind each match of the value, orange behind the current one, under the selection and the text.
	if (p_find) {
		if (const Vector<FindRange> *ranges = p_find->boxes.getptr(p_box)) {
			TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
			for (const FindRange &fr : *ranges) {
				for (const Line &l : st->lines) {
					const int s = MAX(fr.start, l.start), e = MIN(fr.end, l.end);
					if (ts && s < e && l.rid.is_valid()) {
						for (const Vector2 &x : ts->shaped_text_get_selection(l.rid, s, e)) {
							r_ops.push_back(make_box(p_box, R(Rect2(l.x + x.x, l.top, x.y - x.x, st->line_height)), 0.0f, fr.current ? st->find_current_bg : st->find_bg));
						}
					}
				}
			}
		}
	}
	for (const Rect2 &r : st->selection_rects) {
		r_ops.push_back(make_box(p_box, R(r), 0.0f, st->selection_bg));
	}
	const Color color = st->placeholder_shown ? st->placeholder_color : st->text_color;
	const int line_count = MIN(st->lines.size(), box.text_fragments.size()); // after them, the ellipses of text-overflow
	for (int i = 0; i < line_count; i++) {
		const Rect2 *clip = nullptr;
		for (const State::EllLine &el : st->ell_lines) {
			if (el.line == i) {
				clip = &el.clip;
			}
		}
		if (clip) {
			push_clip_op(r_ops, p_box, R(*clip));
		}
		PaintOp op;
		op.type = PAINT_TEXT;
		op.box = p_box;
		op.text_fragment = i;
		op.color = color;
		r_ops.push_back(op);
		if (clip) {
			pop_clip_op(r_ops);
		}
	}
	for (int k = 0; k < st->ell_lines.size(); k++) {
		PaintOp op;
		op.type = PAINT_TEXT;
		op.box = p_box;
		op.text_fragment = line_count + k;
		op.color = color;
		r_ops.push_back(op);
	}
	if (st->has_selection_fg) {
		for (const Rect2 &r : st->selection_rects) {
			push_clip_op(r_ops, p_box, R(r));
			for (int i = 0; i < line_count; i++) {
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
		r_ops.push_back(make_box(p_box, R(r), 0.0f, st->text_color));
	}
	const bool readonly = has_attr(p_dom, box.node, names().readonly);
	if ((p_kind == KIND_TEXT || p_kind == KIND_TEXTAREA) && st->focused && st->caret_on && st->caret == st->anchor && !readonly && st->caret_rect.size.y > 0.0f && !(st->has_ime && st->ime_selection.y > 0)) {
		r_ops.push_back(make_box(p_box, R(st->caret_rect), 0.0f, st->caret_color));
	}
	pop_clip_op(r_ops);
}

} // namespace HtmlUI
