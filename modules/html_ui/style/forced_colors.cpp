/**************************************************************************/
/*  forced_colors.cpp                                                     */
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

#include "../dom/html_dom.h"
#include "css_values.h"

// Forced colours mode (CSS Color Adjust 1, section 3; media query `forced-colors: active`). The page's colours are replaced
// by a small system palette, as Windows High Contrast does: text takes CanvasText (LinkText on links, GrayText when disabled,
// ButtonText and FieldText on controls), backgrounds take Canvas (ButtonFace, Field) with their alpha kept, borders take the
// text colour, outlines (the focus ring) take Highlight, shadows and gradients go, and url() images stay. An element with
// `forced-color-adjust: none` keeps everything it set; `preserve-parent-color` keeps its parent's colour only.
// The palette follows the colour scheme: black with white text when it is dark, white with black text otherwise.

namespace HtmlUI {

namespace {

struct Palette {
	Color canvas, canvas_text, link, visited, button_face, button_text, button_border, field, field_text, mark, mark_text, highlight, gray_text;
};

Palette make_palette(bool p_dark) {
	Palette p;
	if (p_dark) {
		p.canvas = Color::hex(0x000000ff);
		p.canvas_text = Color::hex(0xffffffff);
		p.link = Color::hex(0xffff00ff);
		p.visited = Color::hex(0xff80ffff);
		p.button_face = Color::hex(0x000000ff);
		p.button_text = Color::hex(0xffffffff);
		p.button_border = Color::hex(0xffffffff);
		p.field = Color::hex(0x000000ff);
		p.field_text = Color::hex(0xffffffff);
		p.mark = Color::hex(0x1aebffff);
		p.mark_text = Color::hex(0x000000ff);
		p.highlight = Color::hex(0x1aebffff);
		p.gray_text = Color::hex(0x3ff23fff);
	} else {
		p.canvas = Color::hex(0xffffffff);
		p.canvas_text = Color::hex(0x000000ff);
		p.link = Color::hex(0x0000ffff);
		p.visited = Color::hex(0x800080ff);
		p.button_face = Color::hex(0xffffffff);
		p.button_text = Color::hex(0x000000ff);
		p.button_border = Color::hex(0x000000ff);
		p.field = Color::hex(0xffffffff);
		p.field_text = Color::hex(0x000000ff);
		p.mark = Color::hex(0x37006eff);
		p.mark_text = Color::hex(0xffffffff);
		p.highlight = Color::hex(0x37006eff);
		p.gray_text = Color::hex(0x600000ff);
	}
	return p;
}

} // namespace

void css_apply_forced_colors(ComputedStyle &s, const ComputedStyle *p_parent, const Dom &p_dom, NodeId p_node, bool p_is_root, bool p_dark) {
	if (s.forced_color_adjust == 1) {
		return;
	}
	const Palette pal = make_palette(p_dark);
	static const StringName tag_a("a"), tag_button("button"), tag_input("input"), tag_select("select"), tag_textarea("textarea"), tag_mark("mark"), tag_option("option"), tag_progress("progress"), tag_meter("meter");
	static const StringName href("href"), type("type");

	bool is_link = false, is_button = false, is_field = false, is_mark = false, disabled = false;
	if (p_node != INVALID_NODE && p_dom.is_alive(p_node)) {
		const Node &n = p_dom.get(p_node);
		disabled = (n.state & STATE_DISABLED) != 0;
		if (n.tag == tag_a) {
			is_link = p_dom.has_attribute(p_node, href);
		} else if (n.tag == tag_button) {
			is_button = true;
		} else if (n.tag == tag_input) {
			const String *t = p_dom.get_attribute(p_node, type);
			const String ty = t ? t->to_lower() : String();
			is_button = ty == "button" || ty == "submit" || ty == "reset" || ty == "image" || ty == "file" || ty == "color" || ty == "checkbox" || ty == "radio" || ty == "range";
			is_field = !is_button && ty != "hidden";
		} else if (n.tag == tag_textarea || n.tag == tag_select) {
			is_field = true;
		} else if (n.tag == tag_mark) {
			is_mark = true;
		}
	}

	// Text.
	if (s.forced_color_adjust == 2 && p_parent) {
		s.color = p_parent->color;
	} else if (disabled) {
		s.color = pal.gray_text;
	} else if (is_link) {
		s.color = pal.link;
	} else if (is_button) {
		s.color = pal.button_text;
	} else if (is_field) {
		s.color = pal.field_text;
	} else if (is_mark) {
		s.color = pal.mark_text;
	} else {
		s.color = pal.canvas_text;
	}

	// Background: the colour, with the alpha the author gave it; the page itself is always painted on Canvas.
	Color bg = pal.canvas;
	if (is_button) {
		bg = pal.button_face;
	} else if (is_field) {
		bg = pal.field;
	} else if (is_mark) {
		bg = pal.mark;
	}
	if (p_is_root) {
		s.background_color = pal.canvas;
	} else if (s.background_color.a > 0.0f) {
		bg.a = s.background_color.a;
		s.background_color = bg;
	}
	for (BackgroundLayer &l : s.background_layers) {
		if (l.image_kind == BackgroundLayer::IMAGE_GRADIENT) {
			l.image_kind = BackgroundLayer::IMAGE_NONE;
		}
	}

	// Borders, outline, decoration.
	const Color border = (is_button || is_field) ? pal.button_border : s.color;
	for (int i = 0; i < 4; i++) {
		s.border_color[i] = border;
	}
	// Every outline, the focus ring included, is drawn in Highlight (Chrome 159 does so for an author's outline too, not only the ring).
	s.outline_color = pal.highlight;
	s.text_decoration_color = s.color;
	s.text_shadow.clear();
	s.box_shadow.clear();
}

} // namespace HtmlUI
