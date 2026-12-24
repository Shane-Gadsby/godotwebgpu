/**************************************************************************/
/*  scene_to_html.cpp                                                     */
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

#include "scene_to_html.h"

#include "scene_to_html_look.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/center_container.h"
#include "scene/gui/check_box.h"
#include "scene/gui/check_button.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/foldable_container.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/link_button.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/nine_patch_rect.h"
#include "scene/gui/option_button.h"
#include "scene/gui/panel.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/slider.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_bar.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/style_box_texture.h"
#include "scene/resources/texture.h"
#include "scene/resources/theme.h"
#include "scene/theme/theme_db.h"

// ---- Small helpers ----

namespace {

// 3 decimals, no trailing zeros.
String fmt(double p_value) {
	String s = String::num(p_value, 3);
	if (s.contains(".")) {
		s = s.rstrip("0").rstrip(".");
	}
	if (s == "-0" || s.is_empty()) {
		s = "0";
	}
	return s;
}

String px(double p_value) {
	return Math::is_zero_approx(p_value) ? String("0") : fmt(p_value) + "px";
}

// `p_fraction` of the parent plus `p_px`, as a CSS length.
String share_expr(double p_fraction, double p_px) {
	const bool no_share = Math::abs(p_fraction) < 1e-5;
	const bool no_px = Math::abs(p_px) < 1e-3;
	if (no_share) {
		return px(p_px);
	}
	const String pct = fmt(p_fraction * 100.0) + "%";
	if (no_px) {
		return pct;
	}
	return "calc(" + pct + (p_px < 0 ? " - " : " + ") + fmt(Math::abs(p_px)) + "px)";
}

String css_color(const Color &p_color) {
	return "#" + p_color.to_html(p_color.a < 0.999f);
}

String attr_escape(const String &p_text) {
	return p_text.xml_escape(true);
}

String text_escape(const String &p_text) {
	return p_text.xml_escape(false);
}

// A comment body that cannot end the comment early.
String comment_safe(const String &p_text) {
	return p_text.replace("--", "- -");
}

String css_ident(const String &p_name) {
	String out;
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
			out += String::chr(c);
		} else {
			out += "_";
		}
	}
	if (out.is_empty() || (out[0] >= '0' && out[0] <= '9') || (out[0] == '-' && out.length() > 1 && out[1] >= '0' && out[1] <= '9')) {
		out = "n" + out;
	}
	return out;
}

} // namespace

// ---- BBCode ----

namespace {

struct BBOpen {
	String tag;
	String close_html;
	bool block = false;
};

String bb_color(const String &p_value) {
	const String v = p_value.strip_edges();
	if (v.begins_with("#")) {
		return v;
	}
	const int n = v.length();
	if ((n == 6 || n == 8 || n == 3) && v.is_valid_hex_number(false)) {
		return "#" + v;
	}
	return v;
}

// `[tag=arg key=value ...]`: the lower-case tag, the `=` argument and the rest.
void bb_split(const String &p_inner, String &r_tag, String &r_arg, String &r_rest) {
	int i = 0;
	const int n = p_inner.length();
	while (i < n && p_inner[i] != '=' && p_inner[i] != ' ') {
		i++;
	}
	r_tag = p_inner.substr(0, i).to_lower();
	r_arg = String();
	r_rest = String();
	if (i < n && p_inner[i] == '=') {
		int j = i + 1;
		if (j < n && p_inner[j] == '"') {
			int e = p_inner.find("\"", j + 1);
			if (e == -1) {
				e = n;
			}
			r_arg = p_inner.substr(j + 1, e - j - 1);
			j = MIN(e + 1, n);
		} else {
			while (j < n && p_inner[j] != ' ') {
				j++;
			}
			r_arg = p_inner.substr(i + 1, j - i - 1);
		}
		r_rest = p_inner.substr(j).strip_edges();
	} else if (i < n) {
		r_rest = p_inner.substr(i).strip_edges();
	}
}

String bb_attr(const String &p_rest, const String &p_key) {
	const Vector<String> parts = p_rest.split(" ", false);
	for (const String &part : parts) {
		if (part.begins_with(p_key + "=")) {
			return part.substr(p_key.length() + 1).trim_prefix("\"").trim_suffix("\"");
		}
	}
	return String();
}

} // namespace

String HtmlSceneConverter::bbcode_to_html(const String &p_bbcode, Vector<String> *r_unsupported) {
	String out;
	Vector<BBOpen> stack;
	const int n = p_bbcode.length();
	int i = 0;
	int table_columns = 0;
	bool swallow_newline = false;

	auto close_top = [&]() {
		out += stack[stack.size() - 1].close_html;
		stack.resize(stack.size() - 1);
	};
	auto note = [&](const String &p_text) {
		if (r_unsupported) {
			if (!r_unsupported->has(p_text)) {
				r_unsupported->push_back(p_text);
			}
		}
	};

	while (i < n) {
		const char32_t c = p_bbcode[i];
		if (swallow_newline) {
			swallow_newline = false;
			if (c == '\n') {
				i++;
				continue;
			}
		}
		if (c != '[') {
			if (c == '&') {
				out += "&amp;";
			} else if (c == '<') {
				out += "&lt;";
			} else if (c == '>') {
				out += "&gt;";
			} else {
				out += String::chr(c);
			}
			i++;
			continue;
		}
		const int j = p_bbcode.find("]", i + 1);
		const String inner = j == -1 ? String() : p_bbcode.substr(i + 1, j - i - 1);
		if (j == -1 || inner.is_empty() || inner.contains("[")) {
			out += "[";
			i++;
			continue;
		}
		if (inner[0] == '/') {
			// A closing tag: close down to the matching open one.
			const String name = inner.substr(1).strip_edges().to_lower();
			int at = -1;
			for (int k = stack.size() - 1; k >= 0; k--) {
				if (stack[k].tag == name) {
					at = k;
					break;
				}
			}
			if (at == -1) {
				note("[/" + name + "] with no [" + name + "] before it");
			} else {
				bool block = false;
				while (stack.size() > at) {
					block = stack[stack.size() - 1].block;
					close_top();
				}
				swallow_newline = block;
			}
			i = j + 1;
			continue;
		}
		String tag;
		String arg;
		String rest;
		bb_split(inner, tag, arg, rest);
		i = j + 1;

		auto open = [&](const String &p_open, const String &p_close, bool p_block = false) {
			out += p_open;
			BBOpen o;
			o.tag = tag;
			o.close_html = p_close;
			o.block = p_block;
			stack.push_back(o);
		};
		auto style_span = [&](const String &p_style) {
			open("<span style=\"" + attr_escape(p_style) + "\">", "</span>");
		};

		if (tag == "lb") {
			out += "[";
		} else if (tag == "rb") {
			out += "]";
		} else if (tag == "b" || tag == "i" || tag == "u" || tag == "s" || tag == "code" || tag == "sup" || tag == "sub") {
			open("<" + tag + ">", "</" + tag + ">");
		} else if (tag == "center") {
			open("<span style=\"display: block; text-align: center\">", "</span>", true);
		} else if (tag == "left") {
			open("<span style=\"display: block; text-align: left\">", "</span>", true);
		} else if (tag == "right") {
			open("<span style=\"display: block; text-align: right\">", "</span>", true);
		} else if (tag == "fill") {
			open("<span style=\"display: block; text-align: justify\">", "</span>", true);
		} else if (tag == "indent") {
			open("<span style=\"display: block; padding-left: 2em\">", "</span>", true);
		} else if (tag == "p") {
			open("<span style=\"display: block\">", "</span>", true);
		} else if (tag == "color" || tag == "fgcolor") {
			style_span("color: " + bb_color(arg));
		} else if (tag == "bgcolor") {
			style_span("background-color: " + bb_color(arg));
		} else if (tag == "font_size") {
			style_span("font-size: " + arg.strip_edges() + "px");
		} else if (tag == "hint") {
			open("<span title=\"" + attr_escape(arg) + "\">", "</span>");
		} else if (tag == "url") {
			if (!arg.is_empty()) {
				open("<a href=\"" + attr_escape(arg) + "\">", "</a>");
			} else {
				const int e = p_bbcode.find("[/url]", i);
				const String target = e == -1 ? p_bbcode.substr(i) : p_bbcode.substr(i, e - i);
				out += "<a href=\"" + attr_escape(target) + "\">" + text_escape(target) + "</a>";
				i = e == -1 ? n : e + 6;
			}
		} else if (tag == "img") {
			const int e = p_bbcode.find("[/img]", i);
			const String source = (e == -1 ? p_bbcode.substr(i) : p_bbcode.substr(i, e - i)).strip_edges();
			i = e == -1 ? n : e + 6;
			String size;
			String w = bb_attr(rest, "width");
			String h = bb_attr(rest, "height");
			if (!arg.is_empty()) {
				const Vector<String> wh = arg.split("x");
				w = wh.size() > 0 ? wh[0] : String();
				h = wh.size() > 1 ? wh[1] : String();
			}
			if (!w.is_empty()) {
				size += " width=\"" + attr_escape(w) + "\"";
			}
			if (!h.is_empty()) {
				size += " height=\"" + attr_escape(h) + "\"";
			}
			out += "<img src=\"" + attr_escape(source) + "\" alt=\"\"" + size + ">";
		} else if (tag == "ul" || tag == "list") {
			open("<ul>", "</ul>", true);
		} else if (tag == "ol") {
			open("<ol>", "</ol>", true);
		} else if (tag == "*") {
			if (stack.size() > 0 && stack[stack.size() - 1].tag == "*") {
				close_top();
			}
			open("<li>", "</li>");
		} else if (tag == "table") {
			table_columns = MAX(1, arg.to_int());
			open("<span style=\"display: grid; grid-template-columns: repeat(" + itos(table_columns) + ", auto)\">", "</span>", true);
		} else if (tag == "cell") {
			open("<span style=\"display: block\">", "</span>");
		} else if (tag == "wave" || tag == "shake" || tag == "tornado" || tag == "pulse" || tag == "rainbow") {
			if (!rest.is_empty()) {
				note("[" + tag + "] parameters (" + rest + ") are not carried over: the effect runs with its defaults");
			}
			style_span("-godot-text-effect: " + tag);
		} else {
			note("[" + tag + "] has no HTML equivalent yet (its text is kept)");
			open("<span data-bbcode=\"" + attr_escape(tag) + "\">", "</span>");
		}
	}
	while (stack.size() > 0) {
		close_top();
	}
	return out;
}

// ---- The conversion ----

namespace {

enum Flow {
	FLOW_ABSOLUTE, // Anchors and offsets.
	FLOW_BOX, // HBox, VBox.
	FLOW_WRAP, // HFlow, VFlow.
	FLOW_GRID,
	FLOW_STACK, // Margin and Panel containers: every child fills the same box.
	FLOW_CENTER,
	FLOW_SCROLL,
};

struct Flowing {
	Flow flow = FLOW_ABSOLUTE;
	bool vertical = false;
};

struct SignalWire {
	String signal;
	String method;
	String target;
};

struct Element {
	String tag = "div";
	String attrs; // Written after the id and class, each with its leading space.
	String inner; // The element's own content (already HTML).
	bool is_void = false; // No children, no closing tag.
	bool inner_is_text = false; // Content that is not indented on lines of its own.
	bool mapped = true;
	bool has_look = false; // The element draws a theme look (its class is `.<Class>` and the looks sheet has the rules).
	HtmlSceneLooks::Look look;
	String before_children; // HTML written before the node's children (a tab bar).
	String wrap_open; // Around the children.
	String wrap_close;
	String handler_on; // "" or "input": the handlers go on the inner <input>.
};

class Converter {
public:
	HtmlSceneConverter::Options options;
	HtmlSceneConverter::Result *result = nullptr;
	Node *root = nullptr;
	String scene_path;
	String html;
	String css;
	HashSet<String> used_ids;
	HashMap<String, Vector<SignalWire>> connections;
	HtmlSceneLooks looks;
	HashMap<String, Vector<String>> stub_methods; // method -> descriptions
	HashMap<Control *, Size2> measured; // the minimum size of every Control, measured with the scene in the tree (see measure_minimums)
	Vector<String> stub_order;

	void unsupported(Node *p_node, const String &p_text) {
		HtmlSceneConverter::Note note;
		note.node = p_node ? String(root->get_path_to(p_node)) : String();
		note.text = p_text;
		result->unsupported.push_back(note);
	}
	void approximate(Node *p_node, const String &p_text) {
		HtmlSceneConverter::Note note;
		note.node = p_node ? String(root->get_path_to(p_node)) : String();
		note.text = p_text;
		result->notes.push_back(note);
	}

	// ---- Theme lookup ----

	// A constant the way the engine reads it: the node's override, the themes above it, the project's, the default's.
	int get_constant(Control *p_control, const String &p_name, int) const {
		return p_control->get_theme_constant(p_name);
	}

	// Whether the node has theme overrides of its own (a look of its own, not the plain look of its type).
	static bool has_overrides(Control *p_control) {
		List<PropertyInfo> props;
		p_control->get_property_list(&props);
		for (const PropertyInfo &pi : props) {
			if (!pi.name.begins_with("theme_override_")) {
				continue;
			}
			const String name = pi.name.substr(pi.name.find("/") + 1);
			if (pi.name.begins_with("theme_override_colors/") && p_control->has_theme_color_override(name)) {
				return true;
			}
			if (pi.name.begins_with("theme_override_constants/") && p_control->has_theme_constant_override(name)) {
				return true;
			}
			if (pi.name.begins_with("theme_override_fonts/") && p_control->has_theme_font_override(name)) {
				return true;
			}
			if (pi.name.begins_with("theme_override_font_sizes/") && p_control->has_theme_font_size_override(name)) {
				return true;
			}
			if (pi.name.begins_with("theme_override_icons/") && p_control->has_theme_icon_override(name)) {
				return true;
			}
			if (pi.name.begins_with("theme_override_styles/") && p_control->has_theme_stylebox_override(name)) {
				return true;
			}
		}
		return false;
	}

	// ---- Flow ----

	static Flowing flowing_of(Node *p_node) {
		Flowing f;
		if (Object::cast_to<HBoxContainer>(p_node)) {
			f.flow = FLOW_BOX;
		} else if (Object::cast_to<VBoxContainer>(p_node)) {
			f.flow = FLOW_BOX;
			f.vertical = true;
		} else if (BoxContainer *b = Object::cast_to<BoxContainer>(p_node)) {
			f.flow = FLOW_BOX;
			f.vertical = b->is_vertical();
		} else if (FlowContainer *w = Object::cast_to<FlowContainer>(p_node)) {
			f.flow = FLOW_WRAP;
			f.vertical = w->is_vertical();
		} else if (Object::cast_to<GridContainer>(p_node)) {
			f.flow = FLOW_GRID;
		} else if (Object::cast_to<MarginContainer>(p_node) || Object::cast_to<PanelContainer>(p_node)) {
			f.flow = FLOW_STACK;
		} else if (Object::cast_to<CenterContainer>(p_node)) {
			f.flow = FLOW_CENTER;
		} else if (Object::cast_to<ScrollContainer>(p_node)) {
			f.flow = FLOW_SCROLL;
		} else if (Object::cast_to<TabContainer>(p_node)) {
			f.flow = FLOW_STACK;
		} else if (Object::cast_to<Container>(p_node)) {
			// A container with no mapping: its children are laid out in a row or a column so that they show.
			f.flow = FLOW_BOX;
			SplitContainer *split = Object::cast_to<SplitContainer>(p_node);
			f.vertical = split ? split->is_vertical() : true;
		}
		return f;
	}

	static String align_self(int p_flags) {
		if (p_flags & Control::SIZE_FILL) {
			return "stretch";
		}
		if (p_flags & Control::SIZE_SHRINK_CENTER) {
			return "center";
		}
		if (p_flags & Control::SIZE_SHRINK_END) {
			return "flex-end";
		}
		return "flex-start";
	}

	static String grid_align(int p_flags) {
		if (p_flags & Control::SIZE_FILL) {
			return "stretch";
		}
		if (p_flags & Control::SIZE_SHRINK_CENTER) {
			return "center";
		}
		if (p_flags & Control::SIZE_SHRINK_END) {
			return "end";
		}
		return "start";
	}

	// The size a Control is given at least: its own minimum, which grows with its content (a Label is never narrower than its text). A
	// Label that wraps takes its width from the parent, so only the custom minimum is known.
	Size2 effective_minimum(Control *p_control) const {
		Size2 min_size = p_control->get_custom_minimum_size();
		if (Object::cast_to<Container>(p_control)) {
			return min_size;
		}
		Label *label = Object::cast_to<Label>(p_control);
		if (label && label->get_autowrap_mode() != TextServer::AUTOWRAP_OFF) {
			return min_size;
		}
		if (Object::cast_to<RichTextLabel>(p_control)) {
			return min_size;
		}
		return measured_minimum(p_control);
	}

	Size2 measured_minimum(Control *p_control) const {
		const HashMap<Control *, Size2>::ConstIterator it = measured.find(p_control);
		return it ? it->value : p_control->get_combined_minimum_size();
	}

	void absolute_decls(Control *p_control, Vector<String> &r_decls, const Size2 &p_min) const {
		const double al = p_control->get_anchor(SIDE_LEFT);
		const double at = p_control->get_anchor(SIDE_TOP);
		const double ar = p_control->get_anchor(SIDE_RIGHT);
		const double ab = p_control->get_anchor(SIDE_BOTTOM);
		const double ol = p_control->get_offset(SIDE_LEFT);
		const double ot = p_control->get_offset(SIDE_TOP);
		const double orr = p_control->get_offset(SIDE_RIGHT);
		const double ob = p_control->get_offset(SIDE_BOTTOM);
		r_decls.push_back("position: absolute");
		// A box with a fixed size that is smaller than its minimum grows, to the side the grow direction says.
		double left = ol;
		double top = ot;
		double width_px = orr - ol;
		double height_px = ob - ot;
		if (Math::abs(ar - al) < 1e-5 && p_min.x > width_px) {
			const double d = p_min.x - width_px;
			const Control::GrowDirection g = p_control->get_h_grow_direction();
			left -= g == Control::GROW_DIRECTION_BEGIN ? d : (g == Control::GROW_DIRECTION_BOTH ? d / 2.0 : 0.0);
			width_px = p_min.x;
		}
		if (Math::abs(ab - at) < 1e-5 && p_min.y > height_px) {
			const double d = p_min.y - height_px;
			const Control::GrowDirection g = p_control->get_v_grow_direction();
			top -= g == Control::GROW_DIRECTION_BEGIN ? d : (g == Control::GROW_DIRECTION_BOTH ? d / 2.0 : 0.0);
			height_px = p_min.y;
		}
		r_decls.push_back("left: " + share_expr(al, left));
		r_decls.push_back("top: " + share_expr(at, top));
		r_decls.push_back("width: " + share_expr(ar - al, width_px));
		r_decls.push_back("height: " + share_expr(ab - at, height_px));
	}

	// A split container shares the space as a box does and then moves the divider by its offset: the first child is larger by the offset
	// (the second smaller). A flex basis does that: with the shares r1 and r2 of R = r1 + r2, a basis of offset * R / r2 on the first child
	// makes its size (free * r1 / R) + offset.
	void split_offset_decls(Control *p_control, Vector<String> &r_decls) {
		SplitContainer *split = Object::cast_to<SplitContainer>(p_control->get_parent());
		if (!split) {
			return;
		}
		Vector<Control *> shown;
		for (int i = 0; i < split->get_child_count(false); i++) {
			Control *cc = Object::cast_to<Control>(split->get_child(i, false));
			if (cc && cc->is_visible()) {
				shown.push_back(cc);
			}
		}
		const int offset = split->get_split_offset();
		if (shown.size() != 2 || offset == 0) {
			return;
		}
		const bool vertical = split->is_vertical();
		const int flags0 = vertical ? shown[0]->get_v_size_flags() : shown[0]->get_h_size_flags();
		const int flags1 = vertical ? shown[1]->get_v_size_flags() : shown[1]->get_h_size_flags();
		if (!(flags0 & Control::SIZE_EXPAND) || !(flags1 & Control::SIZE_EXPAND)) {
			approximate(split, "the split offset is only applied when both children expand");
			return;
		}
		const double r0 = shown[0]->get_stretch_ratio();
		const double r1 = shown[1]->get_stretch_ratio();
		const double total = r0 + r1;
		for (int i = 0; i < r_decls.size(); i++) {
			if (!r_decls[i].begins_with("flex: ")) {
				continue;
			}
			if (p_control == shown[0] && offset > 0) {
				r_decls.write[i] = "flex: " + fmt(r0) + " 1 " + px(offset * total / r1);
			} else if (p_control == shown[1] && offset < 0) {
				r_decls.write[i] = "flex: " + fmt(r1) + " 1 " + px(-offset * total / r0);
			}
		}
	}

	void child_decls(Control *p_control, const Flowing &p_parent, Vector<String> &r_decls) {
		const int h = p_control->get_h_size_flags();
		const int v = p_control->get_v_size_flags();
		const Size2 min_size = effective_minimum(p_control);
		switch (p_parent.flow) {
			case FLOW_ABSOLUTE:
				// A box with a fixed size does not grow with its content as a container does in Godot, so it is given the container's size.
				absolute_decls(p_control, r_decls, Object::cast_to<Container>(p_control) ? Size2(MAX(min_size.x, measured_minimum(p_control).x), MAX(min_size.y, measured_minimum(p_control).y)) : min_size);
				break;
			case FLOW_BOX:
			case FLOW_WRAP: {
				const int main_flags = p_parent.vertical ? v : h;
				const int cross_flags = p_parent.vertical ? h : v;
				if (main_flags & Control::SIZE_EXPAND) {
					if (p_parent.flow == FLOW_BOX) {
						// Godot shares the space the children that do not expand leave among the expanding ones by their ratios, and
						// only then raises one to its minimum size: that is a flex basis of 0 and the minimum as `min-width`.
						r_decls.push_back("flex: " + fmt(p_control->get_stretch_ratio()) + " 0 0");
						if (!(main_flags & Control::SIZE_FILL)) {
							approximate(p_control, "expands without filling: the box grows to the free space as a filled one would");
						}
					}
				} else {
					r_decls.push_back("flex: 0 0 auto");
				}
				const String cross = align_self(cross_flags);
				if (cross != "stretch") {
					r_decls.push_back("align-self: " + cross);
				}
				split_offset_decls(p_control, r_decls);
			} break;
			case FLOW_GRID: {
				const String a = grid_align(v);
				const String b = grid_align(h);
				// Stretch is written out: an input or a select does not stretch by itself in a grid.
				r_decls.push_back("align-self: " + a);
				r_decls.push_back("justify-self: " + b);
			} break;
			case FLOW_STACK: {
				r_decls.push_back("grid-area: 1 / 1");
				const String a = grid_align(v);
				const String b = grid_align(h);
				// Stretch is written out: an input or a select does not stretch by itself in a grid.
				r_decls.push_back("align-self: " + a);
				r_decls.push_back("justify-self: " + b);
			} break;
			case FLOW_CENTER:
				break;
			case FLOW_SCROLL:
				r_decls.push_back("display: block");
				if (h & Control::SIZE_FILL) {
					r_decls.push_back("min-width: 100%");
				}
				if (v & Control::SIZE_FILL) {
					r_decls.push_back("min-height: 100%");
				}
				break;
		}
		// A range input has an intrinsic length and does not stretch in a grid or across a box, so it is told to fill.
		if (Object::cast_to<Slider>(p_control) && (p_parent.flow == FLOW_GRID || p_parent.flow == FLOW_STACK || p_parent.flow == FLOW_BOX)) {
			const bool vertical = Object::cast_to<VSlider>(p_control) != nullptr;
			const bool main_axis = p_parent.flow == FLOW_BOX && p_parent.vertical == vertical;
			if (!main_axis && ((vertical ? v : h) & Control::SIZE_FILL)) {
				r_decls.push_back(vertical ? "height: 100%" : "width: 100%");
			}
		}
		for (int axis = 0; axis < 2; axis++) {
			const double m = axis == 0 ? min_size.x : min_size.y;
			if (m <= 0) {
				continue;
			}
			const String prop = axis == 0 ? "min-width" : "min-height";
			bool merged = false;
			for (int i = 0; i < r_decls.size(); i++) {
				if (r_decls[i] == prop + ": 100%") {
					r_decls.write[i] = prop + ": max(100%, " + px(m) + ")";
					merged = true;
				}
			}
			if (!merged) {
				r_decls.push_back(prop + ": " + px(m));
			}
		}
	}

	// What a node is as a container: its own display, gap and padding.
	void container_decls(Control *p_control, Vector<String> &r_decls) {
		if (BoxContainer *b = Object::cast_to<BoxContainer>(p_control)) {
			r_decls.push_back("display: flex");
			r_decls.push_back(String("flex-direction: ") + (b->is_vertical() ? "column" : "row"));
			r_decls.push_back("gap: " + px(get_constant(p_control, "separation", 4)));
			switch (b->get_alignment()) {
				case BoxContainer::ALIGNMENT_CENTER:
					r_decls.push_back("justify-content: center");
					break;
				case BoxContainer::ALIGNMENT_END:
					r_decls.push_back("justify-content: flex-end");
					break;
				default:
					break;
			}
		} else if (FlowContainer *w = Object::cast_to<FlowContainer>(p_control)) {
			r_decls.push_back("display: flex");
			r_decls.push_back("flex-wrap: wrap");
			r_decls.push_back(String("flex-direction: ") + (w->is_vertical() ? "column" : "row"));
			r_decls.push_back("gap: " + px(get_constant(p_control, "v_separation", 4)) + " " + px(get_constant(p_control, "h_separation", 4)));
			r_decls.push_back("align-content: flex-start");
		} else if (GridContainer *g = Object::cast_to<GridContainer>(p_control)) {
			const int columns = MAX(1, g->get_columns());
			Vector<bool> expand_col;
			expand_col.resize_initialized(columns);
			Vector<bool> expand_row;
			int index = 0;
			for (int i = 0; i < g->get_child_count(false); i++) {
				Control *child = Object::cast_to<Control>(g->get_child(i, false));
				if (!child || !child->is_visible()) {
					continue;
				}
				const int col = index % columns;
				const int row = index / columns;
				if (row >= expand_row.size()) {
					expand_row.push_back(false);
				}
				if (child->get_h_size_flags() & Control::SIZE_EXPAND) {
					expand_col.write[col] = true;
				}
				if (child->get_v_size_flags() & Control::SIZE_EXPAND) {
					expand_row.write[row] = true;
				}
				index++;
			}
			String cols;
			for (int i = 0; i < columns; i++) {
				cols += String(i ? " " : "") + (expand_col[i] ? "auto" : "max-content");
			}
			String rows;
			for (int i = 0; i < expand_row.size(); i++) {
				rows += String(i ? " " : "") + (expand_row[i] ? "auto" : "max-content");
			}
			r_decls.push_back("display: grid");
			r_decls.push_back("grid-template-columns: " + cols);
			if (!rows.is_empty()) {
				r_decls.push_back("grid-template-rows: " + rows);
			}
			r_decls.push_back("gap: " + px(get_constant(p_control, "v_separation", 4)) + " " + px(get_constant(p_control, "h_separation", 4)));
		} else if (Object::cast_to<MarginContainer>(p_control)) {
			r_decls.push_back("display: grid");
			r_decls.push_back("padding: " + px(get_constant(p_control, "margin_top", 0)) + " " + px(get_constant(p_control, "margin_right", 0)) + " " + px(get_constant(p_control, "margin_bottom", 0)) + " " + px(get_constant(p_control, "margin_left", 0)));
			r_decls.push_back("box-sizing: border-box");
		} else if (Object::cast_to<PanelContainer>(p_control)) {
			r_decls.push_back("display: grid");
			r_decls.push_back("box-sizing: border-box");
		} else if (Object::cast_to<CenterContainer>(p_control)) {
			r_decls.push_back("display: grid");
			r_decls.push_back("place-items: center");
		} else if (Object::cast_to<Container>(p_control) && !Object::cast_to<ScrollContainer>(p_control) && !Object::cast_to<TabContainer>(p_control)) {
			// No mapping of its own: a flex box in the direction the children were given (see flowing_of).
			const Flowing own = flowing_of(p_control);
			r_decls.push_back("display: flex");
			r_decls.push_back(String("flex-direction: ") + (own.vertical ? "column" : "row"));
		} else if (ScrollContainer *s = Object::cast_to<ScrollContainer>(p_control)) {
			auto mode = [](ScrollContainer::ScrollMode p_mode) -> String {
				switch (p_mode) {
					case ScrollContainer::SCROLL_MODE_DISABLED:
					case ScrollContainer::SCROLL_MODE_SHOW_NEVER:
						return "hidden";
					case ScrollContainer::SCROLL_MODE_SHOW_ALWAYS:
						return "scroll";
					default:
						return "auto";
				}
			};
			r_decls.push_back("overflow-x: " + mode(s->get_horizontal_scroll_mode()));
			r_decls.push_back("overflow-y: " + mode(s->get_vertical_scroll_mode()));
			if (s->get_horizontal_scroll_mode() == ScrollContainer::SCROLL_MODE_SHOW_NEVER || s->get_vertical_scroll_mode() == ScrollContainer::SCROLL_MODE_SHOW_NEVER) {
				approximate(p_control, "a scroll mode that hides the bar scrolls no more here: the content is clipped");
			}
		}
	}

	// ---- Signals ----

	static String event_of(Node *p_node, const String &p_signal) {
		if (p_signal == "pressed") {
			return "click";
		}
		if (p_signal == "toggled") {
			return "change";
		}
		if (p_signal == "button_down") {
			return "mousedown";
		}
		if (p_signal == "button_up") {
			return "mouseup";
		}
		if (p_signal == "text_changed" || p_signal == "value_changed") {
			return "input";
		}
		if (p_signal == "item_selected") {
			return "change";
		}
		if (p_signal == "text_submitted") {
			return "keydown";
		}
		if (p_signal == "mouse_entered") {
			return "mouseenter";
		}
		if (p_signal == "mouse_exited") {
			return "mouseleave";
		}
		if (p_signal == "focus_entered") {
			return "focus";
		}
		if (p_signal == "focus_exited") {
			return "blur";
		}
		return String();
	}

	String handler_attrs(Node *p_node, const String &p_path) {
		String attrs;
		if (!connections.has(p_path)) {
			return attrs;
		}
		HashSet<String> events;
		for (const SignalWire &c : connections[p_path]) {
			const String event = event_of(p_node, c.signal);
			if (event.is_empty()) {
				unsupported(p_node, "signal \"" + c.signal + "\" (to " + c.method + ") has no page event: connect it in the script");
				continue;
			}
			if (events.has(event)) {
				unsupported(p_node, "signal \"" + c.signal + "\" (to " + c.method + ") shares the page event \"" + event + "\" with another connection: only the first is wired");
				continue;
			}
			events.insert(event);
			attrs += " on:" + event + "=\"" + attr_escape(c.method) + "\"";
			if (c.signal == "text_submitted") {
				approximate(p_node, "text_submitted becomes on:keydown: the handler runs on every key, check event.key for Enter");
			}
			String desc = p_path + ": " + c.signal;
			if (c.target != ".") {
				desc += " (it went to the node " + c.target + "; the stub is on the root script)";
			}
			if (!stub_methods.has(c.method)) {
				stub_order.push_back(c.method);
			}
			stub_methods[c.method].push_back(desc);
		}
		return attrs;
	}

	// ---- Resources ----

	String resource_url(Node *p_node, const Ref<Resource> &p_res, const String &p_what) {
		if (p_res.is_null()) {
			return String();
		}
		const String path = p_res->get_path();
		if (path.is_empty() || path.contains("::")) {
			unsupported(p_node, p_what + " is a resource saved inside the scene: save it as a file and set the source by hand");
			return String();
		}
		return path;
	}

	// ---- Elements ----

	String unique_id(const String &p_name) {
		String base = css_ident(p_name);
		String id = base;
		int n = 2;
		while (used_ids.has(id)) {
			id = base + "_" + itos(n++);
		}
		used_ids.insert(id);
		return id;
	}

	Element describe(Control *p_control, const String &p_id, Vector<String> &r_decls, String &r_extra_attrs) {
		Element e;
		const String k = p_control->get_class();
		if (k == "Label") {
			Label *l = Object::cast_to<Label>(p_control);
			e.tag = "span";
			e.inner = text_escape(l->get_text());
			e.inner_is_text = true;
			switch (l->get_horizontal_alignment()) {
				case HORIZONTAL_ALIGNMENT_CENTER:
					r_decls.push_back("text-align: center");
					break;
				case HORIZONTAL_ALIGNMENT_RIGHT:
					r_decls.push_back("text-align: right");
					break;
				case HORIZONTAL_ALIGNMENT_FILL:
					r_decls.push_back("text-align: justify");
					break;
				default:
					break;
			}
			if (l->get_vertical_alignment() != VERTICAL_ALIGNMENT_TOP) {
				r_decls.push_back("display: flex");
				r_decls.push_back("flex-direction: column");
				r_decls.push_back(String("justify-content: ") + (l->get_vertical_alignment() == VERTICAL_ALIGNMENT_BOTTOM ? "flex-end" : "center"));
				if (l->get_vertical_alignment() == VERTICAL_ALIGNMENT_FILL) {
					approximate(p_control, "vertical fill alignment is centred");
				}
			}
			e.look = looks.label_look(p_control);
			e.has_look = true;
			if (l->get_autowrap_mode() != TextServer::AUTOWRAP_OFF || l->get_text().contains("\n")) {
				// Godot adds the line spacing between lines, the page adds it to every line.
				const Ref<Font> font = HtmlSceneLooks::font_of(p_control);
				if (font.is_valid()) {
					r_decls.push_back("line-height: " + px(font->get_height(HtmlSceneLooks::font_size_of(p_control)) + p_control->get_theme_constant("line_spacing")));
				}
			}
			r_decls.push_back(String("white-space: ") + (l->get_autowrap_mode() == TextServer::AUTOWRAP_OFF ? "pre" : "pre-wrap"));
			if (l->get_autowrap_mode() == TextServer::AUTOWRAP_ARBITRARY) {
				r_decls.push_back("overflow-wrap: anywhere");
			}
			if (l->is_uppercase()) {
				r_decls.push_back("text-transform: uppercase");
			}
			if (l->is_clipping_text()) {
				r_decls.push_back("overflow: hidden");
			}
			if (l->get_text_overrun_behavior() >= TextServer::OVERRUN_TRIM_ELLIPSIS) {
				r_decls.push_back("overflow: hidden");
				r_decls.push_back("text-overflow: ellipsis");
				r_decls.push_back("white-space: nowrap");
			}
		} else if (k == "RichTextLabel") {
			RichTextLabel *r = Object::cast_to<RichTextLabel>(p_control);
			if (r->is_using_bbcode()) {
				Vector<String> bad;
				e.inner = HtmlSceneConverter::bbcode_to_html(r->get_text(), &bad);
				for (const String &b : bad) {
					unsupported(p_control, "BBCode " + b);
				}
			} else {
				e.inner = text_escape(r->get_text());
			}
			e.inner_is_text = true;
			r_decls.push_back("white-space: pre-wrap");
			e.look = looks.rich_text_look(p_control);
			e.has_look = true;
		} else if (k == "Button" || k == "LinkButton" || k == "OptionButton") {
			if (k == "OptionButton") {
				OptionButton *o = Object::cast_to<OptionButton>(p_control);
				e.tag = "select";
				const int selected = o->get_selected() < 0 ? 0 : o->get_selected(); // A list that was loaded has the first one chosen.
				for (int i = 0; i < o->get_item_count(); i++) {
					e.inner += "<option" + String(i == selected ? " selected" : "") + ">" + text_escape(o->get_item_text(i)) + "</option>";
				}
				e.inner_is_text = true;
				if (o->is_disabled()) {
					e.attrs += " disabled";
				}
				e.look = looks.option_look(p_control);
				e.has_look = true;
			} else if (k == "LinkButton") {
				LinkButton *l = Object::cast_to<LinkButton>(p_control);
				e.tag = "a";
				e.attrs += " href=\"" + attr_escape(l->get_uri().is_empty() ? String("#") : l->get_uri()) + "\"";
				e.inner = text_escape(l->get_text());
				e.inner_is_text = true;
				e.look = looks.link_look(p_control);
				e.has_look = true;
				if (l->is_disabled()) {
					e.attrs += " aria-disabled=\"true\"";
				}
			} else {
				Button *b = Object::cast_to<Button>(p_control);
				e.tag = "button";
				e.attrs += " type=\"button\"";
				if (b->is_disabled()) {
					e.attrs += " disabled";
				}
				if (b->is_toggle_mode()) {
					e.attrs += String(" aria-pressed=\"") + (b->is_pressed() ? "true" : "false") + "\"";
					approximate(p_control, "toggle mode: the pressed state is not kept by the page, set it from the script");
				}
				const String icon = resource_url(p_control, b->get_button_icon(), "the icon");
				e.inner = (icon.is_empty() ? String() : "<img src=\"" + attr_escape(icon) + "\" alt=\"\"> ") + text_escape(b->get_text());
				e.inner_is_text = true;
				e.look = looks.button_look(p_control, b->is_flat());
				e.has_look = true;
				if (!icon.is_empty()) {
					r_decls.push_back("display: inline-flex");
					r_decls.push_back("align-items: center");
					r_decls.push_back("justify-content: center");
					r_decls.push_back("gap: " + px(MAX(0, p_control->get_theme_constant("h_separation"))));
				}
				switch (b->get_text_alignment()) {
					case HORIZONTAL_ALIGNMENT_LEFT:
						r_decls.push_back("text-align: left");
						break;
					case HORIZONTAL_ALIGNMENT_RIGHT:
						r_decls.push_back("text-align: right");
						break;
					default:
						break;
				}
				if (b->is_flat()) {
					r_extra_attrs += " data-flat";
				}
			}
		} else if (k == "CheckBox" || k == "CheckButton") {
			Button *b = Object::cast_to<Button>(p_control);
			e.tag = "label";
			const bool radio = k == "CheckBox" && b->get_button_group().is_valid();
			e.inner = "<input type=\"" + String(radio ? "radio" : "checkbox") + "\" id=\"" + p_id + "_input\"" + String(b->is_pressed() ? " checked" : "") + String(b->is_disabled() ? " disabled" : "") + ">" + text_escape(b->get_text());
			e.inner_is_text = true;
			e.handler_on = "input";
			if (b->is_disabled()) {
				e.attrs += " aria-disabled=\"true\"";
			}
			e.look = looks.check_look(p_control, radio);
			e.has_look = true;
		} else if (k == "LineEdit") {
			LineEdit *l = Object::cast_to<LineEdit>(p_control);
			e.tag = "input";
			e.is_void = true;
			e.attrs += String(" type=\"") + (l->is_secret() ? "password" : "text") + "\"";
			if (!l->get_text().is_empty()) {
				e.attrs += " value=\"" + attr_escape(l->get_text()) + "\"";
			}
			if (!l->get_placeholder().is_empty()) {
				e.attrs += " placeholder=\"" + attr_escape(l->get_placeholder()) + "\"";
			}
			if (!l->is_editable()) {
				e.attrs += " readonly";
			}
			if (l->get_max_length() > 0) {
				e.attrs += " maxlength=\"" + itos(l->get_max_length()) + "\"";
			}
			if (l->get_horizontal_alignment() == HORIZONTAL_ALIGNMENT_CENTER) {
				r_decls.push_back("text-align: center");
			} else if (l->get_horizontal_alignment() == HORIZONTAL_ALIGNMENT_RIGHT) {
				r_decls.push_back("text-align: right");
			}
			e.look = looks.line_edit_look(p_control);
			e.has_look = true;
		} else if (k == "TextEdit") {
			TextEdit *t = Object::cast_to<TextEdit>(p_control);
			e.tag = "textarea";
			e.inner = text_escape(t->get_text());
			e.inner_is_text = true;
			if (!t->get_placeholder().is_empty()) {
				e.attrs += " placeholder=\"" + attr_escape(t->get_placeholder()) + "\"";
			}
			if (!t->is_editable()) {
				e.attrs += " readonly";
			}
			e.look = looks.text_edit_look(p_control);
			e.has_look = true;
		} else if (k == "SpinBox") {
			SpinBox *sp = Object::cast_to<SpinBox>(p_control);
			e.tag = "div";
			String shown = String::num(sp->get_value(), Math::range_step_decimals(sp->get_step()));
			shown = sp->get_prefix() + (sp->get_prefix().is_empty() ? "" : " ") + shown + (sp->get_suffix().is_empty() ? "" : " ") + sp->get_suffix();
			LineEdit *inner = sp->get_line_edit();
			const String field_class = looks.add("LineEdit", "SpinBoxInnerLineEdit", false, looks.line_edit_look(inner));
			e.inner = "<input class=\"LineEdit " + field_class + "\" type=\"text\" value=\"" + attr_escape(shown) + "\"" + String(sp->is_editable() ? "" : " readonly") + ">";
			e.inner += "<div class=\"buttons\"><span class=\"up\"></span><span class=\"down\"></span></div>";
			e.inner_is_text = true;
			e.look = looks.spin_look(p_control);
			e.has_look = true;
			e.attrs += " role=\"spinbutton\" aria-valuemin=\"" + fmt(sp->get_min()) + "\" aria-valuemax=\"" + fmt(sp->get_max()) + "\" aria-valuenow=\"" + fmt(sp->get_value()) + "\"";
		} else if (k == "HSlider" || k == "VSlider") {
			Slider *s = Object::cast_to<Slider>(p_control);
			e.tag = "input";
			e.is_void = true;
			e.attrs += " type=\"range\" min=\"" + fmt(s->get_min()) + "\" max=\"" + fmt(s->get_max()) + "\" step=\"" + fmt(s->get_step()) + "\" value=\"" + fmt(s->get_value()) + "\"";
			if (k == "VSlider") {
				r_decls.push_back("writing-mode: vertical-lr");
				r_decls.push_back("direction: rtl");
			}
			if (!s->is_editable()) {
				e.attrs += " disabled";
			}
			double ratio = s->get_as_ratio();
			if (Math::is_nan(ratio)) {
				ratio = 0;
			}
			e.attrs += " style=\"--ratio: " + fmt(ratio) + "\"";
			e.look = looks.slider_look(p_control, k == "VSlider");
			e.has_look = true;
			if (s->get_ticks() > 1) {
				unsupported(p_control, "the tick marks are not drawn");
			}
		} else if (k == "ProgressBar") {
			ProgressBar *p = Object::cast_to<ProgressBar>(p_control);
			// A bar of parts (the background, the fill and the percentage), because the engine draws the fill over the whole box and a
			// <progress> has no place for the percentage text.
			e.tag = "div";
			e.attrs += " role=\"progressbar\" aria-valuemin=\"" + fmt(p->get_min()) + "\" aria-valuemax=\"" + fmt(p->get_max()) + "\" aria-valuenow=\"" + fmt(p->get_value()) + "\"";
			double ratio = p->get_as_ratio();
			if (Math::is_equal_approx(p->get_max(), p->get_min())) {
				ratio = 1;
			}
			ratio = CLAMP(ratio, 0.0, 1.0);
			const bool vertical = p->get_fill_mode() == ProgressBar::FILL_TOP_TO_BOTTOM || p->get_fill_mode() == ProgressBar::FILL_BOTTOM_TO_TOP;
			Ref<StyleBox> fill_box = p_control->get_theme_stylebox("fill");
			const double mp = fill_box.is_valid() ? (vertical ? fill_box->get_minimum_size().height : fill_box->get_minimum_size().width) : 0;
			const String size = "calc(" + fmt(ratio * 100.0) + "% + " + fmt((1.0 - ratio) * mp) + "px)";
			String fill_style;
			if (ratio > 0) {
				switch (p->get_fill_mode()) {
					case ProgressBar::FILL_BEGIN_TO_END:
						fill_style = "left: 0; top: 0; height: 100%; width: " + size;
						break;
					case ProgressBar::FILL_END_TO_BEGIN:
						fill_style = "right: 0; top: 0; height: 100%; width: " + size;
						break;
					case ProgressBar::FILL_TOP_TO_BOTTOM:
						fill_style = "left: 0; top: 0; width: 100%; height: " + size;
						break;
					default:
						fill_style = "left: 0; bottom: 0; width: 100%; height: " + size;
						break;
				}
			}
			e.inner = "<div class=\"fill\"" + (fill_style.is_empty() ? String() : " style=\"" + fill_style + "\"") + "></div>";
			if (p->is_percentage_shown()) {
				e.inner += "<span class=\"percentage\">" + itos((int)Math::round(ratio * 100.0)) + "%</span>";
			}
			e.inner_is_text = true;
			e.look = looks.progress_look(p_control);
			e.has_look = true;
			if (p->is_indeterminate()) {
				unsupported(p_control, "indeterminate: the bar is drawn as a determinate one");
			}
		} else if (k == "TextureRect") {
			TextureRect *t = Object::cast_to<TextureRect>(p_control);
			e.tag = "img";
			e.is_void = true;
			const String src = resource_url(p_control, t->get_texture(), "the texture");
			e.attrs += " src=\"" + attr_escape(src) + "\" alt=\"\"";
			switch (t->get_stretch_mode()) {
				case TextureRect::STRETCH_SCALE:
					r_decls.push_back("object-fit: fill");
					break;
				case TextureRect::STRETCH_KEEP_ASPECT:
				case TextureRect::STRETCH_KEEP_ASPECT_CENTERED:
					r_decls.push_back("object-fit: contain");
					if (t->get_stretch_mode() == TextureRect::STRETCH_KEEP_ASPECT) {
						r_decls.push_back("object-position: left top");
					}
					break;
				case TextureRect::STRETCH_KEEP_ASPECT_COVERED:
					r_decls.push_back("object-fit: cover");
					break;
				case TextureRect::STRETCH_KEEP:
					r_decls.push_back("object-fit: none");
					r_decls.push_back("object-position: left top");
					break;
				case TextureRect::STRETCH_KEEP_CENTERED:
					r_decls.push_back("object-fit: none");
					break;
				case TextureRect::STRETCH_TILE:
					unsupported(p_control, "stretch_mode Tile: the texture is stretched");
					break;
			}
			if (t->is_flipped_h() || t->is_flipped_v()) {
				r_decls.push_back(String("transform: scale(") + (t->is_flipped_h() ? "-1" : "1") + ", " + (t->is_flipped_v() ? "-1" : "1") + ")");
			}
		} else if (k == "ColorRect") {
			r_decls.push_back("background-color: " + css_color(Object::cast_to<ColorRect>(p_control)->get_color()));
		} else if (k == "HSeparator" || k == "VSeparator") {
			const int sep = get_constant(p_control, "separation", 4);
			r_decls.push_back(String(k == "HSeparator" ? "min-height: " : "min-width: ") + px(sep));
			e.look = looks.separator_look(p_control, k == "VSeparator");
			e.has_look = true;
		} else if (k == "Panel" || k == "PanelContainer") {
			e.look = looks.panel_look(p_control, k == "PanelContainer");
			e.has_look = true;
		} else if (k == "ScrollContainer") {
			HtmlSceneLooks::Look look = looks.scroll_look(p_control, true);
			const HtmlSceneLooks::Look horizontal = looks.scroll_look(p_control, false);
			for (const HtmlSceneLooks::Rule &r : horizontal) {
				look.push_back(r);
			}
			e.look = look;
			e.has_look = true;
		} else if (k == "MenuButton") {
			Button *b = Object::cast_to<Button>(p_control);
			e.tag = "button";
			e.attrs += " type=\"button\"";
			if (b->is_disabled()) {
				e.attrs += " disabled";
			}
			e.inner = text_escape(b->get_text());
			e.inner_is_text = true;
			e.look = looks.menu_look(p_control);
			e.has_look = true;
			if (b->is_flat()) {
				r_extra_attrs += " data-flat";
			}
			unsupported(p_control, "the items of the menu (a PopupMenu) are not converted");
		} else if (k == "ColorPickerButton") {
			ColorPickerButton *cp = Object::cast_to<ColorPickerButton>(p_control);
			e.tag = "button";
			e.attrs += " type=\"button\"";
			e.inner = "<span class=\"swatch\" style=\"background-color: " + css_color(cp->get_pick_color()) + "\"></span>";
			e.inner_is_text = true;
			e.look = looks.color_button_look(p_control);
			e.has_look = true;
			if (!cp->get_text().is_empty()) {
				approximate(p_control, "the button's own text is not drawn over the swatch");
			}
		} else if (k == "HSplitContainer" || k == "VSplitContainer") {
			e.look = looks.split_look(p_control, k == "VSplitContainer");
			e.has_look = true;
		} else if (k == "ItemList") {
			ItemList *il = Object::cast_to<ItemList>(p_control);
			e.tag = "div";
			e.attrs += " role=\"listbox\"";
			for (int i = 0; i < il->get_item_count(); i++) {
				String icon;
				if (il->get_item_icon(i).is_valid()) {
					const String src = resource_url(p_control, il->get_item_icon(i), "an item's icon");
					if (!src.is_empty()) {
						const Vector2i fixed = il->get_fixed_icon_size();
						icon = "<img src=\"" + attr_escape(src) + "\" alt=\"\"" + (fixed.x > 0 && fixed.y > 0 ? " width=\"" + itos(fixed.x) + "\" height=\"" + itos(fixed.y) + "\"" : String()) + ">";
					}
				}
				e.inner += "<div class=\"item\" role=\"option\"" + String(il->is_selected(i) ? " aria-selected=\"true\"" : "") + String(il->is_item_disabled(i) ? " aria-disabled=\"true\"" : "") + ">" + icon + text_escape(il->get_item_text(i)) + "</div>";
			}
			e.inner_is_text = true;
			e.look = looks.item_list_look(p_control);
			e.has_look = true;
			if (il->get_max_columns() != 1 || il->get_icon_mode() != ItemList::ICON_MODE_LEFT) {
				approximate(p_control, "an item list with columns or icons on top is drawn as one column");
			}
		} else if (k == "Tree") {
			e.tag = "div";
			e.attrs += " role=\"tree\"";
			e.look = looks.tree_look(p_control);
			e.has_look = true;
			unsupported(p_control, "a Tree's items are not part of the scene (a script makes them): the page has the empty tree");
		} else if (k == "FoldableContainer") {
			FoldableContainer *fc = Object::cast_to<FoldableContainer>(p_control);
			e.tag = "div";
			if (fc->is_folded()) {
				e.attrs += " data-folded";
			}
			e.before_children = "<div class=\"title\"><i></i>" + text_escape(fc->get_title()) + "</div>";
			e.wrap_open = "<div class=\"content\">";
			e.wrap_close = "</div>";
			e.look = looks.foldable_look(p_control);
			e.has_look = true;
			if (fc->is_folded()) {
				approximate(p_control, "a folded container's content is hidden by the page's own rule, the arrow does not toggle it: set it from the script");
				e.wrap_open = "<div class=\"content\" hidden>";
			}
		} else if (k == "NinePatchRect") {
			NinePatchRect *np = Object::cast_to<NinePatchRect>(p_control);
			Ref<StyleBoxTexture> box;
			box.instantiate();
			box->set_texture(np->get_texture());
			box->set_texture_margin(SIDE_LEFT, np->get_patch_margin(SIDE_LEFT));
			box->set_texture_margin(SIDE_TOP, np->get_patch_margin(SIDE_TOP));
			box->set_texture_margin(SIDE_RIGHT, np->get_patch_margin(SIDE_RIGHT));
			box->set_texture_margin(SIDE_BOTTOM, np->get_patch_margin(SIDE_BOTTOM));
			box->set_region_rect(np->get_region_rect());
			box->set_draw_center(np->is_draw_center_enabled());
			box->set_h_axis_stretch_mode((StyleBoxTexture::AxisStretchMode)(int)np->get_h_axis_stretch_mode());
			box->set_v_axis_stretch_mode((StyleBoxTexture::AxisStretchMode)(int)np->get_v_axis_stretch_mode());
			box->set_modulate(np->get_self_modulate());
			const String url = looks.resource_url(box, "ninepatch_" + p_id, "tres");
			if (url.is_empty()) {
				unsupported(p_control, "the nine-patch could not be saved as a resource");
			} else {
				r_decls.push_back("-godot-stylebox: " + url);
			}
			for (const String &problem : looks.problems) {
				approximate(p_control, problem);
			}
			looks.problems.clear();
		} else if (k == "GraphEdit" || k == "GraphNode" || k == "GraphFrame") {
			e.mapped = false;
			if (k == "GraphEdit") {
				e.inner = "<span style=\"position: absolute; left: 6px; top: 4px; color: #aaaaaa; font-size: 12px\">GraphEdit: not converted (a node editor)</span>";
				e.inner_is_text = true;
				r_decls.push_back("position: relative");
				r_decls.push_back("background: #00000040");
			}
		} else if (k == "TabContainer" || k == "TabBar") {
			const bool container = k == "TabContainer";
			String tabs;
			int count = 0;
			int current = 0;
			if (container) {
				TabContainer *tc = Object::cast_to<TabContainer>(p_control);
				count = tc->get_tab_count();
				current = tc->get_current_tab();
				for (int i = 0; i < count; i++) {
					tabs += "<span class=\"tab\" role=\"tab\"" + String(i == current ? " aria-selected=\"true\"" : "") + String(tc->is_tab_disabled(i) ? " aria-disabled=\"true\"" : "") + ">" + text_escape(tc->get_tab_title(i)) + "</span>";
				}
				e.before_children = "<div class=\"tabs\" role=\"tablist\">" + tabs + "</div>";
				e.wrap_open = "<div class=\"tabpanel\">";
				e.wrap_close = "</div>";
			} else {
				TabBar *tb = Object::cast_to<TabBar>(p_control);
				count = tb->get_tab_count();
				current = tb->get_current_tab();
				for (int i = 0; i < count; i++) {
					tabs += "<span class=\"tab\" role=\"tab\"" + String(i == current ? " aria-selected=\"true\"" : "") + String(tb->is_tab_disabled(i) ? " aria-disabled=\"true\"" : "") + ">" + text_escape(tb->get_tab_title(i)) + "</span>";
				}
				e.attrs += " role=\"tablist\"";
				e.inner = tabs;
				e.inner_is_text = true;
			}
			e.look = looks.tabs_look(p_control, container);
			e.has_look = true;
		} else if (k == "Control" || k == "MarginContainer" || k == "CenterContainer" || k == "HBoxContainer" || k == "VBoxContainer" || k == "BoxContainer" || k == "GridContainer" || k == "HFlowContainer" || k == "VFlowContainer" || k == "FlowContainer") {
			// A box.
		} else {
			e.mapped = false;
		}
		return e;
	}

	// ---- Emission ----

	// The children of a node; a split container has its divider after the first visible one.
	void emit_children(Control *p_parent, const Flowing &p_flow, int p_depth, const String &p_indent) {
		SplitContainer *split = Object::cast_to<SplitContainer>(p_parent);
		int visible = 0;
		int total_visible = 0;
		if (split) {
			for (int i = 0; i < p_parent->get_child_count(false); i++) {
				Control *cc = Object::cast_to<Control>(p_parent->get_child(i, false));
				total_visible += (cc && cc->is_visible()) ? 1 : 0;
			}
		}
		for (int i = 0; i < p_parent->get_child_count(false); i++) {
			Node *n = p_parent->get_child(i, false);
			emit(n, p_flow, p_depth);
			Control *cc = Object::cast_to<Control>(n);
			if (split && cc && cc->is_visible()) {
				visible++;
				if (visible == 1 && total_visible > 1) {
					const bool hidden = split->get_dragger_visibility() == SplitContainer::DRAGGER_HIDDEN_COLLAPSED;
					html += p_indent + "<div class=\"grabber\" role=\"separator\" tabindex=\"0\" aria-orientation=\"" + String(split->is_vertical() ? "horizontal" : "vertical") + "\"" + (hidden ? " hidden" : "") + "></div>\n";
				}
			}
		}
	}

	void emit(Node *p_node, const Flowing &p_parent, int p_depth) {
		result->node_count++;
		const String indent = String("\t").repeat(p_depth + 1);
		Control *c = Object::cast_to<Control>(p_node);
		const String path = String(root->get_path_to(p_node));
		if (!c) {
			// Not a Control: the page has no equivalent. The first non-Control node of the scene's root is looked through.
			int below = 0;
			Vector<Node *> todo;
			todo.push_back(p_node);
			while (!todo.is_empty()) {
				Node *n = todo[todo.size() - 1];
				todo.resize(todo.size() - 1);
				for (int i = 0; i < n->get_child_count(false); i++) {
					below++;
					todo.push_back(n->get_child(i, false));
				}
			}
			html += indent + "<!-- " + comment_safe(p_node->get_class() + " \"" + String(p_node->get_name()) + "\" is not a Control: not converted" + (below ? " (nor its " + itos(below) + " nodes below)" : "")) + " -->\n";
			unsupported(p_node, p_node->get_class() + " is not a Control" + (below ? "; its " + itos(below) + " nodes below are not converted either" : ""));
			result->node_count += below;
			return;
		}

		const String id = unique_id(String(p_node->get_name()));
		Vector<String> decls;
		String extra_attrs;
		Element el = describe(c, id, decls, extra_attrs);
		const String klass = c->get_class();

		const Flowing own = flowing_of(c);
		const bool is_container = Object::cast_to<Container>(c) != nullptr;

		Vector<String> layout;
		child_decls(c, p_parent, layout);
		container_decls(c, layout);
		if (!is_container && p_parent.flow != FLOW_ABSOLUTE && c->get_child_count(false) > 0) {
			layout.push_back("position: relative");
		}
		// Panel and the like draw their own look; a Control with children needs a box of its own.
		if (!el.mapped) {
			el.tag = "div";
			unsupported(p_node, klass + " has no HTML mapping yet: it is a box, with its children inside");
		} else {
			result->mapped_count++;
		}

		// Common properties.
		const Color modulate = c->get_modulate();
		if (modulate.a < 0.999f) {
			layout.push_back("opacity: " + fmt(modulate.a));
		}
		if (modulate.r < 0.999f || modulate.g < 0.999f || modulate.b < 0.999f) {
			unsupported(p_node, "modulate colour " + css_color(modulate) + " is not applied (only its alpha is)");
		}
		const real_t rot = c->get_rotation();
		const Vector2 scale = c->get_scale();
		if (!Math::is_zero_approx(rot) || !scale.is_equal_approx(Vector2(1, 1))) {
			String t;
			if (!Math::is_zero_approx(rot)) {
				t += "rotate(" + fmt(Math::rad_to_deg(rot)) + "deg)";
			}
			if (!scale.is_equal_approx(Vector2(1, 1))) {
				t += String(t.is_empty() ? "" : " ") + "scale(" + fmt(scale.x) + ", " + fmt(scale.y) + ")";
			}
			const Vector2 pivot = c->get_pivot_offset();
			layout.push_back("transform-origin: " + px(pivot.x) + " " + px(pivot.y));
			layout.push_back("transform: " + t);
		}
		if (c->get_mouse_filter() == Control::MOUSE_FILTER_IGNORE) {
			layout.push_back("pointer-events: none");
		}
		if (c->is_clipping_contents()) {
			layout.push_back("overflow: hidden");
		}
		// Own declarations of the node's kind after the layout, so a kind can refine a layout rule.
		for (const String &d : decls) {
			layout.push_back(d);
		}
		if (!c->is_visible()) {
			layout.push_back("display: none");
		}

		// The look: the class of its type, and the class of the look it has (the plain one is the type's).
		String classes = klass;
		if (el.has_look) {
			const String variation = c->get_theme_type_variation();
			const bool overridden = has_overrides(c);
			const String preferred = !variation.is_empty() ? css_ident(variation) : (overridden ? id + "_style" : String());
			classes += " " + looks.add(klass, preferred, variation.is_empty() && !overridden, el.look);
			for (const String &problem : looks.problems) {
				approximate(p_node, problem);
			}
			looks.problems.clear();
		} else if (c->get_theme_type_variation() != StringName()) {
			approximate(p_node, "theme_type_variation is only mapped on the nodes that draw a look (label, button, panel, ...)");
		}

		String handler = handler_attrs(p_node, path);
		String attrs = " id=\"" + id + "\" class=\"" + attr_escape(classes) + "\"" + el.attrs + extra_attrs;
		if (!c->get_tooltip_text().is_empty()) {
			attrs += " title=\"" + attr_escape(c->get_tooltip_text()) + "\"";
		}
		if (el.handler_on.is_empty()) {
			attrs += handler;
		} else {
			// The handlers go on the <input> inside the label.
			el.inner = el.inner.replace("<input type=\"checkbox\"", "<input" + handler + " type=\"checkbox\"");
		}

		// CSS.
		if (!layout.is_empty()) {
			css += "/* " + comment_safe(path + " (" + klass + ")") + " */\n#" + id + " {\n";
			for (const String &d : layout) {
				css += "\t" + d + ";\n";
			}
			css += "}\n";
		}

		// HTML.
		if (!el.mapped) {
			html += indent + "<!-- " + comment_safe(klass + " \"" + String(p_node->get_name()) + "\" has no HTML mapping yet") + " -->\n";
		}
		html += indent + "<" + el.tag + attrs + ">";
		const Flowing child_flow = own;
		const bool has_children = c->get_child_count(false) > 0;
		if (el.is_void) {
			if (has_children) {
				unsupported(p_node, "the children of a " + klass + " cannot go inside its element and are not converted");
				result->node_count += c->get_child_count(false);
			}
			html += "\n";
			return;
		}
		if (el.inner_is_text || !has_children) {
			html += el.inner;
			if (has_children) {
				html += "\n";
				emit_children(c, child_flow, p_depth + 1, indent + "\t");
				html += indent;
			}
			html += "</" + el.tag + ">\n";
			return;
		}
		html += "\n";
		if (!el.before_children.is_empty()) {
			html += indent + "\t" + el.before_children + "\n";
		}
		const bool wrapped = !el.wrap_open.is_empty();
		if (wrapped) {
			html += indent + "\t" + el.wrap_open + "\n";
		}
		emit_children(c, child_flow, p_depth + (wrapped ? 2 : 1), indent + (wrapped ? "\t\t" : "\t"));
		if (wrapped) {
			html += indent + "\t" + el.wrap_close + "\n";
		}
		html += indent + "</" + el.tag + ">\n";
	}
};

} // namespace

// ---- Files ----

namespace {

bool write_text(const String &p_path, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	if (f.is_null()) {
		return false;
	}
	f->store_string(p_text);
	return true;
}

} // namespace

// ---- The entry points ----

HtmlSceneConverter::Result HtmlSceneConverter::convert(const String &p_scene, const String &p_folder) {
	return convert(p_scene, p_folder, Options());
}

// A Control works out its minimum size once, while the scene is made and before its theme is known, and a node that is not in a tree never
// works it out again. So the sizes are measured with the scene in the tree, for as long as it takes: scripts are taken off (nothing of the
// scene runs) and nodes that are not Controls are lifted out (a Timer or a player would start), then everything is put back.
struct Lifted {
	Node *node = nullptr;
	Node *parent = nullptr;
	int index = 0;
};

static void strip_scripts(Node *p_node) {
	if (!p_node->get_script().is_null()) {
		p_node->set_script(Variant());
	}
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		strip_scripts(p_node->get_child(i, false));
	}
}

static void lift_non_controls(Node *p_node, Vector<Lifted> &r_lifted) {
	for (int i = p_node->get_child_count(false) - 1; i >= 0; i--) {
		Node *child = p_node->get_child(i, false);
		if (Object::cast_to<Control>(child)) {
			lift_non_controls(child, r_lifted);
		} else {
			Lifted l;
			l.node = child;
			l.parent = p_node;
			l.index = i;
			r_lifted.push_back(l);
			p_node->remove_child(child);
		}
	}
}

static void collect_minimums(Node *p_node, HashMap<Control *, Size2> &r_sizes) {
	if (Control *c = Object::cast_to<Control>(p_node)) {
		r_sizes[c] = c->get_combined_minimum_size();
	}
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		collect_minimums(p_node->get_child(i, false), r_sizes);
	}
}

static void measure_minimums(Node *p_root, HashMap<Control *, Size2> &r_sizes) {
	SceneTree *tree = SceneTree::get_singleton();
	if (!tree || !tree->get_root() || !Object::cast_to<Control>(p_root)) {
		return;
	}
	strip_scripts(p_root);
	Vector<Lifted> lifted;
	lift_non_controls(p_root, lifted);
	tree->get_root()->add_child(p_root);
	collect_minimums(p_root, r_sizes);
	tree->get_root()->remove_child(p_root);
	// Back in the order they were taken out: the last taken has the lowest index among its siblings.
	for (int i = lifted.size() - 1; i >= 0; i--) {
		lifted[i].parent->add_child(lifted[i].node);
		lifted[i].parent->move_child(lifted[i].node, lifted[i].index);
	}
}

static void refresh_themes(Node *p_node) {
	// A SpinBox made its field before it had a parent, and a theme reaches a node only when it is added: add the field again.
	if (SpinBox *spin = Object::cast_to<SpinBox>(p_node)) {
		LineEdit *field = spin->get_line_edit();
		if (field && field->get_parent() == spin) {
			spin->remove_child(field);
			spin->add_child(field, false, Node::INTERNAL_MODE_FRONT);
			field->notification(Control::NOTIFICATION_THEME_CHANGED);
		}
	}
	if (Control *c = Object::cast_to<Control>(p_node)) {
		c->notification(Control::NOTIFICATION_THEME_CHANGED);
	}
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		refresh_themes(p_node->get_child(i, false));
	}
}

HtmlSceneConverter::Result HtmlSceneConverter::convert(const String &p_scene, const String &p_folder, const Options &p_options) {
	Result r;
	Ref<PackedScene> scene = ResourceLoader::load(p_scene, "PackedScene");
	if (scene.is_null()) {
		r.error = ERR_FILE_CANT_OPEN;
		return r;
	}
	Node *root = scene->instantiate();
	if (!root) {
		r.error = ERR_CANT_CREATE;
		return r;
	}
	const String stem = css_ident(p_options.name.is_empty() ? p_scene.get_file().get_basename() : p_options.name);
	const Error dir_err = DirAccess::make_dir_recursive_absolute(p_folder);
	if (dir_err != OK && dir_err != ERR_ALREADY_EXISTS) {
		memdelete(root);
		r.error = dir_err;
		return r;
	}

	// The scene was never in a tree, so its controls have not been told which theme they use: tell them, so that the sizes they work out
	// (a title with a type variation) are those of the look.
	refresh_themes(root);
	HashMap<Control *, Size2> measured_sizes;
	measure_minimums(root, measured_sizes);

	Converter conv;
	conv.options = p_options;
	conv.result = &r;
	conv.root = root;
	conv.scene_path = p_scene;
	conv.measured = measured_sizes;

	conv.looks.setup(p_folder, stem);

	// Signals.
	Ref<SceneState> state = scene->get_state();
	for (int i = 0; i < state->get_connection_count(); i++) {
		SignalWire c;
		c.signal = String(state->get_connection_signal(i));
		c.method = String(state->get_connection_method(i));
		String source = String(state->get_connection_source(i));
		String target = String(state->get_connection_target(i));
		if (source.is_empty()) {
			source = ".";
		}
		c.target = target.is_empty() ? String(".") : target;
		conv.connections[source].push_back(c);
	}

	// The page's body.
	if (Object::cast_to<Control>(root)) {
		conv.emit(root, Flowing(), 0);
	} else {
		r.node_count++;
		conv.html += "\t<!-- " + comment_safe(root->get_class() + " \"" + String(root->get_name()) + "\" is not a Control: its Controls are placed against the view") + " -->\n";
		for (int i = 0; i < root->get_child_count(false); i++) {
			conv.emit(root->get_child(i, false), Flowing(), 0);
		}
	}

	// The looks.
	String theme_link;
	if (p_options.include_theme && conv.looks.has_looks()) {
		r.theme_path = p_folder.path_join(stem + "_theme.css");
		if (!write_text(r.theme_path, conv.looks.sheet(p_scene))) {
			Note n;
			n.text = "the theme sheet could not be written";
			r.unsupported.push_back(n);
			r.theme_path = String();
		} else {
			r.files.push_back(r.theme_path);
			for (const String &f : conv.looks.files) {
				r.files.push_back(f);
			}
			theme_link = "\t<link rel=\"stylesheet\" href=\"" + stem + "_theme.css\">\n";
		}
	}
	conv.html = conv.looks.finish_html(conv.html);
	for (const String &problem : conv.looks.problems) {
		Note n;
		n.text = problem;
		r.notes.push_back(n);
	}

	// The files.
	r.html_path = p_folder.path_join(stem + ".html");
	r.css_path = p_folder.path_join(stem + ".css");
	r.html = "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n\t<meta charset=\"utf-8\">\n\t<title>" + text_escape(p_scene.get_file().get_basename()) + "</title>\n" + theme_link + "\t<link rel=\"stylesheet\" href=\"" + stem + ".css\">\n</head>\n<body>\n\t<!-- Made from " + comment_safe(p_scene) + " by the scene converter. -->\n" + conv.html + "</body>\n</html>\n";
	r.css = "/* " + p_scene.get_file() + " as a page: one rule per node, by its id. Anchors and offsets are calc() of the parent's size, containers are flex and\n   grid (see the scene converter's notes in the HTML UI agent guide). */\n*, *::before, *::after { box-sizing: border-box; }\nhtml, body { margin: 0; width: 100%; height: 100%; }\nbody { position: relative; overflow: hidden; }\n\n" + conv.css;
	if (!write_text(r.html_path, r.html) || !write_text(r.css_path, r.css)) {
		memdelete(root);
		r.error = ERR_FILE_CANT_WRITE;
		return r;
	}
	r.files.push_back(r.html_path);
	r.files.push_back(r.css_path);

	if (p_options.script_stub) {
		r.script_path = p_folder.path_join(stem + ".gd");
		String gd = "extends HtmlView\n## The page of " + p_scene + ", made by the scene converter. Put the scene's script here: the handlers below are the scene's signal connections.\n\n\nfunc _init() -> void:\n";
		if (r.html_path.begins_with("res://")) {
			gd += "\tdocument = preload(\"" + r.html_path + "\")\n";
		} else {
			gd += "\tdocument = load(\"" + r.html_path + "\")\n";
		}
		for (const String &method : conv.stub_order) {
			gd += "\n\n";
			for (const String &d : conv.stub_methods[method]) {
				gd += "# " + d + "\n";
			}
			gd += "func " + method + "(_event: HtmlEvent) -> void:\n\tpass\n";
		}
		if (!write_text(r.script_path, gd)) {
			memdelete(root);
			r.error = ERR_FILE_CANT_WRITE;
			return r;
		}
		r.script = gd;
		r.files.push_back(r.script_path);
	}
	memdelete(root);
	return r;
}

String HtmlSceneConverter::Result::summary() const {
	String s = vformat("%d nodes, %d turned into an element of their own kind, %d things with no equivalent, %d approximations.", node_count, mapped_count, unsupported.size(), notes.size());
	for (const Note &n : unsupported) {
		s += "\n  not converted: " + (n.node.is_empty() ? String() : n.node + ": ") + n.text;
	}
	for (const Note &n : notes) {
		s += "\n  approximate: " + (n.node.is_empty() ? String() : n.node + ": ") + n.text;
	}
	return s;
}

// ---- Scripts and the command line ----

static Array _notes_to_array(const Vector<HtmlSceneConverter::Note> &p_notes) {
	Array a;
	for (const HtmlSceneConverter::Note &n : p_notes) {
		Dictionary d;
		d["node"] = n.node;
		d["text"] = n.text;
		a.push_back(d);
	}
	return a;
}

Dictionary HtmlSceneConverter::_convert_scene_bind(const String &p_scene, const String &p_folder, const Dictionary &p_options) {
	Options o;
	if (p_options.has("name")) {
		o.name = p_options["name"];
	}
	if (p_options.has("include_theme")) {
		o.include_theme = p_options["include_theme"];
	}
	if (p_options.has("script_stub")) {
		o.script_stub = p_options["script_stub"];
	}
	const Result r = convert(p_scene, p_folder, o);
	Dictionary d;
	d["error"] = (int)r.error;
	d["html_path"] = r.html_path;
	d["css_path"] = r.css_path;
	d["script_path"] = r.script_path;
	d["theme_path"] = r.theme_path;
	PackedStringArray files;
	for (const String &f : r.files) {
		files.push_back(f);
	}
	d["files"] = files;
	d["unsupported"] = _notes_to_array(r.unsupported);
	d["notes"] = _notes_to_array(r.notes);
	d["node_count"] = r.node_count;
	d["mapped_count"] = r.mapped_count;
	d["summary"] = r.summary();
	return d;
}

String HtmlSceneConverter::_bbcode_to_html_bind(const String &p_bbcode) {
	return bbcode_to_html(p_bbcode);
}

void HtmlSceneConverter::_bind_methods() {
	ClassDB::bind_static_method("HtmlSceneConverter", D_METHOD("convert_scene", "scene", "folder", "options"), &HtmlSceneConverter::_convert_scene_bind, DEFVAL(Dictionary()));
	ClassDB::bind_static_method("HtmlSceneConverter", D_METHOD("bbcode_to_html", "bbcode"), &HtmlSceneConverter::_bbcode_to_html_bind);
}

const char *HtmlSceneConverter::get_cli_help() {
	return "Converts a scene of Controls (.tscn) into a page, a style sheet and a script stub in the folder (the files' names come from the scene), and\n"
		   "prints what could not be converted. A theme sheet of the types the scene uses is written beside them (add --no-theme to leave it out).";
}

int HtmlSceneConverter::run_cli(const List<String> &p_args) {
	String in;
	String out;
	Options options;
	for (const List<String>::Element *E = p_args.front(); E; E = E->next()) {
		if (E->get() == "--scene-to-html") {
			if (!E->next() || !E->next()->next()) {
				break;
			}
			in = E->next()->get();
			out = E->next()->next()->get();
		} else if (E->get() == "--no-theme") {
			options.include_theme = false;
		}
	}
	if (in.is_empty() || out.is_empty() || in.begins_with("-") || out.begins_with("-")) {
		OS::get_singleton()->print("--scene-to-html needs the scene to read and the folder to write.\n");
		return 2;
	}
	const String scene = (in.is_absolute_path() || in.begins_with("res://") || in.begins_with("user://")) ? in : OS::get_singleton()->get_cwd().path_join(in);
	const String folder = (out.is_absolute_path() || out.begins_with("res://") || out.begins_with("user://")) ? out : OS::get_singleton()->get_cwd().path_join(out);
	const Result result = convert(scene, folder, options);
	if (result.error != OK) {
		OS::get_singleton()->print("Could not convert %s (error %d).\n", scene.utf8().get_data(), (int)result.error);
		return 1;
	}
	for (const String &f : result.files) {
		OS::get_singleton()->print("Wrote %s\n", f.utf8().get_data());
	}
	OS::get_singleton()->print("%s\n", result.summary().utf8().get_data());
	return 0;
}
