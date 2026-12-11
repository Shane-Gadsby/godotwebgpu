/**************************************************************************/
/*  standin_pipeline.cpp                                                  */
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

// STAND-IN until the style package lands (parse, flow and flexgrid have). THE WHOLE FILE IS DELETED AT MERGE.
//
// It exists so the view package links and its tests run: a trivial Dom, a tag-only HTML parser, a handful of CSS properties
// read from the `style` attribute, a layout that stacks blocks vertically, and the tiny part of selector matching the script
// API needs. Nothing outside this file may depend on how any of it behaves; the real packages replace every symbol here.

#include "../layout/layout_tree.h"
#include "../style/style_engine.h"

namespace HtmlUI {

// =====================================================================================================================
// Computed style helpers and the style engine (style package)

float ComputedStyle::computed_line_height() const {
	return line_height.kind == LineHeight::LENGTH ? line_height.value : font_size * (line_height.kind == LineHeight::NUMBER ? line_height.value : 1.2f);
}

const ComputedStyle *StyleResult::get(const Dom &p_dom, NodeId p_node) const {
	while (p_node != INVALID_NODE && p_dom.get(p_node).type != NODE_ELEMENT) {
		p_node = p_dom.get(p_node).parent;
	}
	if (p_node == INVALID_NODE) {
		return nullptr;
	}
	const int32_t idx = p_dom.get(p_node).style_index;
	return idx >= 0 && idx < styles.size() ? &styles[idx] : nullptr;
}

const ComputedStyle *StyleResult::get_pseudo(NodeId p_element, PseudoElement p_which) const {
	return nullptr;
}

struct StyleEngine::Impl {
	bool ua = true;
	MediaEnvironment env;
};

StyleEngine::StyleEngine() {
	impl = memnew(Impl);
}

StyleEngine::~StyleEngine() {
	memdelete(impl);
}

void StyleEngine::set_user_agent_sheet_enabled(bool p_enabled) {
	impl->ua = p_enabled;
}

void StyleEngine::set_sheets(const Vector<StyleSheetEntry> &p_sheets) {}

void StyleEngine::set_environment(const MediaEnvironment &p_env) {
	impl->env = p_env;
}

static String tokens_text(const CssTokenList &p_tokens) {
	String out;
	for (const CssToken &t : p_tokens) {
		String piece;
		switch (t.type) {
			case CSS_TOKEN_WHITESPACE:
				continue;
			case CSS_TOKEN_NUMBER:
				piece = rtos(t.number);
				break;
			case CSS_TOKEN_PERCENTAGE:
				piece = rtos(t.number) + "%";
				break;
			case CSS_TOKEN_DIMENSION:
				piece = rtos(t.number) + t.value;
				break;
			case CSS_TOKEN_HASH:
				piece = "#" + t.value;
				break;
			default:
				piece = t.value;
				break;
		}
		out += (out.is_empty() ? "" : " ") + piece;
	}
	return out;
}

static Length parse_length(const String &p_text) {
	const String t = p_text.strip_edges();
	if (t == "auto") {
		return Length::make(Length::AUTO);
	}
	if (t.ends_with("%")) {
		return Length::make_percent(t.to_float());
	}
	return Length::make_px(t.to_float());
}

static void apply_declaration(ComputedStyle &r_style, const String &p_name, const String &p_value) {
	const String v = p_value.strip_edges();
	if (p_name == "display") {
		r_style.display = v == "none" ? DISPLAY_NONE : (v == "inline" ? DISPLAY_INLINE : (v == "flex" ? DISPLAY_FLEX : (v == "inline-block" ? DISPLAY_INLINE_BLOCK : DISPLAY_BLOCK)));
	} else if (p_name == "color") {
		r_style.color = Color::from_string(v, r_style.color);
	} else if (p_name == "background-color" || p_name == "background") {
		r_style.background_color = Color::from_string(v, r_style.background_color);
	} else if (p_name == "width") {
		r_style.width = parse_length(v);
	} else if (p_name == "height") {
		r_style.height = parse_length(v);
	} else if (p_name == "margin") {
		for (int i = 0; i < 4; i++) {
			r_style.margin[i] = parse_length(v);
		}
	} else if (p_name == "padding") {
		for (int i = 0; i < 4; i++) {
			r_style.padding[i] = parse_length(v);
		}
	} else if (p_name == "overflow" || p_name == "overflow-y" || p_name == "overflow-x") {
		const Overflow o = v == "hidden" ? OVERFLOW_HIDDEN : (v == "scroll" ? OVERFLOW_SCROLL : (v == "auto" ? OVERFLOW_AUTO : OVERFLOW_VISIBLE));
		if (p_name != "overflow-y") {
			r_style.overflow_x = o;
		}
		if (p_name != "overflow-x") {
			r_style.overflow_y = o;
		}
	} else if (p_name == "position") {
		r_style.position = v == "absolute" ? POSITION_ABSOLUTE : (v == "relative" ? POSITION_RELATIVE : (v == "fixed" ? POSITION_FIXED : POSITION_STATIC));
	} else if (p_name == "z-index") {
		r_style.z_index = v.to_int();
		r_style.z_index_auto = v == "auto";
	} else if (p_name == "opacity") {
		r_style.opacity = v.to_float();
	} else if (p_name == "visibility") {
		r_style.visibility = v == "hidden" ? VISIBILITY_HIDDEN : VISIBILITY_VISIBLE;
	} else if (p_name == "cursor") {
		r_style.cursor = v == "pointer" ? 5 : (v == "text" ? 10 : (v == "wait" ? 7 : (v == "default" ? 1 : 0)));
	} else if (p_name == "font-size") {
		r_style.font_size = v.to_float();
	} else if (p_name == "border") {
		const Vector<String> parts = v.split(" ", false);
		for (int i = 0; i < 4; i++) {
			r_style.border_width[i] = parts.size() > 0 ? parts[0].to_float() : 0.0f;
			r_style.border_style[i] = BORDER_SOLID;
			if (parts.size() > 2) {
				r_style.border_color[i] = Color::from_string(parts[2], Color());
			}
		}
	}
}

bool StyleEngine::update(Dom &p_dom, StyleResult &r_result, bool p_full) {
	// Recompute everything every time: this is a stand-in.
	r_result.styles.clear();
	r_result.pseudo_styles.clear();
	int count = 0;
	for (uint32_t i = 0; i < p_dom.size(); i++) {
		if (p_dom.is_alive(i) && p_dom.get(i).type == NODE_ELEMENT) {
			count++;
		}
	}
	r_result.styles.resize(count);
	int next = 0;
	for (NodeId n = p_dom.next_in_tree_order(0, 0); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, 0)) {
		Node &node = p_dom.get_mut(n);
		if (node.type != NODE_ELEMENT) {
			continue;
		}
		node.style_index = next;
		ComputedStyle &st = r_result.styles.write[next++];
		const ComputedStyle *parent = node.parent != INVALID_NODE && p_dom.get(node.parent).type == NODE_ELEMENT ? &r_result.styles[p_dom.get(node.parent).style_index] : nullptr;
		if (parent) {
			st.color = parent->color;
			st.font_size = parent->font_size;
			st.cursor = parent->cursor;
			st.visibility = parent->visibility;
			st.font_family = parent->font_family;
		}
		const String tag = String(node.tag);
		if (tag == "head" || tag == "style" || tag == "script" || tag == "title" || tag == "meta" || tag == "link") {
			st.display = DISPLAY_NONE;
		} else if (tag == "span" || tag == "a" || tag == "b" || tag == "i" || tag == "em" || tag == "strong") {
			st.display = DISPLAY_INLINE;
		} else {
			st.display = DISPLAY_BLOCK;
		}
		if (tag == "a") {
			st.color = Color(0, 0, 0.93f);
		}
		if (tag == "body") {
			for (int i = 0; i < 4; i++) {
				st.margin[i] = Length::make_px(8);
			}
		}
		const String *style_attr = p_dom.get_attribute(n, StringName("style"));
		if (style_attr) {
			Vector<CssDeclaration> decls;
			css_parse_declaration_list(*style_attr, decls);
			for (const CssDeclaration &d : decls) {
				apply_declaration(st, String(d.name), tokens_text(d.value));
			}
		}
		if (node.dirty & (DIRTY_STYLE | DIRTY_CHILD_STYLE) || p_full) {
			node.dirty |= DIRTY_LAYOUT | DIRTY_PAINT;
		}
		node.dirty &= ~(DIRTY_STYLE | DIRTY_CHILD_STYLE);
	}
	p_dom.get_mut(0).dirty &= ~(DIRTY_STYLE | DIRTY_CHILD_STYLE);
	return true;
}

bool StyleEngine::animate(Dom &p_dom, StyleResult &r_result, double p_time) {
	return false;
}

void StyleEngine::set_inline_property(Dom &p_dom, NodeId p_node, const StringName &p_property, const String &p_value) {
	Vector<CssDeclaration> decls;
	const String *cur = p_dom.get_attribute(p_node, StringName("style"));
	if (cur) {
		css_parse_declaration_list(*cur, decls);
	}
	String out;
	bool done = false;
	for (const CssDeclaration &d : decls) {
		if (d.name == p_property) {
			if (!p_value.is_empty()) {
				out += String(d.name) + ": " + p_value + "; ";
			}
			done = true;
		} else {
			out += String(d.name) + ": " + tokens_text(d.value) + "; ";
		}
	}
	if (!done && !p_value.is_empty()) {
		out += String(p_property) + ": " + p_value + "; ";
	}
	p_dom.set_attribute(p_node, StringName("style"), out.strip_edges());
}

String StyleEngine::get_inline_property(const Dom &p_dom, NodeId p_node, const StringName &p_property) const {
	const String *cur = p_dom.get_attribute(p_node, StringName("style"));
	if (cur) {
		Vector<CssDeclaration> decls;
		css_parse_declaration_list(*cur, decls);
		for (const CssDeclaration &d : decls) {
			if (d.name == p_property) {
				return tokens_text(d.value);
			}
		}
	}
	return String();
}

String StyleEngine::get_computed_value_text(const Dom &p_dom, const StyleResult &p_result, NodeId p_node, const StringName &p_property) const {
	const ComputedStyle *st = p_result.get(p_dom, p_node);
	if (!st) {
		return String();
	}
	const String p = String(p_property);
	if (p == "display") {
		return st->display == DISPLAY_NONE ? "none" : (st->display == DISPLAY_INLINE ? "inline" : "block");
	}
	if (p == "color") {
		return vformat("rgb(%d, %d, %d)", st->color.get_r8(), st->color.get_g8(), st->color.get_b8());
	}
	if (p == "opacity") {
		return rtos(st->opacity);
	}
	return String();
}

} // namespace HtmlUI
