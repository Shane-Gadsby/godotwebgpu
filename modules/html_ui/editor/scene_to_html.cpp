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

#include "theme_to_stylesheet.h"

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
#include "scene/gui/color_rect.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/link_button.h"
#include "scene/gui/margin_container.h"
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
#include "scene/gui/text_edit.h"
#include "scene/gui/texture_rect.h"
#include "scene/resources/packed_scene.h"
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
	Vector<Ref<Theme>> themes;
	Ref<Theme> reduced;
	HashSet<String> used_types; // Theme types the scene uses.
	HashMap<String, String> variation_base; // Variation name to its base type, for the types the nodes name.
	HashMap<String, Vector<String>> stub_methods; // method -> descriptions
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

	static bool is_visual_type(const String &p_class) {
		static const char *types[] = { "Label", "Button", "LinkButton", "CheckBox", "CheckButton", "LineEdit", "TextEdit", "OptionButton", "HSlider", "VSlider", "ProgressBar", "Panel", "PanelContainer", "RichTextLabel", "HSeparator", "VSeparator", nullptr };
		for (int i = 0; types[i]; i++) {
			if (p_class == types[i]) {
				return true;
			}
		}
		return false;
	}

	Vector<String> type_chain(Control *p_control) const {
		Vector<String> chain;
		const String variation = p_control->get_theme_type_variation();
		if (!variation.is_empty()) {
			chain.push_back(variation);
		}
		for (StringName k = p_control->get_class_name(); k != StringName(); k = ClassDB::get_parent_class(k)) {
			chain.push_back(String(k));
		}
		return chain;
	}

	// An item the theme itself has: Theme::has_theme_item says yes to a font or a font size the theme only has as its default.
	static bool theme_has_item(const Ref<Theme> &p_theme, Theme::DataType p_kind, const String &p_name, const String &p_type) {
		if (p_kind == Theme::DATA_TYPE_FONT) {
			return p_theme->has_font_no_default(p_name, p_type);
		}
		if (p_kind == Theme::DATA_TYPE_FONT_SIZE) {
			return p_theme->has_font_size_no_default(p_name, p_type);
		}
		if (!p_theme->has_theme_item(p_kind, p_name, p_type)) {
			return false;
		}
		if (p_kind == Theme::DATA_TYPE_ICON || p_kind == Theme::DATA_TYPE_STYLEBOX) {
			return p_theme->get_theme_item(p_kind, p_name, p_type).get_type() == Variant::OBJECT && p_theme->get_theme_item(p_kind, p_name, p_type).operator Object *() != nullptr;
		}
		return true;
	}

	Variant lookup_item(Control *p_control, Theme::DataType p_kind, const String &p_name) const {
		const Vector<String> chain = type_chain(p_control);
		for (const Ref<Theme> &theme : themes) {
			for (const String &type : chain) {
				if (theme_has_item(theme, p_kind, p_name, type)) {
					return theme->get_theme_item(p_kind, p_name, type);
				}
			}
		}
		return Variant();
	}

	int get_constant(Control *p_control, const String &p_name, int p_fallback) const {
		if (p_control->has_theme_constant_override(p_name)) {
			return p_control->get_theme_constant(p_name);
		}
		const Variant v = lookup_item(p_control, Theme::DATA_TYPE_CONSTANT, p_name);
		return v.get_type() == Variant::NIL ? p_fallback : (int)v;
	}

	// The items of the types the scene uses, from the scene's theme, the project's and the default, in the order the engine reads them,
	// as one Theme of the types themselves.
	void flatten_type(const String &p_type, const String &p_into) {
		Vector<String> chain;
		for (StringName k = p_type; k != StringName(); k = ClassDB::get_parent_class(k)) {
			chain.push_back(String(k));
		}
		for (const Ref<Theme> &theme : themes) {
			for (const String &type : chain) {
				for (int kind = 0; kind < Theme::DATA_TYPE_MAX; kind++) {
					if (kind == Theme::DATA_TYPE_ICON) {
						continue; // A page draws no theme icon, and saving the default theme's ones as files is no use to it.
					}
					List<StringName> names;
					theme->get_theme_item_list((Theme::DataType)kind, type, &names);
					for (const StringName &name : names) {
						if (theme_has_item(theme, (Theme::DataType)kind, name, type) && !reduced->has_theme_item((Theme::DataType)kind, name, p_into)) {
							reduced->set_theme_item((Theme::DataType)kind, name, p_into, theme->get_theme_item((Theme::DataType)kind, name, type));
						}
					}
				}
			}
		}
	}

	// A node's own theme overrides as a type variation of its type (so the sheet has one rule for them), "" when it has none.
	String override_variation(Control *p_control, const String &p_id, const String &p_type) {
		static const struct {
			const char *prefix;
			Theme::DataType kind;
		} kinds[] = {
			{ "theme_override_colors/", Theme::DATA_TYPE_COLOR },
			{ "theme_override_constants/", Theme::DATA_TYPE_CONSTANT },
			{ "theme_override_fonts/", Theme::DATA_TYPE_FONT },
			{ "theme_override_font_sizes/", Theme::DATA_TYPE_FONT_SIZE },
			{ "theme_override_styles/", Theme::DATA_TYPE_STYLEBOX },
		};
		const String variation = p_id.replace("-", "_") + "_style";
		bool any = false;
		List<PropertyInfo> props;
		p_control->get_property_list(&props);
		for (const PropertyInfo &pi : props) {
			for (const auto &k : kinds) {
				if (!pi.name.begins_with(k.prefix)) {
					continue;
				}
				const String name = pi.name.substr(String(k.prefix).length());
				bool has = false;
				switch (k.kind) {
					case Theme::DATA_TYPE_COLOR:
						has = p_control->has_theme_color_override(name);
						break;
					case Theme::DATA_TYPE_CONSTANT:
						has = p_control->has_theme_constant_override(name);
						break;
					case Theme::DATA_TYPE_FONT:
						has = p_control->has_theme_font_override(name);
						break;
					case Theme::DATA_TYPE_FONT_SIZE:
						has = p_control->has_theme_font_size_override(name);
						break;
					case Theme::DATA_TYPE_ICON:
						has = p_control->has_theme_icon_override(name);
						break;
					case Theme::DATA_TYPE_STYLEBOX:
						has = p_control->has_theme_stylebox_override(name);
						break;
					default:
						break;
				}
				// Layout reads these itself; they are not a look.
				if (has && k.kind == Theme::DATA_TYPE_CONSTANT && (name == "separation" || name == "h_separation" || name == "v_separation" || name.begins_with("margin_"))) {
					has = false;
				}
				if (!has) {
					continue;
				}
				if (!any) {
					reduced->set_type_variation(variation, p_type);
					any = true;
				}
				reduced->set_theme_item(k.kind, name, variation, p_control->get(pi.name));
			}
		}
		return any ? variation : String();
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

	void absolute_decls(Control *p_control, Vector<String> &r_decls) const {
		const double al = p_control->get_anchor(SIDE_LEFT);
		const double at = p_control->get_anchor(SIDE_TOP);
		const double ar = p_control->get_anchor(SIDE_RIGHT);
		const double ab = p_control->get_anchor(SIDE_BOTTOM);
		const double ol = p_control->get_offset(SIDE_LEFT);
		const double ot = p_control->get_offset(SIDE_TOP);
		const double orr = p_control->get_offset(SIDE_RIGHT);
		const double ob = p_control->get_offset(SIDE_BOTTOM);
		r_decls.push_back("position: absolute");
		r_decls.push_back("left: " + share_expr(al, ol));
		r_decls.push_back("top: " + share_expr(at, ot));
		r_decls.push_back("width: " + share_expr(ar - al, orr - ol));
		r_decls.push_back("height: " + share_expr(ab - at, ob - ot));
	}

	void child_decls(Control *p_control, const Flowing &p_parent, Vector<String> &r_decls) {
		const int h = p_control->get_h_size_flags();
		const int v = p_control->get_v_size_flags();
		switch (p_parent.flow) {
			case FLOW_ABSOLUTE:
				absolute_decls(p_control, r_decls);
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
			} break;
			case FLOW_GRID: {
				const String a = grid_align(v);
				const String b = grid_align(h);
				if (a != "stretch") {
					r_decls.push_back("align-self: " + a);
				}
				if (b != "stretch") {
					r_decls.push_back("justify-self: " + b);
				}
			} break;
			case FLOW_STACK: {
				r_decls.push_back("grid-area: 1 / 1");
				const String a = grid_align(v);
				const String b = grid_align(h);
				if (a != "stretch") {
					r_decls.push_back("align-self: " + a);
				}
				if (b != "stretch") {
					r_decls.push_back("justify-self: " + b);
				}
			} break;
			case FLOW_CENTER:
				break;
			case FLOW_SCROLL:
				if (h & Control::SIZE_FILL) {
					r_decls.push_back("min-width: 100%");
				}
				if (v & Control::SIZE_FILL) {
					r_decls.push_back("min-height: 100%");
				}
				break;
		}
		const Size2 min_size = p_control->get_custom_minimum_size();
		if (min_size.x > 0) {
			r_decls.push_back("min-width: " + px(min_size.x));
		}
		if (min_size.y > 0) {
			r_decls.push_back("min-height: " + px(min_size.y));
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
		} else if (Object::cast_to<Container>(p_control) && !Object::cast_to<ScrollContainer>(p_control)) {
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
			} else if (k == "LinkButton") {
				LinkButton *l = Object::cast_to<LinkButton>(p_control);
				e.tag = "a";
				e.attrs += " href=\"" + attr_escape(l->get_uri().is_empty() ? String("#") : l->get_uri()) + "\"";
				e.inner = text_escape(l->get_text());
				e.inner_is_text = true;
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
			e.inner = "<input type=\"checkbox\" id=\"" + p_id + "_input\"" + String(b->is_pressed() ? " checked" : "") + String(b->is_disabled() ? " disabled" : "") + "> " + text_escape(b->get_text());
			e.inner_is_text = true;
			e.handler_on = "input";
			r_decls.push_back("display: flex");
			r_decls.push_back("align-items: center");
			if (k == "CheckButton") {
				approximate(p_control, "a CheckButton is drawn as a check box");
			}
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
		} else if (k == "SpinBox") {
			SpinBox *s = Object::cast_to<SpinBox>(p_control);
			e.tag = "input";
			e.is_void = true;
			e.attrs += " type=\"number\" min=\"" + fmt(s->get_min()) + "\" max=\"" + fmt(s->get_max()) + "\" step=\"" + fmt(s->get_step()) + "\" value=\"" + fmt(s->get_value()) + "\"";
			if (!s->is_editable()) {
				e.attrs += " readonly";
			}
			if (!s->get_prefix().is_empty() || !s->get_suffix().is_empty()) {
				unsupported(p_control, "the prefix and suffix are not shown");
			}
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
		} else if (k == "ProgressBar") {
			ProgressBar *p = Object::cast_to<ProgressBar>(p_control);
			e.tag = "progress";
			e.attrs += " max=\"" + fmt(p->get_max() - p->get_min()) + "\" value=\"" + fmt(p->get_value() - p->get_min()) + "\"";
			e.inner_is_text = true;
			if (p->is_percentage_shown()) {
				approximate(p_control, "the percentage text is not shown");
			}
			if (p->get_fill_mode() != ProgressBar::FILL_BEGIN_TO_END) {
				unsupported(p_control, "fill_mode other than left to right");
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
		} else if (k == "Control" || k == "Panel" || k == "PanelContainer" || k == "MarginContainer" || k == "CenterContainer" || k == "ScrollContainer" || k == "HBoxContainer" || k == "VBoxContainer" || k == "BoxContainer" || k == "GridContainer" || k == "HFlowContainer" || k == "VFlowContainer" || k == "FlowContainer") {
			// A box.
		} else {
			e.mapped = false;
		}
		return e;
	}

	// ---- Emission ----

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

		// The theme: a class per type, a class for the type variation and one for the overrides.
		String classes = klass;
		if (is_visual_type(klass)) {
			used_types.insert(klass);
			const String variation = c->get_theme_type_variation();
			if (!variation.is_empty()) {
				classes += " " + css_ident(variation);
				variation_base[variation] = klass;
			}
			const String ov = override_variation(c, id, klass);
			if (!ov.is_empty()) {
				classes += " " + css_ident(ov);
			}
		} else if (c->get_theme_type_variation() != StringName()) {
			approximate(p_node, "theme_type_variation is only mapped on the nodes that draw a look (label, button, panel, ...)");
		}
		// Overrides on a node that has no look of its own (a container's separation, a margin) were read by the layout above.

		if (c->get_theme().is_valid() && p_node != root) {
			unsupported(p_node, "a Theme set below the scene's root is not applied to this branch");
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
		if (extra_attrs.contains("data-flat")) {
			css += "#" + id + "[data-flat]:not(:hover):not(:active) { background: transparent; border-color: transparent; }\n";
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
				for (int i = 0; i < c->get_child_count(false); i++) {
					emit(c->get_child(i, false), child_flow, p_depth + 1);
				}
				html += indent;
			}
			html += "</" + el.tag + ">\n";
			return;
		}
		html += "\n";
		for (int i = 0; i < c->get_child_count(false); i++) {
			emit(c->get_child(i, false), child_flow, p_depth + 1);
		}
		html += indent + "</" + el.tag + ">\n";
	}
};

} // namespace

// ---- The theme sheet ----

namespace {

bool is_ident_char(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || (p_c >= '0' && p_c <= '9') || p_c == '_' || p_c == '-';
}

// What the exporter writes for a theme type is, per item, either a rule of states (`LineEdit:focus { ... }`) or one rule per item
// (`Button[item="hover"] { ... }`, the form that always reads back exact). A page has no items, so each item becomes the state of the
// element's class that the item is drawn in, and the items that are no look of the element (icons, constants, outlines) are left out.
struct ItemState {
	const char *item;
	const char *selector; // Appended to the class; "-" for an item the page has no use for.
};

const ItemState item_states[] = {
	{ "normal", "" },
	{ "panel", "" },
	{ "background", "" },
	{ "hover", ":hover" },
	{ "pressed", ":active" },
	{ "hover_pressed", ":hover:active" },
	{ "disabled", ":disabled" },
	{ "focus", ":focus-visible" },
	{ "read_only", ":read-only" },
	{ "font_color", "" },
	{ "font_hover_color", ":hover" },
	{ "font_pressed_color", ":active" },
	{ "font_hover_pressed_color", ":hover:active" },
	{ "font_disabled_color", ":disabled" },
	{ "font_focus_color", ":focus-visible" },
	{ "font_uneditable_color", ":read-only" },
	{ "font_placeholder_color", "::placeholder" },
	{ "default_color", "" },
	{ "font_size", "" },
	{ "normal_font_size", "" },
	{ "font", "" },
	{ nullptr, nullptr }
};

String strip_decl(const String &p_decl) {
	return p_decl.strip_edges();
}

// The declarations of a rule body that a page can use: the custom properties the importer reads (`--x`) go, and a box whose center is
// not drawn (a focus ring) loses its background.
Vector<String> page_declarations(const String &p_body) {
	Vector<String> decls;
	const Vector<String> parts = p_body.split(";", false);
	bool no_center = false;
	for (const String &part : parts) {
		const String d = strip_decl(part);
		if (d.begins_with("--godot-draw-center") && d.contains("false")) {
			no_center = true;
		}
	}
	for (const String &part : parts) {
		const String d = strip_decl(part);
		if (d.is_empty() || d.begins_with("--") || d.begins_with("/*")) {
			continue;
		}
		if (no_center && d.begins_with("background")) {
			continue;
		}
		decls.push_back(d);
	}
	return decls;
}

// The Theme sheet the exporter wrote, as rules of a page: `Button[item="hover"]` is `.Button:hover`.
String theme_sheet_to_page_css(const String &p_css, const HashSet<String> &p_types) {
	String out;
	const int n = p_css.length();
	int i = 0;
	while (i < n) {
		// Whitespace and comments between rules go on as they are.
		if (p_css[i] == ' ' || p_css[i] == '\t' || p_css[i] == '\n' || p_css[i] == '\r') {
			out += String::chr(p_css[i]);
			i++;
			continue;
		}
		if (p_css[i] == '/' && i + 1 < n && p_css[i + 1] == '*') {
			int e = p_css.find("*/", i + 2);
			e = e == -1 ? n : e + 2;
			out += p_css.substr(i, e - i);
			i = e;
			continue;
		}
		// A rule: the prelude up to `{`, the body up to the matching `}`.
		int open = i;
		char32_t quote = 0;
		while (open < n && (quote || p_css[open] != '{')) {
			if (quote) {
				if (p_css[open] == quote) {
					quote = 0;
				}
			} else if (p_css[open] == '"' || p_css[open] == '\'') {
				quote = p_css[open];
			}
			open++;
		}
		if (open >= n) {
			out += p_css.substr(i);
			break;
		}
		int close = open + 1;
		int depth = 1;
		while (close < n && depth > 0) {
			if (quote) {
				if (p_css[close] == quote) {
					quote = 0;
				}
			} else if (p_css[close] == '"' || p_css[close] == '\'') {
				quote = p_css[close];
			} else if (p_css[close] == '{') {
				depth++;
			} else if (p_css[close] == '}') {
				depth--;
			}
			close++;
		}
		const String selector = p_css.substr(i, open - i).strip_edges();
		const String body = p_css.substr(open + 1, close - open - 2);
		i = close;
		if (selector.begins_with("@") || selector.begins_with(":") || selector.contains(",")) {
			out += selector + " {" + body + "}";
			continue;
		}
		// The type, an optional variation class, then `[item="x"]` or a state.
		int e = 0;
		while (e < selector.length() && is_ident_char(selector[e])) {
			e++;
		}
		const String type = selector.substr(0, e);
		if (e == 0 || !p_types.has(type.to_lower())) {
			continue; // A type the scene does not use (a base class the exporter wrote on its own).
		}
		String variation;
		if (e < selector.length() && selector[e] == '.') {
			int v = e + 1;
			while (v < selector.length() && is_ident_char(selector[v])) {
				v++;
			}
			variation = selector.substr(e, v - e);
			e = v;
		}
		const String rest = selector.substr(e);
		String suffix = rest;
		if (rest.begins_with("[item=\"")) {
			const int q = rest.find("\"]", 7);
			const String item = rest.substr(7, q == -1 ? 0 : q - 7);
			bool found = false;
			for (int k = 0; item_states[k].item; k++) {
				if (item == item_states[k].item) {
					suffix = item_states[k].selector;
					found = true;
					break;
				}
			}
			if (!found) {
				continue;
			}
		} else if (rest.contains("-godot-")) {
			continue; // A state a page has no name for.
		}
		const Vector<String> decls = page_declarations(body);
		if (decls.is_empty()) {
			continue;
		}
		out += "." + type + variation + suffix + " {\n";
		for (const String &d : decls) {
			out += "\t" + d + ";\n";
		}
		out += "}";
	}
	return out;
}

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

	Converter conv;
	conv.options = p_options;
	conv.result = &r;
	conv.root = root;
	conv.scene_path = p_scene;
	conv.reduced.instantiate();

	// Where the theme items come from, nearest first.
	if (Control *rc = Object::cast_to<Control>(root)) {
		if (rc->get_theme().is_valid()) {
			conv.themes.push_back(rc->get_theme());
		}
	}
	if (ThemeDB::get_singleton()->get_project_theme().is_valid()) {
		conv.themes.push_back(ThemeDB::get_singleton()->get_project_theme());
	}
	if (p_options.default_theme && ThemeDB::get_singleton()->get_default_theme().is_valid()) {
		conv.themes.push_back(ThemeDB::get_singleton()->get_default_theme());
	}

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

	// The theme.
	String theme_link;
	if (p_options.include_theme && !conv.used_types.is_empty()) {
		for (const String &type : conv.used_types) {
			conv.flatten_type(type, type);
		}
		for (const KeyValue<String, String> &kv : conv.variation_base) {
			conv.reduced->set_type_variation(kv.key, kv.value);
			for (const Ref<Theme> &theme : conv.themes) {
				for (int kind = 0; kind < Theme::DATA_TYPE_MAX; kind++) {
					if (kind == Theme::DATA_TYPE_ICON) {
						continue;
					}
					List<StringName> names;
					theme->get_theme_item_list((Theme::DataType)kind, kv.key, &names);
					for (const StringName &name : names) {
						if (Converter::theme_has_item(theme, (Theme::DataType)kind, name, kv.key) && !conv.reduced->has_theme_item((Theme::DataType)kind, name, kv.key)) {
							conv.reduced->set_theme_item((Theme::DataType)kind, name, kv.key, theme->get_theme_item((Theme::DataType)kind, name, kv.key));
						}
					}
				}
			}
		}
		r.theme_path = p_folder.path_join(stem + "_theme.css");
		const HtmlUI::ThemeToStylesheet::Result theme_result = HtmlUI::ThemeToStylesheet::convert(conv.reduced, r.theme_path);
		if (theme_result.error != OK) {
			Note n;
			n.text = "the theme sheet could not be written (error " + itos((int)theme_result.error) + ")";
			r.unsupported.push_back(n);
			r.theme_path = String();
		} else {
			HashSet<String> lower_types;
			for (const String &type : conv.used_types) {
				lower_types.insert(type.to_lower());
			}
			String text = theme_sheet_to_page_css(theme_result.css, lower_types);
			text = "/* The theme of " + p_scene + " for the types the scene uses, as classes: <button class=\"Button\"> is a Button. Made by the scene converter\n   from ThemeToStylesheet's sheet (each item is the state of its type's class), so it is a page's sheet and not a Theme's stylesheet. */\n" + text;
			write_text(r.theme_path, text);
			r.files.push_back(r.theme_path);
			for (const String &f : theme_result.files) {
				r.files.push_back(f);
			}
			for (const HtmlUI::ThemeToStylesheet::Note &note : theme_result.unsupported) {
				Note n;
				n.node = "";
				n.text = "theme " + note.theme_type + (note.item.is_empty() ? String() : "/" + note.item) + ": " + note.text;
				r.notes.push_back(n);
			}
			theme_link = "\t<link rel=\"stylesheet\" href=\"" + stem + "_theme.css\">\n";
		}
	}

	// The files.
	r.html_path = p_folder.path_join(stem + ".html");
	r.css_path = p_folder.path_join(stem + ".css");
	r.html = "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n\t<meta charset=\"utf-8\">\n\t<title>" + text_escape(p_scene.get_file().get_basename()) + "</title>\n" + theme_link + "\t<link rel=\"stylesheet\" href=\"" + stem + ".css\">\n</head>\n<body>\n\t<!-- Made from " + comment_safe(p_scene) + " by the scene converter. -->\n" + conv.html + "</body>\n</html>\n";
	r.css = "/* " + p_scene.get_file() + " as a page: one rule per node, by its id. Anchors and offsets are calc() of the parent's size, containers are flex and\n   grid (see the scene converter's notes in the HTML UI agent guide). */\nhtml, body { margin: 0; width: 100%; height: 100%; }\nbody { position: relative; overflow: hidden; }\n\n" + conv.css;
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
	if (p_options.has("default_theme")) {
		o.default_theme = p_options["default_theme"];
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
