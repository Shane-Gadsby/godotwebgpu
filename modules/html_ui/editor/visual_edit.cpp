/**************************************************************************/
/*  visual_edit.cpp                                                       */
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

#include "visual_edit.h"

#include "../view/html_element.h"
#include "../view/html_view.h"

#include "core/math/math_funcs.h"

namespace HtmlUI {

static const float EPS = 0.01f;

String VisualEditResult::describe() const {
	String out;
	for (const StyleProperty &p : properties) {
		out += (out.is_empty() ? "" : "; ") + p.name + ": " + (p.value.is_empty() ? String("(removed)") : p.value);
	}
	return out;
}

bool VisualEdit::parse_px(const String &p_text, float &r_value) {
	String t = p_text.strip_edges();
	if (t == "0") {
		r_value = 0;
		return true;
	}
	if (!t.ends_with("px")) {
		return false;
	}
	t = t.substr(0, t.length() - 2);
	if (t.is_empty() || !t.is_valid_float()) {
		return false;
	}
	r_value = t.to_float();
	return true;
}

String VisualEdit::format_px(float p_value) {
	const double v = Math::round(p_value * 100.0) / 100.0;
	if (Math::abs(v) < 0.005) {
		return "0";
	}
	String s = String::num(v, 2);
	if (s.contains(".")) {
		s = s.rstrip("0").rstrip(".");
	}
	return s + "px";
}

bool VisualEdit::parse_translate(const String &p_transform, Vector2 &r_translate) {
	const String t = p_transform.strip_edges();
	r_translate = Vector2();
	if (t.is_empty() || t == "none") {
		return true;
	}
	const int open = t.find_char('(');
	const int close = t.rfind_char(')');
	if (open < 0 || close < open) {
		return false;
	}
	const String fn = t.substr(0, open).strip_edges().to_lower();
	Vector<String> args = t.substr(open + 1, close - open - 1).split(",");
	if (fn == "translate" && args.size() >= 1 && args.size() <= 2) {
		float x = 0, y = 0;
		if (!parse_px(args[0], x) || (args.size() == 2 && !parse_px(args[1], y))) {
			return false;
		}
		r_translate = Vector2(x, y);
		return true;
	}
	if (fn == "matrix" && args.size() == 6) {
		const float a = args[0].to_float(), b = args[1].to_float(), c = args[2].to_float(), d = args[3].to_float();
		if (Math::abs(a - 1) > 1e-4 || Math::abs(b) > 1e-4 || Math::abs(c) > 1e-4 || Math::abs(d - 1) > 1e-4) {
			return false;
		}
		r_translate = Vector2(args[4].to_float(), args[5].to_float());
		return true;
	}
	return false;
}

static VisualEdges edges_of(const Array &p_array) { // top, right, bottom, left
	VisualEdges e;
	if (p_array.size() == 4) {
		e.top = p_array[0];
		e.right = p_array[1];
		e.bottom = p_array[2];
		e.left = p_array[3];
	}
	return e;
}

bool VisualEdit::read_target(HtmlView *p_view, const Ref<HtmlElement> &p_element, VisualTarget &r_target) {
	if (!p_view || p_element.is_null() || !p_element->is_valid()) {
		return false;
	}
	p_view->update_now();
	Dictionary box;
	if (!p_view->get_box_model(p_element->get_node(), box)) {
		return false;
	}
	r_target = VisualTarget();
	r_target.border_rect = box["border_box"];
	r_target.margin = edges_of(box["margin"]);
	r_target.border = edges_of(box["border"]);
	r_target.padding = edges_of(box["padding"]);
	r_target.position = p_element->get_computed_style("position");
	r_target.border_box_sizing = p_element->get_computed_style("box-sizing") == "border-box";
	r_target.left = p_element->get_computed_style("left");
	r_target.top = p_element->get_computed_style("top");
	r_target.right = p_element->get_computed_style("right");
	r_target.bottom = p_element->get_computed_style("bottom");
	r_target.width = p_element->get_computed_style("width");
	r_target.height = p_element->get_computed_style("height");
	r_target.transform = p_element->get_computed_style("transform");
	// The containing block of an absolutely positioned element: the padding box of the nearest positioned ancestor, else the page.
	r_target.containing_box = Rect2(-p_view->get_scroll_offset(), p_view->get_size());
	if (r_target.position == "fixed") {
		r_target.containing_box = Rect2(Point2(), p_view->get_size());
	} else if (r_target.position == "absolute") {
		for (Ref<HtmlElement> a = p_element->get_parent(); a.is_valid() && a->is_valid(); a = a->get_parent()) {
			if (a->get_computed_style("position") != "static") {
				Dictionary ab;
				if (p_view->get_box_model(a->get_node(), ab)) {
					r_target.containing_box = ab["padding_box"];
				}
				break;
			}
		}
	}
	return true;
}

VisualSnap VisualEdit::read_snap(HtmlView *p_view, const Ref<HtmlElement> &p_element) {
	Vector<Rect2> siblings;
	Rect2 parent_box;
	Ref<HtmlElement> parent = p_element.is_valid() ? p_element->get_parent() : Ref<HtmlElement>();
	if (p_view && parent.is_valid() && parent->is_valid()) {
		Dictionary pb;
		if (p_view->get_box_model(parent->get_node(), pb)) {
			parent_box = pb["padding_box"];
		}
		TypedArray<HtmlElement> kids = parent->get_children();
		for (int i = 0; i < kids.size(); i++) {
			Ref<HtmlElement> k = kids[i];
			Dictionary kb;
			if (k.is_valid() && !k->is_same(p_element) && p_view->get_box_model(k->get_node(), kb)) {
				siblings.push_back(kb["border_box"]);
			}
		}
	}
	return snap_lines(siblings, parent_box);
}

VisualSnap VisualEdit::snap_lines(const Vector<Rect2> &p_siblings, const Rect2 &p_parent) {
	VisualSnap snap;
	auto add = [&](const Rect2 &p_rect) {
		snap.x.push_back(p_rect.position.x);
		snap.x.push_back(p_rect.position.x + p_rect.size.x / 2.0f);
		snap.x.push_back(p_rect.get_end().x);
		snap.y.push_back(p_rect.position.y);
		snap.y.push_back(p_rect.position.y + p_rect.size.y / 2.0f);
		snap.y.push_back(p_rect.get_end().y);
	};
	if (p_parent.size.x > 0 || p_parent.size.y > 0) {
		add(p_parent);
	}
	for (const Rect2 &r : p_siblings) {
		add(r);
	}
	return snap;
}

namespace {

// The nearest line within p_threshold of any of p_values: how far to move, and the line. False when none is close.
bool nearest_line(const Vector<float> &p_lines, const Vector<float> &p_values, float p_threshold, float &r_shift, float &r_line) {
	bool found = false;
	float best = p_threshold + 1.0f;
	for (float v : p_values) {
		for (float line : p_lines) {
			const float d = line - v;
			if (Math::abs(d) <= p_threshold && Math::abs(d) < best) {
				best = Math::abs(d);
				r_shift = d;
				r_line = line;
				found = true;
			}
		}
	}
	return found;
}

VisualEditResult fail(const String &p_error) {
	VisualEditResult r;
	r.error = p_error;
	return r;
}

} // namespace

VisualEditResult VisualEdit::drag(const VisualTarget &p_target, VisualHandle p_handle, const Vector2 &p_delta, const VisualSnap *p_snap, float p_threshold) {
	VisualEditResult out;
	if (p_handle == VH_NONE) {
		return fail("Nothing to drag.");
	}
	const Rect2 old_rect = p_target.border_rect;
	const bool moves = p_handle == VH_MOVE;
	const bool west = p_handle == VH_W || p_handle == VH_NW || p_handle == VH_SW;
	const bool east = p_handle == VH_E || p_handle == VH_NE || p_handle == VH_SE;
	const bool north = p_handle == VH_N || p_handle == VH_NE || p_handle == VH_NW;
	const bool south = p_handle == VH_S || p_handle == VH_SE || p_handle == VH_SW;
	const bool positioned = p_target.position == "absolute" || p_target.position == "fixed";
	const bool relative = p_target.position == "relative";
	if (!moves && !positioned && !relative && (west || north)) {
		return fail("An element in the flow resizes from its right and bottom edges; its left and top edges are where the flow puts it.");
	}

	Vector2 d = p_delta;
	// Snapping: the lines of the edges that move.
	Vector<float> hit_x, hit_y;
	if (p_snap && p_threshold > 0) {
		Vector<float> xs, ys;
		if (moves) {
			xs.push_back(old_rect.position.x + d.x);
			xs.push_back(old_rect.position.x + old_rect.size.x / 2.0f + d.x);
			xs.push_back(old_rect.get_end().x + d.x);
			ys.push_back(old_rect.position.y + d.y);
			ys.push_back(old_rect.position.y + old_rect.size.y / 2.0f + d.y);
			ys.push_back(old_rect.get_end().y + d.y);
		} else {
			if (west) {
				xs.push_back(old_rect.position.x + d.x);
			}
			if (east) {
				xs.push_back(old_rect.get_end().x + d.x);
			}
			if (north) {
				ys.push_back(old_rect.position.y + d.y);
			}
			if (south) {
				ys.push_back(old_rect.get_end().y + d.y);
			}
		}
		float shift = 0, line = 0;
		if (!xs.is_empty() && nearest_line(p_snap->x, xs, p_threshold, shift, line)) {
			d.x += shift;
			hit_x.push_back(line);
		}
		if (!ys.is_empty() && nearest_line(p_snap->y, ys, p_threshold, shift, line)) {
			d.y += shift;
			hit_y.push_back(line);
		}
	}

	// A drag by the mouse lands on whole pixels, unless a snap line put it somewhere else.
	if (hit_x.is_empty()) {
		d.x = Math::round(d.x);
	}
	if (hit_y.is_empty()) {
		d.y = Math::round(d.y);
	}

	Rect2 r = old_rect;
	if (moves) {
		r.position += d;
	} else {
		float left = old_rect.position.x + (west ? d.x : 0.0f);
		float right = old_rect.get_end().x + (east ? d.x : 0.0f);
		float top = old_rect.position.y + (north ? d.y : 0.0f);
		float bottom = old_rect.get_end().y + (south ? d.y : 0.0f);
		if (right - left < 1.0f) {
			if (west) {
				left = right - 1.0f;
			} else {
				right = left + 1.0f;
			}
		}
		if (bottom - top < 1.0f) {
			if (north) {
				top = bottom - 1.0f;
			} else {
				bottom = top + 1.0f;
			}
		}
		r = Rect2(Point2(left, top), Size2(right - left, bottom - top));
	}
	out.rect = r;
	out.guides_x = hit_x;
	out.guides_y = hit_y;

	const Vector2 shift = r.position - old_rect.position;
	const bool moved_x = Math::abs(shift.x) > EPS, moved_y = Math::abs(shift.y) > EPS;
	const bool resized_w = Math::abs(r.size.x - old_rect.size.x) > EPS, resized_h = Math::abs(r.size.y - old_rect.size.y) > EPS;

	// Position: the offsets of a positioned element, or a translation for one in the flow.
	if (moved_x || moved_y) {
		if (positioned) {
			const Rect2 cb = p_target.containing_box;
			if (moved_x) {
				if (p_target.left != "auto" || p_target.right == "auto") {
					out.properties.push_back({ "left", format_px(r.position.x - cb.position.x - p_target.margin.left) });
				} else {
					out.properties.push_back({ "right", format_px(cb.get_end().x - r.get_end().x - p_target.margin.right) });
				}
			}
			if (moved_y) {
				if (p_target.top != "auto" || p_target.bottom == "auto") {
					out.properties.push_back({ "top", format_px(r.position.y - cb.position.y - p_target.margin.top) });
				} else {
					out.properties.push_back({ "bottom", format_px(cb.get_end().y - r.get_end().y - p_target.margin.bottom) });
				}
			}
		} else if (relative) {
			float l = 0, rt = 0, t = 0, b = 0;
			const bool l_auto = p_target.left == "auto", r_auto = p_target.right == "auto", t_auto = p_target.top == "auto", b_auto = p_target.bottom == "auto";
			if ((!l_auto && !parse_px(p_target.left, l)) || (!r_auto && !parse_px(p_target.right, rt)) || (!t_auto && !parse_px(p_target.top, t)) || (!b_auto && !parse_px(p_target.bottom, b))) {
				return fail("The element's left, top, right or bottom is not in px, so it cannot be moved by a number of pixels.");
			}
			if (moved_x) {
				if (!l_auto || r_auto) {
					out.properties.push_back({ "left", format_px(l + shift.x) });
				} else {
					out.properties.push_back({ "right", format_px(rt - shift.x) });
				}
			}
			if (moved_y) {
				if (!t_auto || b_auto) {
					out.properties.push_back({ "top", format_px(t + shift.y) });
				} else {
					out.properties.push_back({ "bottom", format_px(b - shift.y) });
				}
			}
		} else {
			Vector2 translate;
			if (!parse_translate(p_target.transform, translate)) {
				return fail("The element's transform is not a plain translation, so a move cannot be written into it.");
			}
			translate += shift;
			out.properties.push_back({ "transform", "translate(" + format_px(translate.x) + ", " + format_px(translate.y) + ")" });
		}
	}

	// Size.
	if (!moves && (resized_w || resized_h)) {
		const float extra_w = p_target.border_box_sizing ? 0.0f : p_target.padding.left + p_target.padding.right + p_target.border.left + p_target.border.right;
		const float extra_h = p_target.border_box_sizing ? 0.0f : p_target.padding.top + p_target.padding.bottom + p_target.border.top + p_target.border.bottom;
		if (resized_w) {
			// Inset on both sides and no width: the element is as wide as the insets leave it, so the edge that moved is an inset.
			if (positioned && p_target.width == "auto" && p_target.left != "auto" && p_target.right != "auto") {
				if (east) {
					out.properties.push_back({ "right", format_px(p_target.containing_box.get_end().x - r.get_end().x - p_target.margin.right) });
				}
			} else {
				out.properties.push_back({ "width", format_px(MAX(0.0f, r.size.x - extra_w)) });
			}
		}
		if (resized_h) {
			if (positioned && p_target.height == "auto" && p_target.top != "auto" && p_target.bottom != "auto") {
				if (south) {
					out.properties.push_back({ "bottom", format_px(p_target.containing_box.get_end().y - r.get_end().y - p_target.margin.bottom) });
				}
			} else {
				out.properties.push_back({ "height", format_px(MAX(0.0f, r.size.y - extra_h)) });
			}
		}
	}
	out.ok = true;
	return out;
}

// ---- Writing ----

static String _simplify_ws(const String &p_text) {
	String out;
	bool space = false;
	for (int i = 0; i < p_text.length(); i++) {
		if (SourceText::is_space(p_text[i])) {
			space = !out.is_empty();
		} else {
			if (space) {
				out += " ";
				space = false;
			}
			out += String::chr(p_text[i]);
		}
	}
	return out;
}

Vector<SourceEdit> StyleWriter::inline_edits(const String &p_html, const HtmlSourceTree &p_tree, int p_node, const Vector<StyleProperty> &p_properties, String *r_error) {
	Vector<SourceEdit> none;
	if (!p_tree.is_valid_node(p_node)) {
		if (r_error) {
			*r_error = "No such element.";
		}
		return none;
	}
	const HtmlSourceNode::Attr *style = p_tree.get(p_node).find_attribute("style");
	const String old_list = style ? style->value : String();
	String list = old_list;
	for (const StyleProperty &p : p_properties) {
		list = p.value.strip_edges().is_empty() ? CssSourcePatcher::remove_declaration_from_list(list, p.name) : CssSourcePatcher::set_declaration_in_list(list, p.name, p.value);
	}
	if (list == old_list) {
		return none;
	}
	if (list.strip_edges().is_empty()) {
		return HtmlSourcePatcher::remove_attribute(p_html, p_tree, p_node, "style", r_error);
	}
	return HtmlSourcePatcher::set_attribute(p_html, p_tree, p_node, "style", list, r_error);
}

bool StyleWriter::rule_text(const String &p_css, const String &p_selector, int p_rule_hint, const Vector<StyleProperty> &p_properties, String &r_new_css, String *r_error) {
	String css = p_css;
	const String want = _simplify_ws(p_selector);
	for (const StyleProperty &p : p_properties) {
		// One property at a time, scanning again each time: the edits of one change the spans of the next.
		CssStyleSheetData sheet;
		CssSourceScanner::scan(css, sheet);
		int rule = -1;
		if (p_rule_hint >= 0 && p_rule_hint < sheet.rules.size() && _simplify_ws(CssSourceScanner::get_prelude_text(css, sheet.rules[p_rule_hint])) == want) {
			rule = p_rule_hint;
		}
		for (int i = 0; i < sheet.rules.size() && rule < 0; i++) {
			if (_simplify_ws(CssSourceScanner::get_prelude_text(css, sheet.rules[i])) == want) {
				rule = i;
			}
		}
		if (rule < 0) {
			if (r_error) {
				*r_error = vformat("Rule \"%s\" was not found in the stylesheet.", p_selector);
			}
			return false;
		}
		String error;
		Vector<SourceEdit> edits;
		if (p.value.strip_edges().is_empty()) {
			for (int i = sheet.rules[rule].declarations.size() - 1; i >= 0; i--) {
				if (String(sheet.rules[rule].declarations[i].name) == p.name) {
					edits = CssSourcePatcher::remove_declaration(css, sheet, rule, i, &error);
					break;
				}
			}
		} else {
			edits = CssSourcePatcher::set_declaration(css, sheet, rule, p.name, p.value, -1, &error);
		}
		if (!error.is_empty()) {
			if (r_error) {
				*r_error = error;
			}
			return false;
		}
		css = SourceText::apply_edits(css, edits);
	}
	r_new_css = css;
	return true;
}

} // namespace HtmlUI
