/**************************************************************************/
/*  box_tree.cpp                                                          */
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

#include "../paint/display_list_builder.h"
#include "../paint/image_decode.h"
#include "../paint/svg_raster.h"
#include "../style/css_values.h"
#include "image_source.h"
#include "layout_internal.h"
#include "media_provider.h"

#include "core/io/resource_loader.h"
#include "core/os/mutex.h"
#include "scene/resources/texture.h"

#include <cmath>

// Box generation: the DOM and its computed styles become the box tree layout works on.
//
// Follows CSS Display 3 (display: none / contents, blockification of flex/grid items and out-of-flow boxes), CSS 2
// section 9.2.1.1 (anonymous block boxes around inline content in a block container that also has block children) and
// CSS Text 3 section 4.1 (whitespace-only runs between blocks generate nothing).
//
// Decisions (see also the package report):
// - Replaced boxes (BOX_REPLACED): img, svg, canvas, video, iframe, embed, object, godot-slot, and the form controls
//   input, textarea, select, progress, meter. Their intrinsic size is computed here (images from their texture when the
//   src is a loadable resource path, else from the width/height attributes; form controls from the font). `button` is
//   an ordinary inline-block box with its children; the UA stylesheet gives it its padding and border.
// - An inline element that has in-flow block-level children is split around them (CSS 2 section 9.2.1.1, `hoist_block`):
//   the pieces and the blocks become siblings in the enclosing block container, and the pieces' runs get anonymous
//   blocks in fix_up_container() as any inline run next to a block.
// - Tables: table boxes and their parts are block containers told apart by their style's display; fix_up_container() adds the
//   anonymous table boxes of CSS 2 section 17.2.1 and layout/table_layout.cpp lays them out.
// - ::marker: `outside` markers are a separate out-of-flow-like child box the list item positions after its first line is
//   known; `inside` markers are the first inline child.

namespace HtmlUI {

namespace {

struct BuildState {
	FlowCtx *ctx;
};

bool is_block_level_display(Display p_display) {
	return p_display == DISPLAY_BLOCK || p_display == DISPLAY_FLEX || p_display == DISPLAY_GRID || p_display == DISPLAY_FLOW_ROOT || p_display == DISPLAY_LIST_ITEM || p_display == DISPLAY_TABLE || (p_display >= DISPLAY_TABLE_ROW_GROUP && p_display <= DISPLAY_TABLE_CAPTION);
}

// Every display value that lays out through the table algorithm or is a part of a table.
bool is_table_display(Display p_display) {
	return p_display >= DISPLAY_TABLE && p_display <= DISPLAY_TABLE_CAPTION;
}

Display blockify(Display p_display) {
	switch (p_display) {
		case DISPLAY_INLINE:
			return DISPLAY_BLOCK;
		case DISPLAY_INLINE_BLOCK:
			return DISPLAY_FLOW_ROOT;
		case DISPLAY_INLINE_FLEX:
			return DISPLAY_FLEX;
		case DISPLAY_INLINE_GRID:
			return DISPLAY_GRID;
		case DISPLAY_INLINE_TABLE:
			return DISPLAY_TABLE;
		case DISPLAY_RUBY:
		case DISPLAY_RUBY_BASE:
			return DISPLAY_BLOCK;
		case DISPLAY_TABLE_ROW_GROUP:
		case DISPLAY_TABLE_HEADER_GROUP:
		case DISPLAY_TABLE_FOOTER_GROUP:
		case DISPLAY_TABLE_ROW:
		case DISPLAY_TABLE_CELL:
		case DISPLAY_TABLE_COLUMN_GROUP:
		case DISPLAY_TABLE_COLUMN:
		case DISPLAY_TABLE_CAPTION:
			return DISPLAY_BLOCK;
		default:
			return p_display;
	}
}

// The display a box is generated with (CSS Display 3 section 2.7: blockification).
Display effective_display(const ComputedStyle &p_style, bool p_parent_is_flex_or_grid, bool p_is_root) {
	Display d = p_style.display;
	if (d == DISPLAY_NONE || d == DISPLAY_CONTENTS) {
		return d;
	}
	if (p_style.position == POSITION_ABSOLUTE || p_style.position == POSITION_FIXED || p_style.float_side != 0 || p_parent_is_flex_or_grid || p_is_root) {
		d = blockify(d);
	}
	return d;
}

bool is_replaced_tag(const StringName &p_tag) {
	static const StringName tags[] = { "img", "svg", "canvas", "video", "lottie", "iframe", "embed", "object", "godot-slot", "godot-vt-old", "godot-vt-new", "input", "textarea" };
	for (const StringName &tag : tags) {
		if (p_tag == tag) {
			return true;
		}
	}
	return false;
}

// The form controls drawn from parts (the internal elements of Node::internal, which the style sheet lays out and paints like
// any element) are ordinary boxes; only the text fields and the button inputs are replaced boxes the form code draws itself.
bool is_replaced_element(const Dom &p_dom, NodeId p_node) {
	const StringName &tag = p_dom.get(p_node).tag;
	if (!is_replaced_tag(tag)) {
		return false;
	}
	if (tag == SNAME("input")) {
		const String *t = p_dom.get_attribute(p_node, SNAME("type"));
		const String type = t ? t->strip_edges().to_lower() : String();
		return !(type == "checkbox" || type == "radio" || type == "range" || type == "color" || type == "file" || type == "date" || type == "time" || type == "datetime-local" || type == "month" || type == "week");
	}
	return true;
}

bool parse_px_attr(const String &p_value, float &r_out) {
	String v = p_value.strip_edges();
	if (v.is_empty() || v.ends_with("%")) {
		return false;
	}
	if (v.ends_with("px")) {
		v = v.substr(0, v.length() - 2);
	}
	if (!v.is_valid_float()) {
		return false;
	}
	float f = v.to_float();
	if (f < 0) {
		return false;
	}
	r_out = f;
	return true;
}

String attr_or_empty(const Dom &p_dom, NodeId p_node, const char *p_name) {
	const String *v = p_dom.get_attribute(p_node, StringName(p_name));
	return v ? *v : String();
}

// field-sizing: content (CSS Forms 1): the width of a text as the line it is on makes it, unrounded (what Chrome sizes the field by).
float field_text_width(const FontMetricsPx &p_fm, const ComputedStyle &p_style, const String &p_text) {
	return p_fm.font.is_valid() ? p_fm.font->get_string_size(p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, 1000).x * p_style.font_size / 1000.0f : 0.0f;
}

bool is_collapsible_whitespace_only(const String &p_text) {
	for (int i = 0; i < p_text.length(); i++) {
		char32_t c = p_text[i];
		if (c != ' ' && c != '\t' && c != '\n' && c != '\r' && c != '\f') {
			return false;
		}
	}
	return true;
}

} // namespace

namespace {
Mutex icb_style_mutex;
ComputedStyle *icb_style_shared = nullptr;
} // namespace

const ComputedStyle *shared_icb_style() {
	MutexLock lock(icb_style_mutex);
	if (!icb_style_shared) {
		icb_style_shared = memnew(ComputedStyle);
		icb_style_shared->display = DISPLAY_BLOCK;
		css_settle_decorations(*icb_style_shared, false);
	}
	return icb_style_shared;
}

void release_shared_icb_style() {
	MutexLock lock(icb_style_mutex);
	if (icb_style_shared) {
		memdelete(icb_style_shared);
	}
	icb_style_shared = nullptr;
}

ComputedStyle *FlowCtx::make_anonymous_style(const ComputedStyle *p_parent, Display p_display) {
	// CSS 2 section 9.2.1.1: anonymous boxes inherit, and get initial values for the rest. Were anything else of the parent here, it would be
	// drawn twice: on the parent and on this box in it.
	ComputedStyle *a = memnew(ComputedStyle);
	if (p_parent) {
		css_style_inherit_from(*p_parent, *a);
	}
	a->display = p_display;
	css_settle_decorations(*a, false);
	tree.anonymous_styles.push_back(a);
	return a;
}

const ComputedStyle *FlowCtx::shared_anonymous_style(const ComputedStyle *p_parent, Display p_display) {
	if (!shared_anonymous || shared_anonymous_parent != p_parent || shared_anonymous_display != p_display) {
		shared_anonymous = make_anonymous_style(p_parent, p_display);
		shared_anonymous_parent = p_parent;
		shared_anonymous_display = p_display;
	}
	return shared_anonymous;
}

namespace {

bool box_establishes_bfc(const ComputedStyle &p_style, Display p_display, bool p_parent_flex_or_grid) {
	return p_parent_flex_or_grid || is_table_display(p_display) || p_style.float_side != 0 || p_display == DISPLAY_FLOW_ROOT || p_display == DISPLAY_INLINE_BLOCK || p_display == DISPLAY_FLEX || p_display == DISPLAY_INLINE_FLEX || p_display == DISPLAY_GRID || p_display == DISPLAY_INLINE_GRID || p_style.position == POSITION_ABSOLUTE || p_style.position == POSITION_FIXED || p_style.overflow_x == OVERFLOW_HIDDEN || p_style.overflow_x == OVERFLOW_SCROLL || p_style.overflow_x == OVERFLOW_AUTO || p_style.overflow_y == OVERFLOW_HIDDEN || p_style.overflow_y == OVERFLOW_SCROLL || p_style.overflow_y == OVERFLOW_AUTO || p_style.contained_axes() != 0 || (p_style.used_contain() & (CONTAIN_LAYOUT | CONTAIN_PAINT)) != 0 || p_style.is_multicol();
}

BoxId add_box(FlowCtx &p_ctx, BoxType p_type, NodeId p_node, const ComputedStyle *p_style, PseudoElement p_pseudo, bool p_anonymous) {
	// Made in its place in the array: the box (over a kilobyte) is written once, not built on the stack and copied.
	LocalVector<Box> &boxes = p_ctx.tree.boxes;
	const uint32_t index = boxes.size();
	boxes.resize(index + 1);
	p_ctx.tree.boxes_built_total++;
	Box &nb = boxes[index];
	nb.type = p_type;
	nb.node = p_node;
	nb.style = p_style;
	nb.pseudo = p_pseudo;
	nb.anonymous = p_anonymous;
	return index;
}

void append_child_box(FlowCtx &p_ctx, BoxId p_parent, BoxId p_child) {
	Box &p = p_ctx.b(p_parent);
	Box &c = p_ctx.b(p_child);
	c.parent = p_parent;
	c.next_sibling = INVALID_BOX;
	if (p.last_child == INVALID_BOX) {
		p.first_child = p_child;
	} else {
		p_ctx.b(p.last_child).next_sibling = p_child;
	}
	p.last_child = p_child;
}

void relink_children(FlowCtx &p_ctx, BoxId p_parent, const LocalVector<BoxId> &p_children) {
	Box &p = p_ctx.b(p_parent);
	p.first_child = INVALID_BOX;
	p.last_child = INVALID_BOX;
	BoxId prev = INVALID_BOX;
	for (BoxId c : p_children) {
		Box &cb = p_ctx.b(c);
		cb.parent = p_parent;
		cb.next_sibling = INVALID_BOX;
		if (prev == INVALID_BOX) {
			p_ctx.b(p_parent).first_child = c;
		} else {
			p_ctx.b(prev).next_sibling = c;
		}
		prev = c;
	}
	p_ctx.b(p_parent).last_child = prev;
}

void collect_children(FlowCtx &p_ctx, BoxId p_parent, LocalVector<BoxId> &r_out) {
	for (BoxId c = p_ctx.b(p_parent).first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
		r_out.push_back(c);
	}
}

// A box the builder leaves out of its parent's list of children (it keeps its node_to_box entry): see LayoutTree::dropped_children.
void drop_box(FlowCtx &p_ctx, BoxId p_parent, BoxId p_box) {
	p_ctx.tree.boxes_dropped_total++;
	p_ctx.tree.dropped_children[p_parent].push_back(p_box);
}

// Intrinsic size and ratio of a replaced element (content box, px).
// An <img> whose image cannot be had: no src, a file that is not there or is not an image.
bool img_is_broken(FlowCtx &p_ctx, NodeId p_node) {
	const String src = select_image_source(p_ctx.dom, p_node, p_ctx.eng.media_env).url;
	if (src.is_empty()) {
		return true;
	}
	if (svg_is_svg_path(src)) {
		return svg_load_file(src, p_ctx.eng.base_path, p_ctx.eng.gate) == nullptr;
	}
	// A picture still being decoded is neither broken nor sized (paint/image_decode.h).
	ImageState state = IMAGE_FAILED;
	html_ui_load_image(src, p_ctx.eng.base_path, p_ctx.eng.gate, &state);
	return state == IMAGE_FAILED;
}

// What Chrome shows of a broken image that has alt text: the broken image icon and the text, inline for an inline <img> and in the
// box it has for any other display. The parent box is the <img>'s own, made as a box that has children (not a replaced one); the
// icon is a replaced box of the img's node with pseudo ::before (as a generated box has), which the painter draws.
void build_alt_fallback(FlowCtx &p_ctx, BoxId p_box, NodeId p_node, const String &p_alt, const ComputedStyle *p_style) {
	ComputedStyle *icon_style = p_ctx.make_anonymous_style(p_style, DISPLAY_INLINE_BLOCK);
	icon_style->width = Length::make_px(16.0f);
	icon_style->height = Length::make_px(16.0f);
	BoxId icon = add_box(p_ctx, BOX_REPLACED, p_node, icon_style, PSEUDO_ELEMENT_BEFORE, false);
	p_ctx.b(icon).inline_level = true;
	p_ctx.b(icon).intrinsic_size = Vector2(16.0f, 16.0f);
	append_child_box(p_ctx, p_box, icon);
	ComputedStyle *text_style = p_ctx.make_anonymous_style(p_style, DISPLAY_INLINE);
	BoxId text = add_box(p_ctx, BOX_TEXT, INVALID_NODE, text_style, PSEUDO_ELEMENT_AFTER, true);
	p_ctx.b(text).inline_level = true;
	p_ctx.b(text).text = p_alt;
	append_child_box(p_ctx, p_box, text);
}

bool generated_image_natural(FlowCtx &p_ctx, const String &p_url, float p_resolution, Vector2 &r_size);

void compute_replaced_intrinsics(FlowCtx &p_ctx, BoxId p_box, NodeId p_node) {
	const Dom &dom = p_ctx.dom;
	const StringName &tag = dom.get(p_node).tag;
	const ComputedStyle &s = *p_ctx.b(p_box).style;
	if (p_ctx.b(p_box).content_image) {
		// `content: <image>` on an element: as big as the image (a denser image-set() file covers fewer CSS px), nothing for a file that
		// does not load, and a gradient has no size at all: it shows only where width and height give it one (Chrome 159).
		Vector2 natural;
		const ContentItem *item = s.single_content_image();
		if (item && !item->is_gradient()) {
			generated_image_natural(p_ctx, item->text, item->resolution, natural);
		}
		Box &bx = p_ctx.b(p_box);
		bx.intrinsic_size = natural;
		bx.intrinsic_ratio = natural.y > 0.0f ? natural.x / natural.y : 0.0f;
		return;
	}
	FontMetricsPx fm = p_ctx.font_metrics(s);
	Vector2 size(-1, -1);
	float ratio = 0.0f;
	float aw = -1, ah = -1;
	// An <img>'s width and height attributes are presentational hints (style/presentational_hints.cpp: width, height and
	// aspect-ratio), so an author rule can override them; the other replaced elements read them here.
	const bool is_img = tag == SNAME("img");
	bool has_aw = !is_img && parse_px_attr(attr_or_empty(dom, p_node, "width"), aw);
	bool has_ah = !is_img && parse_px_attr(attr_or_empty(dom, p_node, "height"), ah);

	float intrinsic_baseline = NAN; // a broken image button sits on its alt text's baseline
	Vector2 media_size; // what a canvas or video content says of its size
	bool no_ratio = false; // an object with a size and no intrinsic ratio: one side given leaves the other at its default
	if (tag == SNAME("img")) {
		Vector2 natural(-1, -1);
		const ImageSource chosen = select_image_source(dom, p_node, p_ctx.eng.media_env);
		const String &src = chosen.url;
		bool svg_image = false;
		if (!src.is_empty() && svg_is_svg_path(src)) {
			// An SVG image has the size its root says, a side missing from it follows the other through the ratio, and none at
			// all is a box of the ratio only (CSS Images 3 section 5.3).
			svg_image = true;
			if (const SvgFile *file = svg_load_file(src, p_ctx.eng.base_path, p_ctx.eng.gate)) {
				size = Vector2(file->info.width, file->info.height);
				ratio = file->info.ratio;
				if (size.x <= 0.0f && size.y > 0.0f && ratio > 0.0f) {
					size.x = size.y * ratio;
				} else if (size.y <= 0.0f && size.x > 0.0f && ratio > 0.0f) {
					size.y = size.x / ratio;
				}
				if (size.x <= 0.0f || size.y <= 0.0f) {
					size = Vector2(-1, -1);
				}
			} else {
				size = Vector2(0, 0);
			}
		} else if (!src.is_empty() && media_is_lottie_path(src)) {
			// An <img> of a Lottie file is as big as the animation says (the media host loads it, view/html_media.cpp), and
			// broken until it has.
			Vector2 lottie_size;
			if (p_ctx.eng.media && p_ctx.eng.media->get_media_size(p_node, lottie_size)) {
				natural = lottie_size;
			}
		} else if (!src.is_empty()) {
			ImageState state = IMAGE_FAILED;
			Ref<Texture2D> tex = html_ui_load_image(src, p_ctx.eng.base_path, p_ctx.eng.gate, &state, true);
			if (tex.is_valid()) {
				// A candidate made for a denser screen covers fewer CSS px: its pixels over its density (srcset `2x`, or a width over
				// the source size).
				natural = Vector2(tex->get_width(), tex->get_height()) / chosen.density;
			} else if (state == IMAGE_PENDING) {
				natural = Vector2(0, 0); // on its way: as big as the attributes or the style say, else nothing (a browser's own)
			}
		}
		if (natural.x >= 0) {
			size = natural;
			ratio = natural.y > 0 ? natural.x / natural.y : 0.0f;
		}
		if (natural.x < 0 && !svg_image) {
			// A broken image: nothing for an empty alt, else the icon (with alt text it is not a replaced box at all).
			const bool icon = !dom.has_attribute(p_node, SNAME("alt")) && !src.is_empty();
			size = icon ? Vector2(16, 16) : Vector2(0, 0);
		}
	} else if (tag == SNAME("svg")) {
		float vb[4] = { 0, 0, 0, 0 };
		String vbs = attr_or_empty(dom, p_node, "viewbox");
		Vector<String> parts = vbs.replace(",", " ").split(" ", false);
		bool has_vb = parts.size() == 4;
		if (has_vb) {
			for (int i = 0; i < 4; i++) {
				vb[i] = parts[i].to_float();
			}
			if (vb[3] > 0) {
				ratio = vb[2] / vb[3];
			}
		}
		if (has_aw) {
			size.x = aw;
		}
		if (has_ah) {
			size.y = ah;
		}
		if (has_aw && has_ah && ah > 0) {
			ratio = aw / ah;
		}
		if (!has_aw && !has_ah && !has_vb) {
			size = Vector2(300, 150);
		}
		no_ratio = ratio <= 0.0f; // an <svg> has a ratio from its view box or from both sides, else none (CSS Images 3 section 5.3)
	} else if (tag == SNAME("input")) {
		String type = attr_or_empty(dom, p_node, "type").to_lower();
		float line = MAX(fm.ascent + fm.descent + fm.line_gap, s.line_height.kind == LineHeight::NORMAL ? 0.0f : s.computed_line_height()); // the inner editor takes the line-height
		p_ctx.b(p_box).rare_mut().field_line = line;
		if (type == "image") {
			// An image button: the picture it loads, else the room its alt text (or "Submit") and a 16px broken-image icon take.
			String src = attr_or_empty(dom, p_node, "src");
			Vector2 natural(-1, -1);
			if (!src.is_empty() && !svg_is_svg_path(src)) {
				ImageState state = IMAGE_FAILED;
				Ref<Texture2D> tex = html_ui_load_image(src, p_ctx.eng.base_path, p_ctx.eng.gate, &state);
				if (tex.is_valid()) {
					natural = Vector2(tex->get_width(), tex->get_height());
				} else if (state == IMAGE_PENDING) {
					natural = Vector2(0, 0); // not yet: no alt text, no icon
				}
			}
			if (natural.x < 0) {
				String alt = attr_or_empty(dom, p_node, "alt");
				if (alt.is_empty()) {
					alt = "Submit";
				}
				const float tw = fm.font.is_valid() ? fm.font->get_string_size(alt, HORIZONTAL_ALIGNMENT_LEFT, -1, 1000).x * s.font_size / 1000.0f : 0.0f;
				natural = Vector2(16.0f + tw, MAX(16.0f, line));
				intrinsic_baseline = Math::floor((natural.y - (fm.ascent + fm.descent)) / 2.0f) + fm.ascent;
			}
			size = natural;
			if (has_aw && has_ah) {
				size = Vector2(aw, ah);
			} else if (has_aw) {
				size = Vector2(aw, natural.x > 0 ? aw * natural.y / natural.x : natural.y);
			} else if (has_ah) {
				size = Vector2(natural.y > 0 ? ah * natural.x / natural.y : natural.x, ah);
			}
		} else if (type == "checkbox" || type == "radio") {
			size = Vector2(13, 13);
		} else if (type == "range") {
			size = Vector2(129, 16);
		} else if (type == "color") {
			size = Vector2(50, 27);
		} else if (type == "button" || type == "submit" || type == "reset") {
			String label = attr_or_empty(dom, p_node, "value");
			if (label.is_empty() && !dom.has_attribute(p_node, SNAME("value"))) { // value="" is an empty label, not the default one
				label = type == "submit" ? "Submit" : (type == "reset" ? "Reset" : "");
			}
			float w = fm.font.is_valid() ? fm.font->get_string_size(label, HORIZONTAL_ALIGNMENT_LEFT, -1, 1000).x * s.font_size / 1000.0f : 0.0f; // unhinted advances are linear in the size
			size = Vector2(w, line);
		} else {
			// Text-like fields (LayoutTextControlSingleLine::PreferredContentLogicalWidth): `size` (default 20) characters at the
			// font's average character width (OS/2 xAvgCharWidth, see font_control_char_width()), plus how much the widest glyph box (head table
			// xMax - xMin, rounded) is wider than that average. They are read from the font file (font_control_metrics()); a
			// font whose file cannot be read gets an estimate: the average as 1.14 times the mean advance of printable ASCII and
			// the widest as 3.3055 em (calibrated on Inter, where they give the 16 and 24 px widths of Chrome).
			float chars = 20.0f;
			float sz = 0;
			if (parse_px_attr(attr_or_empty(dom, p_node, "size"), sz) && sz > 0) {
				chars = sz;
			}
			float avg = 0.0f;
			float widest = 0.0f;
			float avg_em = 0.0f;
			float max_em = 0.0f;
			if (font_control_metrics(fm.font, avg_em, max_em)) {
				avg = font_control_char_width(avg_em, s.font_size);
				widest = Math::round(max_em * s.font_size);
			} else {
				float ascii_sum = 0.0f;
				for (char32_t ch = 0x20; ch < 0x7F && fm.font.is_valid(); ch++) {
					ascii_sum += fm.font->get_char_size(ch, fm.size).x;
				}
				const float scale = fm.size > 0 ? s.font_size / (float)fm.size : 1.0f;
				avg = fm.font.is_valid() ? 1.14f * ascii_sum / 95.0f * scale : 0.544f * s.font_size;
				widest = Math::round(3.3055f * s.font_size);
			}
			size = Vector2(Math::ceil(chars * avg + widest - avg), line);
			if (s.field_sizing_content && (type.is_empty() || type == "text" || type == "search" || type == "url" || type == "tel" || type == "email" || type == "password")) {
				// field-sizing: content: as wide as the value, or the placeholder while there is none (1px for neither), whatever `size` says.
				String shown = attr_or_empty(dom, p_node, "value");
				if (shown.is_empty()) {
					shown = attr_or_empty(dom, p_node, "placeholder");
				} else if (type == "password") {
					shown = String::chr(0x2022).repeat(shown.length());
				}
				size.x = shown.is_empty() ? 1.0f : field_text_width(fm, s, shown);
			}
		}
	} else if (tag == SNAME("textarea")) {
		float cols = 20, rows = 2, v = 0;
		if (parse_px_attr(attr_or_empty(dom, p_node, "cols"), v) && v > 0) {
			cols = v;
		}
		if (parse_px_attr(attr_or_empty(dom, p_node, "rows"), v) && v > 0) {
			rows = v;
		}
		float zero_w = fm.font.is_valid() ? fm.font->get_string_size("0", HORIZONTAL_ALIGNMENT_LEFT, -1, fm.size).x : s.font_size * 0.5f;
		float avg_em = 0.0f;
		float max_em = 0.0f;
		const float cols_w = font_control_metrics(fm.font, avg_em, max_em) ? Math::ceil(cols * font_control_char_width(avg_em, s.font_size)) : Math::round(cols * zero_w); // GetAvgCharWidth * cols
		// A row is the line height the textarea has: its own when set, else the font's normal one (LayoutTextControlMultiLine).
		const float row_h = s.line_height.kind == LineHeight::NORMAL ? fm.ascent + fm.descent + fm.line_gap : s.computed_line_height();
		size = Vector2(cols_w + 15.0f, rows * row_h);
		if (s.field_sizing_content) {
			// field-sizing: content: the longest line by the number of lines of the value (the placeholder while there is none), whatever rows
			// and cols say. A width that is given makes the lines wrap, and the height follows (layout_replaced_impl()).
			String shown = dom.get_text_content(p_node);
			if (shown.is_empty()) {
				shown = attr_or_empty(dom, p_node, "placeholder");
			}
			const Vector<String> lines = shown.replace("\r\n", "\n").split("\n", true);
			float widest_line = 0.0f;
			for (const String &line_text : lines) {
				widest_line = MAX(widest_line, field_text_width(fm, s, line_text));
			}
			size = Vector2(shown.is_empty() ? 1.0f : MAX(widest_line, 1.0f), MAX(1, (int)lines.size()) * row_h);
		}
	} else if (tag == SNAME("select")) {
		float w = 0;
		for (NodeId c = dom.get(p_node).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (dom.get(c).type == NODE_ELEMENT && dom.get(c).tag == SNAME("option")) {
				String t = dom.get_text_content(c).strip_edges();
				if (fm.font.is_valid()) {
					w = MAX(w, fm.font->get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, fm.size).x);
				}
			}
		}
		size = Vector2(Math::ceil(w) + 20.0f, fm.ascent + fm.descent + fm.line_gap);
	} else if (tag == SNAME("godot-vt-old") || tag == SNAME("godot-vt-new")) {
		// The snapshot of a view transition: as big as the element it shows was, which sets the ratio its group keeps.
		float w = 0.0f, h = 0.0f;
		parse_px_attr(attr_or_empty(dom, p_node, "data-vt-w"), w);
		parse_px_attr(attr_or_empty(dom, p_node, "data-vt-h"), h);
		size = Vector2(w, h);
		ratio = h > 0.0f ? w / h : 0.0f;
	} else if (tag == SNAME("progress")) {
		size = Vector2(10 * s.font_size, s.font_size);
	} else if (tag == SNAME("meter")) {
		size = Vector2(5 * s.font_size, s.font_size);
	} else {
		// canvas, video, iframe, embed, object, godot-slot: width/height attributes or the 300x150 default (CSS 2 10.3.2).
		size = Vector2(has_aw ? aw : 300, has_ah ? ah : 150);
		// A canvas with no width and height takes its texture's size, a video the frame's (or its poster's before the first).
		media_size = Vector2();
		if (tag == SNAME("video") && p_ctx.eng.media && p_ctx.eng.media->media_shows_poster(p_node)) {
			const String poster = attr_or_empty(dom, p_node, "poster");
			if (!poster.is_empty() && svg_is_svg_path(poster)) {
				if (const SvgFile *file = svg_load_file(poster, p_ctx.eng.base_path, p_ctx.eng.gate)) {
					if (file->info.width > 0.0f && file->info.height > 0.0f) {
						media_size = Vector2(file->info.width, file->info.height);
					}
				}
			} else if (!poster.is_empty()) {
				Ref<Texture2D> tex = html_ui_load_image(poster, p_ctx.eng.base_path, p_ctx.eng.gate);
				if (tex.is_valid()) {
					media_size = Vector2(tex->get_width(), tex->get_height());
				}
			}
		} else if ((tag == SNAME("canvas") || tag == SNAME("video") || tag == SNAME("lottie")) && p_ctx.eng.media) {
			p_ctx.eng.media->get_media_size(p_node, media_size);
		}
		if (media_size.x > 0.0f && media_size.y > 0.0f) {
			if (!has_aw && !has_ah) {
				size = media_size;
			} else if (!has_aw) {
				size.x = size.y * media_size.x / media_size.y;
			} else if (!has_ah) {
				size.y = size.x * media_size.y / media_size.x;
			}
		}
		// A canvas has the ratio of its size; a frame, and a video before it knows its frame size, have none.
		no_ratio = tag == SNAME("iframe") || (tag == SNAME("video") && !(media_size.x > 0.0f && media_size.y > 0.0f));
		if (size.y > 0 && !no_ratio) {
			ratio = size.x / size.y;
		}
	}
	Box &bx = p_ctx.b(p_box);
	// The sizes above are logical: the inline size is along the control's text. The layout turns an intrinsic size in the page's axes
	// into the frame's (transpose_intrinsics()), so a control that runs down the page gives it as its physical one.
	const bool own_axes_logical = tag == SNAME("input") || tag == SNAME("textarea") || tag == SNAME("select") || tag == SNAME("progress") || tag == SNAME("meter");
	if (own_axes_logical && frame_vertical(frame_of_writing_mode(s.writing_mode))) {
		SWAP(size.x, size.y);
		if (ratio > 0.0f) {
			ratio = 1.0f / ratio;
		}
	}
	bx.intrinsic_size = size;
	bx.intrinsic_baseline = intrinsic_baseline;
	bx.intrinsic_ratio = ratio;
	// Form controls have an intrinsic size but no intrinsic ratio in Chrome: an <input> with a width and no height keeps its
	// own height.
	const bool form_control = tag == SNAME("input") || tag == SNAME("textarea") || tag == SNAME("select") || tag == SNAME("progress") || tag == SNAME("meter");
	if (form_control || no_ratio) {
		bx.intrinsic_ratio = 0.0f;
	} else if (ratio == 0.0f && size.x >= 0 && size.y > 0) {
		bx.intrinsic_ratio = size.x / size.y;
	}
}

// ---- Counters (css_counters.h) ----

bool is_list_container(const StringName &p_tag) {
	return p_tag == SNAME("ol") || p_tag == SNAME("ul") || p_tag == SNAME("menu") || p_tag == SNAME("dir");
}

bool is_numeric_list_style(uint8_t p_type) {
	return p_type == 3 || (p_type >= 5 && p_type <= 12) || p_type >= LIST_STYLE_NAMED;
}

// disc, circle, square and the disclosure triangles: markers Blink draws (or sizes) as symbols, not as the text of a counter.
bool is_symbol_list_style(uint8_t p_type) {
	return p_type <= 2 || p_type == 13 || p_type == 14;
}

const CounterStyles &counter_styles_of(const FlowCtx &p_ctx) {
	return p_ctx.styles.counter_styles ? *p_ctx.styles.counter_styles : CounterStyles::predefined();
}

// The name a counter style reference is looked up by; empty for `none`, which writes nothing.
String counter_style_lookup_name(uint8_t p_kind, const String &p_ref) {
	return p_kind == LIST_STYLE_NONE ? String() : css_counter_style_ref_name(p_kind, p_ref);
}

// The step the list-item counter takes in a list: -1 in an <ol reversed>, else 1. p_parent is the element's parent; an item in a wrapper
// (a div in the list) counts with the list that holds it.
int list_item_step(const Dom &p_dom, NodeId p_parent) {
	NodeId owner = p_parent;
	while (owner != INVALID_NODE && p_dom.get(owner).type == NODE_ELEMENT && !is_list_container(p_dom.get(owner).tag)) {
		owner = p_dom.get(owner).parent;
	}
	if (owner != INVALID_NODE && p_dom.get(owner).type == NODE_ELEMENT && p_dom.get(owner).tag == SNAME("ol") && p_dom.has_attribute(owner, SNAME("reversed"))) {
		return -1;
	}
	return 1;
}

// The list items an <ol reversed> counts, as Blink does: the ones below it that generate a box, but not through a nested list.
int count_list_items(FlowCtx &p_ctx, NodeId p_parent) {
	const Dom &dom = p_ctx.dom;
	int count = 0;
	for (NodeId c = dom.get(p_parent).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		if (dom.get(c).type != NODE_ELEMENT) {
			continue;
		}
		const ComputedStyle *cs = p_ctx.styles.get(dom, c);
		if (!cs || cs->display == DISPLAY_NONE) {
			continue;
		}
		if (cs->display == DISPLAY_LIST_ITEM) {
			count++;
		}
		if (!is_list_container(dom.get(c).tag)) {
			count += count_list_items(p_ctx, c);
		}
	}
	return count;
}

// What a list resets list-item to: the value before the first item. <ol start> and <ol reversed> (HTML 15.3.2) count here.
int list_reset_value(FlowCtx &p_ctx, NodeId p_list) {
	const Dom &dom = p_ctx.dom;
	if (dom.get(p_list).tag != SNAME("ol")) {
		return 0;
	}
	const int step = list_item_step(dom, p_list);
	int start = 1;
	const String *sv = dom.get_attribute(p_list, SNAME("start"));
	if (sv && sv->is_valid_int()) {
		start = sv->to_int();
	} else if (step < 0) {
		start = count_list_items(p_ctx, p_list);
	}
	return start - step;
}

// ::marker is font-variant-numeric: tabular-nums in Blink's UA style, so the digits of a number all have one width.
void add_tabular_nums(ComputedStyle &r_style) {
	r_style.set_rare(&inherited_text_record::font_feature_settings, r_style.inherited_text().font_feature_settings.is_empty() ? String("\"tnum\" 1") : r_style.inherited_text().font_feature_settings + ", \"tnum\" 1");
}

bool counter_ops_name(const Vector<CounterOp> &p_ops, const StringName &p_name) {
	for (const CounterOp &op : p_ops) {
		if (op.name == p_name) {
			return true;
		}
	}
	return false;
}

// The starting value of a reversed counter given none (CSS Lists 3, "Instantiating Counters"): the elements in its scope that
// increment or set it, negated and summed, plus the last non-zero of those increments, so that the first of them lands on the count.
struct ReversedScan {
	FlowCtx &ctx;
	StringName name;
	int num = 0;
	int last_non_zero = 0;
	bool done = false;

	bool resets(NodeId p_node, const ComputedStyle &p_style) const {
		return counter_ops_name(p_style.misc().counter_reset, name) || (name == SNAME("list-item") && is_list_container(ctx.dom.get(p_node).tag));
	}

	// One element's, or pseudo-element's, effect: its increment (the implicit list-item one included) and its counter-set.
	void apply(NodeId p_node, const ComputedStyle &p_style, bool p_is_element) {
		int increment = 0;
		bool has_increment = false;
		for (const CounterOp &op : p_style.misc().counter_increment) {
			if (op.name == name) {
				increment += op.value;
				has_increment = true;
			}
		}
		if (!has_increment && p_is_element && p_style.display == DISPLAY_LIST_ITEM && name == SNAME("list-item")) {
			increment = -1; // The implicit increment of a reversed list-item counter.
		}
		const int negated = -increment;
		if (negated != 0) {
			last_non_zero = negated;
		}
		bool sets = false;
		int set_value = 0;
		for (const CounterOp &op : p_style.misc().counter_set) {
			if (op.name == name) {
				sets = true;
				set_value = op.value;
			}
		}
		if (!sets && p_is_element && p_style.display == DISPLAY_LIST_ITEM && name == SNAME("list-item") && ctx.dom.get(p_node).tag == SNAME("li")) {
			const String *v = ctx.dom.get_attribute(p_node, SNAME("value"));
			if (v && v->is_valid_int()) {
				sets = true;
				set_value = v->to_int();
			}
		}
		if (sets) {
			num += set_value;
			done = true;
			return;
		}
		num += negated;
	}

	void apply_pseudo(NodeId p_element, PseudoElement p_which) {
		const ComputedStyle *ps = ctx.styles.get_pseudo(p_element, p_which);
		if (ps && !ps->content_none && ps->display != DISPLAY_NONE) {
			apply(p_element, *ps, false);
		}
	}

	// The contents of an element in the scope (::before, children, ::after).
	void scan_contents(NodeId p_node) {
		apply_pseudo(p_node, PSEUDO_ELEMENT_BEFORE);
		if (done) {
			return;
		}
		scan_siblings(ctx.dom.get(p_node).first_child, false);
		if (done) {
			return;
		}
		apply_pseudo(p_node, PSEUDO_ELEMENT_AFTER);
	}

	// A run of siblings. p_top: they follow the instantiating element, so one that instantiates the counter again replaces it and
	// ends the scope; deeper, one that does is a counter of its own, which is left out together with its later siblings.
	void scan_siblings(NodeId p_first, bool p_top) {
		const Dom &dom = ctx.dom;
		for (NodeId n = p_first; n != INVALID_NODE && !done; n = dom.get(n).next_sibling) {
			if (dom.get(n).type != NODE_ELEMENT) {
				continue;
			}
			const ComputedStyle *cs = ctx.styles.get(dom, n);
			if (!cs || cs->display == DISPLAY_NONE) {
				continue;
			}
			if (resets(n, *cs)) {
				done = p_top;
				return;
			}
			apply(n, *cs, true);
			if (done) {
				return;
			}
			scan_contents(n);
		}
	}
};

int reversed_initial_value(FlowCtx &p_ctx, NodeId p_origin, const ComputedStyle &p_style, const StringName &p_name) {
	ReversedScan scan{ p_ctx, p_name };
	scan.apply(p_origin, p_style, true);
	if (!scan.done) {
		scan.scan_contents(p_origin);
	}
	if (!scan.done) {
		scan.scan_siblings(p_ctx.dom.get(p_origin).next_sibling, true);
	}
	return scan.num + scan.last_non_zero;
}

// Applies the counter properties of an element, or of a pseudo-element p_creator_parent is the parent of.
// Whether an element has style containment, which applies to every element, an inline one too.
bool counters_contained(const ComputedStyle &p_style) {
	return ((p_style.contain | p_style.used_contain()) & CONTAIN_STYLE) != 0;
}

// p_contained: the element has style containment, so its own counter-reset (and a list's implicit one) is not applied at all, while its
// counter-increment and counter-set change the counters outside it (Chrome 159, probed: the subtree has a scope of its own).
void counters_apply(FlowCtx &p_ctx, NodeId p_node, const ComputedStyle &p_style, Display p_display, NodeId p_creator_parent, bool p_is_element, bool p_contained = false) {
	const Dom &dom = p_ctx.dom;
	const StringName &list_item = SNAME("list-item");
	if (!p_style.misc().counter_reset.is_empty() || !p_style.misc().counter_increment.is_empty() || !p_style.misc().counter_set.is_empty()) {
		p_ctx.tree.counters_author = true;
	}
	for (const CounterOp &op : p_style.misc().counter_reset) {
		if (p_contained) {
			break;
		}
		// A reversed counter without a value counts the items in its scope. (A pseudo-element's own scope is not looked ahead in.)
		const int value = op.has_value ? op.value : (p_is_element ? reversed_initial_value(p_ctx, p_node, p_style, op.name) : 0);
		p_ctx.counters.reset(op.name, value, p_creator_parent, op.reversed);
	}
	if (p_is_element && !p_contained && is_list_container(dom.get(p_node).tag) && !counter_ops_name(p_style.misc().counter_reset, list_item)) {
		p_ctx.counters.reset(list_item, list_reset_value(p_ctx, p_node), p_creator_parent);
	}
	for (const CounterOp &op : p_style.misc().counter_increment) {
		p_ctx.counters.increment(op.name, op.value, p_creator_parent);
	}
	const bool is_item = p_is_element && p_display == DISPLAY_LIST_ITEM;
	if (is_item && !counter_ops_name(p_style.misc().counter_increment, list_item)) {
		const NodeId parent = dom.get(p_node).parent;
		if (parent == INVALID_NODE || dom.get(parent).type != NODE_ELEMENT || !is_list_container(dom.get(parent).tag)) {
			if (is_numeric_list_style(p_style.list_style_type)) {
				p_ctx.tree.counters_exotic = true;
			}
		}
		p_ctx.counters.increment(list_item, list_item_step(dom, parent) < 0 || p_ctx.counters.is_reversed(list_item) ? -1 : 1, p_creator_parent);
	}
	for (const CounterOp &op : p_style.misc().counter_set) {
		p_ctx.counters.set(op.name, op.value, p_creator_parent);
	}
	if (is_item && dom.get(p_node).tag == SNAME("li") && !counter_ops_name(p_style.misc().counter_set, list_item)) {
		const String *v = dom.get_attribute(p_node, SNAME("value"));
		if (v && v->is_valid_int()) {
			p_ctx.counters.set(list_item, v->to_int(), p_creator_parent);
		}
	}
}

// An element enters the scope its children and ::before/::after are built in; counters_leave() ends it.
void counters_enter(FlowCtx &p_ctx, NodeId p_node, const ComputedStyle &p_style, Display p_display) {
	const bool contained = counters_contained(p_style);
	counters_apply(p_ctx, p_node, p_style, p_display, p_ctx.dom.get(p_node).parent, true, contained);
	if (contained && (is_list_container(p_ctx.dom.get(p_node).tag) || p_display == DISPLAY_LIST_ITEM)) {
		p_ctx.tree.counters_author = true; // (a list's number is not one an incremental layout can rebuild from its owner)
	}
	p_ctx.counters.push_frame();
}

void counters_leave(FlowCtx &p_ctx) {
	p_ctx.counters.pop_frame();
}

// A list item rebuilt on its own (incremental layout) lost the counter its list made: the value before it is what the earlier
// items of the list leave.
void counters_seed_list_item(FlowCtx &p_ctx, NodeId p_li) {
	const Dom &dom = p_ctx.dom;
	const NodeId parent = dom.get(p_li).parent;
	if (parent == INVALID_NODE || dom.get(parent).type != NODE_ELEMENT) {
		return;
	}
	const int step = list_item_step(dom, parent);
	int value = is_list_container(dom.get(parent).tag) ? list_reset_value(p_ctx, parent) : 0;
	for (NodeId c = dom.get(parent).first_child; c != INVALID_NODE && c != p_li; c = dom.get(c).next_sibling) {
		const ComputedStyle *cs = dom.get(c).type == NODE_ELEMENT ? p_ctx.styles.get(dom, c) : nullptr;
		if (!cs || cs->display != DISPLAY_LIST_ITEM) {
			continue;
		}
		value += step;
		const String *v = dom.get_attribute(c, SNAME("value"));
		if (v && v->is_valid_int() && dom.get(c).tag == SNAME("li")) {
			value = v->to_int();
		}
	}
	p_ctx.counters.reset(SNAME("list-item"), value, dom.get(parent).parent);
}

// The quotation marks `quotes: auto` gives a language: open and close at depth 0, then at depth 1 and deeper (what Chrome 159 draws, measured;
// a language that is not listed has English's).
static void auto_quotes(const StringName &p_lang, Vector<String> &r_marks) {
	const String lang = String(p_lang).to_lower().replace("_", "-").get_slicec('-', 0);
	const char32_t lq = 0x201C, rq = 0x201D, ls = 0x2018, rs = 0x2019;
	auto set = [&](char32_t a, char32_t b, char32_t c, char32_t d) {
		r_marks.push_back(String::chr(a));
		r_marks.push_back(String::chr(b));
		r_marks.push_back(String::chr(c));
		r_marks.push_back(String::chr(d));
	};
	if (lang == "fr") {
		set(0xAB, 0xBB, 0xAB, 0xBB);
	} else if (lang == "it" || lang == "ru" || lang == "uk" || lang == "be") {
		set(0xAB, 0xBB, lq, rq);
	} else if (lang == "de" || lang == "cs" || lang == "sk" || lang == "sl" || lang == "hr") {
		set(0x201E, lq, 0x201A, ls);
	} else if (lang == "pl") {
		set(0x201E, rq, 0xAB, 0xBB);
	} else if (lang == "nl") {
		set(ls, rs, ls, rs);
	} else if (lang == "ja" || lang == "zh-tw") {
		set(0x300C, 0x300D, 0x300E, 0x300F);
	} else {
		set(lq, rq, ls, rs);
	}
}

// The text of an open-quote or close-quote at the depth the build has reached, and the depth it leaves (CSS Content 3 section 3.1.1: an
// open-quote takes the pair of its depth, the last one for any deeper, and deepens; a close-quote lessens first, and at depth 0 shows nothing).
String quote_text(FlowCtx &p_ctx, const ComputedStyle &p_style, const StringName &p_lang, ContentItem::Kind p_kind) {
	const bool opens = p_kind == ContentItem::OPEN_QUOTE || p_kind == ContentItem::NO_OPEN_QUOTE;
	int level = 0;
	if (opens) {
		level = p_ctx.quote_depth++;
	} else {
		if (p_ctx.quote_depth == 0) {
			return String();
		}
		level = --p_ctx.quote_depth;
	}
	if (p_kind == ContentItem::NO_OPEN_QUOTE || p_kind == ContentItem::NO_CLOSE_QUOTE || p_style.inherited_text().quotes_mode == 1) {
		return String();
	}
	Vector<String> marks = p_style.inherited_text().quotes;
	if (p_style.inherited_text().quotes_mode == 0) {
		marks.clear();
		auto_quotes(p_lang, marks);
	}
	const int pairs = marks.size() / 2;
	if (pairs == 0) {
		return String();
	}
	return marks[MIN(level, pairs - 1) * 2 + (opens ? 0 : 1)];
}

// The text of a `content` value: its strings, and the counters against the ones in scope.
String evaluate_content(FlowCtx &p_ctx, const ComputedStyle &p_style, NodeId p_creator_parent) {
	if (p_style.content_items.is_empty()) {
		return p_style.content_text;
	}
	p_ctx.tree.counters_author = true;
	String text;
	// The language `quotes: auto` follows is the one in force where the quote stands: for a <q>, that of its parent (Chrome 159 ignores a
	// <q>'s own lang for its marks: <q lang="fr"> in an English paragraph keeps the English ones), for anything else its own.
	StringName quote_lang = p_style.lang;
	if (p_creator_parent != INVALID_NODE && p_ctx.dom.is_alive(p_creator_parent) && p_ctx.dom.get(p_creator_parent).tag == SNAME("q")) {
		const NodeId up = p_ctx.dom.get(p_creator_parent).parent;
		if (up != INVALID_NODE) {
			if (const ComputedStyle *ps = p_ctx.styles.get(p_ctx.dom, up)) {
				quote_lang = ps->lang;
			}
		}
	}
	for (const ContentItem &it : p_style.content_items) {
		switch (it.kind) {
			case ContentItem::TEXT:
				text += it.text;
				break;
			case ContentItem::COUNTER: {
				const String style = counter_style_lookup_name(it.style, it.style_ref);
				const int value = p_ctx.counters.value(it.name, p_creator_parent);
				text += style.is_empty() ? String() : counter_styles_of(p_ctx).representation(style, value);
				break;
			}
			case ContentItem::COUNTERS:
				text += p_ctx.counters.counters_text(it.name, it.text, counter_styles_of(p_ctx), counter_style_lookup_name(it.style, it.style_ref), p_creator_parent);
				break;
			case ContentItem::OPEN_QUOTE:
			case ContentItem::CLOSE_QUOTE:
			case ContentItem::NO_OPEN_QUOTE:
			case ContentItem::NO_CLOSE_QUOTE:
				text += quote_text(p_ctx, p_style, quote_lang, it.kind);
				break;
			case ContentItem::IMAGE:
				break;
		}
	}
	return text;
}

// An image of a `content` value or a list marker, as an inline replaced box of p_url's natural size (a denser image-set() file
// covers fewer CSS px). INVALID_BOX when it does not load. The painter finds the file in the box's anonymous style.
bool generated_image_natural(FlowCtx &p_ctx, const String &p_url, float p_resolution, Vector2 &r_size) {
	Vector2 size;
	if (svg_is_svg_path(p_url)) {
		const SvgFile *file = svg_load_file(p_url, p_ctx.eng.base_path, p_ctx.eng.gate);
		if (!file) {
			return false;
		}
		size = Vector2(file->info.width, file->info.height);
		if (size.x <= 0.0f && size.y > 0.0f && file->info.ratio > 0.0f) {
			size.x = size.y * file->info.ratio;
		} else if (size.y <= 0.0f && size.x > 0.0f && file->info.ratio > 0.0f) {
			size.y = size.x / file->info.ratio;
		}
	} else {
		Ref<Texture2D> tex = html_ui_load_image(p_url, p_ctx.eng.base_path, p_ctx.eng.gate);
		if (tex.is_null()) {
			return false;
		}
		size = Vector2(tex->get_width(), tex->get_height()) / MAX(0.01f, p_resolution);
	}
	r_size = size;
	return size.x > 0.0f && size.y > 0.0f;
}

BoxId add_generated_image(FlowCtx &p_ctx, BoxId p_parent, NodeId p_node, const ComputedStyle *p_parent_style, PseudoElement p_pseudo, const String &p_url, float p_resolution, float p_margin_end) {
	Vector2 size;
	if (!generated_image_natural(p_ctx, p_url, p_resolution, size)) {
		return INVALID_BOX;
	}
	ComputedStyle *st = p_ctx.make_anonymous_style(p_parent_style, DISPLAY_INLINE_BLOCK);
	st->generated_image_url = p_url;
	st->generated_image_resolution = p_resolution;
	st->margin[1] = Length::make_px(p_margin_end);
	BoxId id = add_box(p_ctx, BOX_REPLACED, p_node, st, p_pseudo, false);
	p_ctx.b(id).inline_level = true;
	p_ctx.b(id).intrinsic_size = size;
	p_ctx.b(id).intrinsic_ratio = size.x / size.y;
	append_child_box(p_ctx, p_parent, id);
	return id;
}

String list_marker_text(FlowCtx &p_ctx, NodeId p_li, const ComputedStyle &p_style, const ComputedStyle *p_marker_style, String *r_speech = nullptr) {
	if (p_marker_style && !p_marker_style->content_none) {
		return evaluate_content(p_ctx, *p_marker_style, p_li);
	}
	const uint8_t type = p_style.list_style_type;
	if (type == LIST_STYLE_NONE) {
		return String();
	}
	if (type == LIST_STYLE_STRING) {
		return p_style.list_style_ref;
	}
	const String name = css_counter_style_ref_name(type, p_style.list_style_ref);
	// A symbol marker shows the same bullet for every item, so it does not touch the list-item counter.
	const int value = is_symbol_list_style(type) ? 0 : p_ctx.counters.value(SNAME("list-item"), p_ctx.dom.get(p_li).parent);
	if (r_speech) {
		*r_speech = counter_styles_of(p_ctx).spoken_text(name, value);
	}
	return counter_styles_of(p_ctx).marker_text(name, value);
}

void build_children(FlowCtx &p_ctx, BoxId p_parent, NodeId p_element, bool p_parent_flex_or_grid);

BoxId build_element_box(FlowCtx &p_ctx, BoxId p_parent, NodeId p_node, const ComputedStyle *p_style, Display p_display, bool p_parent_flex_or_grid, bool p_is_root);

void build_pseudo(FlowCtx &p_ctx, BoxId p_parent, NodeId p_element, PseudoElement p_which, bool p_parent_flex_or_grid) {
	const ComputedStyle *ps = p_ctx.styles.get_pseudo(p_element, p_which);
	if (!ps || ps->content_none) {
		return;
	}
	Display d = effective_display(*ps, p_parent_flex_or_grid, false);
	if (d == DISPLAY_NONE || d == DISPLAY_CONTENTS) {
		return;
	}
	BoxType type = BOX_BLOCK_CONTAINER;
	bool inline_level = false;
	switch (d) {
		case DISPLAY_INLINE:
		case DISPLAY_RUBY:
		case DISPLAY_RUBY_BASE:
			type = BOX_INLINE;
			inline_level = true;
			break;
		case DISPLAY_INLINE_BLOCK:
			inline_level = true;
			break;
		case DISPLAY_FLEX:
			type = BOX_FLEX;
			break;
		case DISPLAY_INLINE_FLEX:
			type = BOX_FLEX;
			inline_level = true;
			break;
		case DISPLAY_GRID:
			type = BOX_GRID;
			break;
		case DISPLAY_INLINE_GRID:
			type = BOX_GRID;
			inline_level = true;
			break;
		case DISPLAY_INLINE_TABLE:
			inline_level = true;
			break;
		default:
			break;
	}
	counters_apply(p_ctx, p_element, *ps, d, p_element, false);
	const String content = evaluate_content(p_ctx, *ps, p_element);
	// A gradient as the whole of `content`: the pseudo-element is a block (or inline) box that holds an image with no size, as in Chrome
	// 159, so it has a line box of its own (an empty line is as tall as the font says) and shows the gradient over its content box only
	// where width and height give it room. Its border radius does not clip the gradient: the image is its content.
	const ContentItem *single = ps->single_content_image();
	const bool gradient_box = single && single->is_gradient();
	BoxId id = add_box(p_ctx, type, p_element, ps, p_which, false);
	p_ctx.b(id).inline_level = inline_level;
	p_ctx.b(id).content_image = gradient_box;
	p_ctx.b(id).establishes_bfc = !(d == DISPLAY_INLINE || d == DISPLAY_BLOCK || d == DISPLAY_LIST_ITEM) || ps->overflow_x == OVERFLOW_HIDDEN || ps->overflow_x == OVERFLOW_SCROLL || ps->overflow_x == OVERFLOW_AUTO || ps->position == POSITION_ABSOLUTE || ps->position == POSITION_FIXED;
	append_child_box(p_ctx, p_parent, id);
	if (gradient_box) {
		// (The image has no size, so what makes the line is the strut: a zero width space gives the box the line it has in Chrome.)
		BoxId strut = add_box(p_ctx, BOX_TEXT, INVALID_NODE, ps, p_which, true);
		p_ctx.b(strut).inline_level = true;
		p_ctx.b(strut).text = String::chr(0x200B);
		append_child_box(p_ctx, id, strut);
		return;
	}
	bool has_image = false;
	for (const ContentItem &it : ps->content_items) {
		has_image = has_image || it.kind == ContentItem::IMAGE;
	}
	if (has_image) {
		// An image among the pieces: the text of each run, then the image as an inline replaced box, in order.
		String run;
		auto flush = [&]() {
			if (!run.is_empty()) {
				BoxId t = add_box(p_ctx, BOX_TEXT, INVALID_NODE, ps, p_which, true);
				p_ctx.b(t).inline_level = true;
				p_ctx.b(t).text = run;
				append_child_box(p_ctx, id, t);
				run = String();
			}
		};
		for (const ContentItem &it : ps->content_items) {
			if (it.kind == ContentItem::IMAGE) {
				flush();
				add_generated_image(p_ctx, id, p_element, ps, p_which, it.text, it.resolution, 0.0f);
			} else {
				ComputedStyle one;
				one.content_items.push_back(it);
				run += evaluate_content(p_ctx, one, p_element);
			}
		}
		flush();
		return;
	}
	if (!content.is_empty()) {
		BoxId t = add_box(p_ctx, BOX_TEXT, INVALID_NODE, ps, p_which, true);
		p_ctx.b(t).inline_level = true;
		p_ctx.b(t).text = content;
		append_child_box(p_ctx, id, t);
	}
}

void build_list_marker(FlowCtx &p_ctx, BoxId p_item_box, NodeId p_li, const ComputedStyle *p_li_style) {
	const ComputedStyle *ms = p_ctx.styles.get_pseudo(p_li, PSEUDO_ELEMENT_MARKER);
	if (!ms) {
		ms = p_li_style;
	}
	// list-style-image: the image is the marker when it loads (7 px of padding after it, as Blink's marker has), else the type's.
	const bool has_marker_content = p_ctx.styles.get_pseudo(p_li, PSEUDO_ELEMENT_MARKER) && !p_ctx.styles.get_pseudo(p_li, PSEUDO_ELEMENT_MARKER)->content_none;
	Vector2 marker_image_size;
	if (!has_marker_content && p_li_style->inherited_text().list_style_image.image_kind == BackgroundLayer::IMAGE_URL && generated_image_natural(p_ctx, p_li_style->inherited_text().list_style_image.url, p_li_style->inherited_text().list_style_image.image_resolution, marker_image_size)) {
		const BackgroundLayer &li = p_li_style->inherited_text().list_style_image;
		const bool inside = p_li_style->list_style_position == 1;
		BoxId holder;
		if (inside) {
			holder = add_box(p_ctx, BOX_INLINE, p_li, ms, PSEUDO_ELEMENT_MARKER, false);
			p_ctx.b(holder).inline_level = true;
		} else {
			ComputedStyle *as = p_ctx.make_anonymous_style(ms, DISPLAY_BLOCK);
			as->white_space_collapse = WS_PRESERVE;
			as->text_wrap_mode = TEXT_NOWRAP;
			holder = add_box(p_ctx, BOX_BLOCK_CONTAINER, p_li, as, PSEUDO_ELEMENT_MARKER, true);
			p_ctx.b(holder).establishes_bfc = true;
			p_ctx.b(holder).has_inline_children = true;
		}
		p_ctx.b(holder).rare_mut().marker_announce = "  ";
		const ComputedStyle *holder_style = p_ctx.b(holder).style;
		add_generated_image(p_ctx, holder, p_li, holder_style, PSEUDO_ELEMENT_MARKER, li.url, li.image_resolution, 7.0f);
		append_child_box(p_ctx, p_item_box, holder);
		return;
	}
	if (!has_marker_content && (p_li_style->inherited_text().list_style_image.image_kind == BackgroundLayer::IMAGE_GRADIENT || p_li_style->inherited_text().list_style_image.image_kind == BackgroundLayer::IMAGE_SHADER)) {
		// A gradient (or a shader()) has no size: Blink makes the marker half the font's rounded ascent square (LayoutListMarkerImage::DefaultSize, so
		// 8 px for Inter at 16 px and 7 for a font whose ascent rounds to 14), sitting on the baseline with the 7 px after it that an
		// image marker has. (Probed in Chrome 159 with Inter at 17 sizes from 10 to 64 px: the parity fixture list_style_gradient_sizes.)
		const float side = p_ctx.font_metrics(*ms).ascent / 2.0f;
		const bool inside = p_li_style->list_style_position == 1;
		BoxId holder;
		if (inside) {
			holder = add_box(p_ctx, BOX_INLINE, p_li, ms, PSEUDO_ELEMENT_MARKER, false);
			p_ctx.b(holder).inline_level = true;
		} else {
			ComputedStyle *as = p_ctx.make_anonymous_style(ms, DISPLAY_BLOCK);
			as->white_space_collapse = WS_PRESERVE;
			as->text_wrap_mode = TEXT_NOWRAP;
			holder = add_box(p_ctx, BOX_BLOCK_CONTAINER, p_li, as, PSEUDO_ELEMENT_MARKER, true);
			p_ctx.b(holder).establishes_bfc = true;
			p_ctx.b(holder).has_inline_children = true;
		}
		p_ctx.b(holder).rare_mut().marker_announce = "  ";
		ComputedStyle *st = p_ctx.make_anonymous_style(p_ctx.b(holder).style, DISPLAY_INLINE_BLOCK);
		st->misc_mut().generated_gradient = p_li_style->inherited_text().list_style_image;
		st->margin[1] = Length::make_px(7.0f);
		BoxId id = add_box(p_ctx, BOX_REPLACED, p_li, st, PSEUDO_ELEMENT_MARKER, false);
		p_ctx.b(id).inline_level = true;
		p_ctx.b(id).intrinsic_size = Vector2(side, side);
		p_ctx.b(id).intrinsic_ratio = 1.0f;
		append_child_box(p_ctx, holder, id);
		append_child_box(p_ctx, p_item_box, holder);
		return;
	}
	String speech;
	String text = list_marker_text(p_ctx, p_li, *p_li_style, p_ctx.styles.get_pseudo(p_li, PSEUDO_ELEMENT_MARKER), &speech);
	if (text.is_empty()) {
		return;
	}
	const String announce = speech.is_empty() ? text : speech;
	// An image that did not load still makes the marker an image marker in Blink (probed at 10, 16 and 32 px): the type's marker is drawn
	// as usual, but an inside one has the image marker's margins (none before, 7 px after) in place of its own, so a symbol is
	// (ascent * 2/3 + 1) / 2 + 2 + 7 wide and a text marker is 7 px wider than the type's. An outside marker is unchanged.
	const bool failed_image = !has_marker_content && p_li_style->inherited_text().list_style_image.image_kind == BackgroundLayer::IMAGE_URL;
	// disc, circle and square are shapes in Blink (ListMarkerPainter::PaintSymbol), never a glyph: the text box keeps the bullet for the
	// layout, and paint draws the shape from the font's rounded ascent.
	const uint8_t symbol_shape = !has_marker_content && p_li_style->list_style_type <= 2 ? (uint8_t)(p_li_style->list_style_type + 1) : 0;
	String symbol_text; // the bullet text of a shape marker, kept on its box
	const int symbol_ascent = symbol_shape ? (int)p_ctx.font_metrics(*ms).ascent : 0;
	if (p_li_style->list_style_position == 1) {
		// inside: the first inline child of the item.
		const ComputedStyle *inl_style = ms;
		if (failed_image && !is_symbol_list_style(p_li_style->list_style_type)) {
			ComputedStyle *is = p_ctx.make_anonymous_style(ms, DISPLAY_INLINE);
			is->margin[1] = Length::make_px(7.0f);
			inl_style = is;
		}
		if (is_symbol_list_style(p_li_style->list_style_type)) {
			// A symbol marker is as wide as Blink makes it: the bullet (ascent * 2/3 + 1) / 2 + 2 wide, a -1 start margin and
			// a font-size end margin (measured against Chrome at 10, 16 and 24 px). Draw the bullet alone and let the
			// margin make up the width.
			text = text.substr(0, 1);
			FontMetricsPx fm = p_ctx.font_metrics(*ms);
			int asc = (int)fm.ascent;
			float symbol_w = (float)(((asc * 2 / 3) + 1) / 2 + 2);
			float bullet_w = fm.font.is_valid() ? fm.font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, fm.size).x * ms->font_size / (float)fm.size : symbol_w;
			if (symbol_shape) {
				// The shape is drawn from the box's start, so the box holds a zero width space for the line and the margin makes the whole width
				// (a glyph's own advance, which the font and the size round their own way, is no part of it).
				symbol_text = text;
				text = String::chr(0x200B);
				bullet_w = 0.0f;
			}
			ComputedStyle *is = p_ctx.make_anonymous_style(ms, DISPLAY_INLINE);
			// A disclosure triangle is a text marker in Blink ("▸ " in a fallback font, the 16.94 px of Chrome at 16 px, plus the glyph box the shaper adds); its advance is
			// fixed here so it does not depend on which font the platform falls back to.
			float total = symbol_w - 1.0f + ms->font_size;
			if (p_li_style->list_style_type >= 13 && p_li_style->list_style_type <= 14) {
				total = ms->font_size * 1.1192f;
			} else if (failed_image) {
				total = symbol_w + 7.0f;
			}
			// (The inline end: the right of a left to right line, the left of a right to left one, the bottom of a vertical one.)
			const int end_side = ms->writing_mode == WRITING_MODE_SIDEWAYS_LR ? 0 : (ms->writing_mode != WRITING_MODE_HORIZONTAL_TB ? 2 : (ms->direction == DIRECTION_RTL ? 3 : 1));
			is->margin[end_side] = Length::make_px(failed_image ? total - bullet_w : MAX(0.0f, total - bullet_w)); // (A glyph wider than the bullet Blink draws is pulled in.)
			inl_style = is;
		}
		BoxId inl = add_box(p_ctx, BOX_INLINE, p_li, inl_style, PSEUDO_ELEMENT_MARKER, false);
		p_ctx.b(inl).inline_level = true;
		p_ctx.b(inl).rare_mut().marker_announce = announce;
		const ComputedStyle *text_style = ms;
		if (is_numeric_list_style(p_li_style->list_style_type)) {
			ComputedStyle *tn = p_ctx.make_anonymous_style(ms, DISPLAY_INLINE);
			add_tabular_nums(*tn);
			text_style = tn;
		}
		BoxId t = add_box(p_ctx, BOX_TEXT, INVALID_NODE, text_style, PSEUDO_ELEMENT_MARKER, true);
		p_ctx.b(t).inline_level = true;
		p_ctx.b(t).text = text;
		p_ctx.b(t).marker_shape = symbol_shape;
		p_ctx.b(t).rare_mut().marker_symbol = symbol_text;
		p_ctx.b(t).rare_mut().marker_ascent = symbol_ascent;
		p_ctx.b(t).rare_mut().marker_start_shift = -1.0f; // (Blink's fragment starts 1 px before the box here: its start margin is -1, ours is in the end margin)
		append_child_box(p_ctx, inl, t);
		append_child_box(p_ctx, p_item_box, inl);
	} else {
		ComputedStyle *as = p_ctx.make_anonymous_style(ms, DISPLAY_BLOCK);
		as->white_space_collapse = WS_PRESERVE; // Never collapse or wrap the marker.
		as->text_wrap_mode = TEXT_NOWRAP;
		if (is_numeric_list_style(p_li_style->list_style_type)) {
			add_tabular_nums(*as);
		}
		if (symbol_shape) {
			// Blink's outside symbol marker: its fragment starts (ascent * 2 / 3 + 7 + 1) before the item's content, so the box is that wide
			// (the bullet's own advance, which a glyph would give it, is no part of the shape).
			// (The style is the physical one: in a vertical flow the line runs along the height.)
			(ms->writing_mode == WRITING_MODE_HORIZONTAL_TB ? as->width : as->height) = Length::make_px((float)(symbol_ascent * 2 / 3 + 8));
			symbol_text = text;
			text = String::chr(0x200B);
		}
		BoxId blk = add_box(p_ctx, BOX_BLOCK_CONTAINER, p_li, as, PSEUDO_ELEMENT_MARKER, true);
		p_ctx.b(blk).establishes_bfc = true;
		p_ctx.b(blk).has_inline_children = true;
		p_ctx.b(blk).rare_mut().marker_announce = announce;
		BoxId t = add_box(p_ctx, BOX_TEXT, INVALID_NODE, as, PSEUDO_ELEMENT_MARKER, true);
		p_ctx.b(t).inline_level = true;
		p_ctx.b(t).text = text;
		p_ctx.b(t).marker_shape = symbol_shape;
		p_ctx.b(t).rare_mut().marker_symbol = symbol_text;
		p_ctx.b(t).rare_mut().marker_ascent = symbol_ascent;
		append_child_box(p_ctx, blk, t);
		append_child_box(p_ctx, p_item_box, blk);
	}
}

// The piece of a split inline that currently receives content (the box itself when it was never split).
BoxId split_tail_of(FlowCtx &p_ctx, BoxId p_box) {
	const Box &bx = p_ctx.b(p_box);
	BoxId primary = bx.split_primary != INVALID_BOX ? bx.split_primary : p_box;
	BoxId tail = p_ctx.b(primary).split_tail;
	return tail != INVALID_BOX ? tail : p_box;
}

// A block-level child of an inline box (CSS 2 section 9.2.1.1): the inline boxes from the child up to the enclosing block
// container are broken, the block becomes a sibling of the topmost piece in that container, and a new piece of every
// broken inline (no start edge; the broken one loses its end edge) follows it and receives the rest of the content.
// Returns the innermost new piece, where the caller continues.
BoxId hoist_block(FlowCtx &p_ctx, BoxId p_inline, NodeId p_node, const ComputedStyle *p_style, Display p_display) {
	LocalVector<BoxId> chain; // innermost first
	BoxId a = p_inline;
	while (a != INVALID_BOX && p_ctx.b(a).type == BOX_INLINE && p_ctx.b(a).pseudo == PSEUDO_ELEMENT_NONE && !p_ctx.b(a).anonymous) {
		chain.push_back(a);
		a = p_ctx.b(a).parent;
	}
	BoxId container = a;
	if (container == INVALID_BOX) {
		return INVALID_BOX;
	}
	BoxId blk = build_element_box(p_ctx, container, p_node, p_style, p_display, false, false);
	BoxId above = container;
	BoxId innermost = p_inline;
	for (int i = (int)chain.size() - 1; i >= 0; i--) {
		Box &old = p_ctx.b(chain[i]);
		old.no_end_edge = true;
		BoxId primary = old.split_primary != INVALID_BOX ? old.split_primary : chain[i];
		BoxId piece = add_box(p_ctx, BOX_INLINE, old.node, old.style, PSEUDO_ELEMENT_NONE, false);
		Box &pb = p_ctx.b(piece);
		pb.inline_level = true;
		pb.split_primary = primary;
		pb.no_start_edge = true;
		p_ctx.b(primary).split_tail = piece;
		append_child_box(p_ctx, above, piece);
		LocalVector<BoxId> &group = p_ctx.tree.split_groups[primary];
		group.push_back(piece);
		if (blk != INVALID_BOX) {
			group.push_back(blk);
		}
		above = piece;
		innermost = piece;
	}
	return innermost;
}

BoxId build_element_box_inner(FlowCtx &p_ctx, BoxId p_parent, NodeId p_node, const ComputedStyle *p_style, Display p_display, bool p_parent_flex_or_grid, bool p_is_root);
bool is_ignorable_whitespace_box(FlowCtx &p_ctx, BoxId p_box);

// CSS Ruby 1: the children of a <ruby> (display: ruby) are grouped in ruby columns, each an atomic inline holding a base (the inline
// content before an annotation, in an anonymous block) and the annotation after it (a <rt>, display: ruby-text, a block). A run of
// base content with no annotation after it is a column of its own, and a ruby with no annotation at all stays inline text.
void restructure_ruby(FlowCtx &p_ctx, BoxId p_ruby) {
	LocalVector<BoxId> kids;
	for (BoxId c = p_ctx.b(p_ruby).first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
		kids.push_back(c);
	}
	bool any_annotation = false;
	for (BoxId k : kids) {
		const Box &kb = p_ctx.b(k);
		any_annotation = any_annotation || (kb.style && kb.type != BOX_TEXT && kb.style->display == DISPLAY_RUBY_TEXT);
	}
	if (!any_annotation) {
		return;
	}
	const ComputedStyle *ruby_style = p_ctx.b(p_ruby).style;
	LocalVector<BoxId> columns;
	LocalVector<BoxId> run;
	auto flush = [&](BoxId p_annotation) {
		bool real = false; // a run of nothing but collapsible white space makes no column
		for (BoxId r : run) {
			real = real || !is_ignorable_whitespace_box(p_ctx, r);
		}
		if (!real && p_annotation == INVALID_BOX) {
			run.clear();
			return;
		}
		ComputedStyle *column_style = p_ctx.make_anonymous_style(ruby_style, DISPLAY_INLINE_BLOCK);
		BoxId column = add_box(p_ctx, BOX_BLOCK_CONTAINER, INVALID_NODE, column_style, PSEUDO_ELEMENT_NONE, true);
		p_ctx.b(column).inline_level = true;
		p_ctx.b(column).establishes_bfc = true;
		p_ctx.b(column).ruby = 1;
		LocalVector<BoxId> parts;
		if (real) {
			ComputedStyle *base_style = p_ctx.make_anonymous_style(ruby_style, DISPLAY_BLOCK);
			BoxId base = add_box(p_ctx, BOX_BLOCK_CONTAINER, INVALID_NODE, base_style, PSEUDO_ELEMENT_NONE, true);
			p_ctx.b(base).establishes_bfc = true;
			p_ctx.b(base).ruby = 2;
			relink_children(p_ctx, base, run);
			parts.push_back(base);
		}
		if (p_annotation != INVALID_BOX) {
			parts.push_back(p_annotation);
		}
		relink_children(p_ctx, column, parts);
		columns.push_back(column);
		run.clear();
	};
	for (BoxId k : kids) {
		const Box &kb = p_ctx.b(k);
		if (kb.style && kb.type != BOX_TEXT && kb.style->display == DISPLAY_RUBY_TEXT) {
			flush(k);
		} else {
			run.push_back(k);
		}
	}
	flush(INVALID_BOX);
	relink_children(p_ctx, p_ruby, columns);
}

BoxId build_element_box(FlowCtx &p_ctx, BoxId p_parent, NodeId p_node, const ComputedStyle *p_style, Display p_display, bool p_parent_flex_or_grid, bool p_is_root) {
	if (p_ctx.record_counters) {
		p_ctx.counters_record(p_node, false);
	}
	counters_enter(p_ctx, p_node, *p_style, p_display);
	BoxId id = build_element_box_inner(p_ctx, p_parent, p_node, p_style, p_display, p_parent_flex_or_grid, p_is_root);
	counters_leave(p_ctx);
	if (p_ctx.record_counters) {
		p_ctx.counters_record(p_node, true);
	}
	if (id != INVALID_BOX && p_ctx.b(id).type != BOX_REPLACED) {
		// The resize corner of a scrollable box (view/form_parts.cpp) is a fixed box beside it, not inside what scrolls.
		const Dom &dom = p_ctx.dom;
		for (NodeId c = dom.get(p_node).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (dom.get(c).internal && dom.get(c).tag == SNAME("-godot-pe-resizer")) {
				const ComputedStyle *cs = p_ctx.styles.get(dom, c);
				if (cs && cs->display != DISPLAY_NONE) {
					build_element_box(p_ctx, split_tail_of(p_ctx, p_parent), c, cs, effective_display(*cs, p_parent_flex_or_grid, false), p_parent_flex_or_grid, false);
				}
			}
		}
	}
	return id;
}

// A date or time field's edit area is as wide as the widest values its fields can hold (Blink's DateTimeEditElement::CustomStyleForLayoutObject
// sums each field's maximum width, its padding and the separators' text, and rounds the sum up to a whole pixel): this returns that width,
// less the area's own padding along the line. The view lists what a field must have room for in `data-godot-widest` ('|' between the strings).
// The area takes it as its minimum size along the line (the fields keep their natural widths: the room goes after the last one), not as
// padding added to the shown values' width, which is a little off Chrome's wherever the laid-out text differs from the linear widths
// (a pair kerned across two fields).
float datetime_edit_extent(FlowCtx &p_ctx, NodeId p_edit, const ComputedStyle &p_style) {
	const Dom &dom = p_ctx.dom;
	FontMetricsPx fm = p_ctx.font_metrics(p_style);
	if (fm.font.is_null()) {
		return 0.0f;
	}
	auto width_of = [&](const String &p_text) {
		return fm.font->get_string_size(p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, 1000).x * (Math::floor(p_style.font_size * 64.0f) / 64.0f) / 1000.0f; // Skia sizes in 26.6 fixed point
	};
	float widest = 0.0f;
	for (NodeId c = dom.get(p_edit).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		if (dom.get(c).type != NODE_ELEMENT || !dom.get(c).internal) {
			continue;
		}
		const ComputedStyle *cs = p_ctx.styles.get(dom, c);
		if (!cs || cs->display == DISPLAY_NONE) {
			continue;
		}
		String text;
		for (NodeId t = dom.get(c).first_child; t != INVALID_NODE; t = dom.get(t).next_sibling) {
			if (dom.get(t).type == NODE_TEXT) {
				text += dom.get(t).text;
			}
		}
		const float pad = frame_vertical(frame_of_writing_mode(p_style.writing_mode)) ? cs->padding[0].px + cs->padding[2].px : cs->padding[1].px + cs->padding[3].px; // along the line
		float w = width_of(text);
		const String *candidates = dom.get_attribute(c, SNAME("data-godot-widest"));
		if (candidates) {
			for (const String &cand : candidates->split("|")) {
				w = MAX(w, width_of(cand));
			}
		}
		widest += w + pad;
	}

	// Blink rounds the sum up to a whole pixel. This font's widths are a few hundredths of a pixel off Skia's per string, so a sum within
	// 0.08 px above a whole pixel stays on it.
	// (The area's own padding along the line, which a horizontal one has none of, is part of the room Chrome gives it.)
	const float own_padding = frame_vertical(frame_of_writing_mode(p_style.writing_mode)) ? p_style.padding[0].px + p_style.padding[2].px : 0.0f;
	return MAX(0.0f, Math::ceil(widest - 0.08f) - own_padding);
}

BoxId build_element_box_inner(FlowCtx &p_ctx, BoxId p_parent, NodeId p_node, const ComputedStyle *p_style, Display p_display, bool p_parent_flex_or_grid, bool p_is_root) {
	const Dom &dom = p_ctx.dom;
	const StringName &tag = dom.get(p_node).tag;
	bool replaced = is_replaced_element(dom, p_node);
	if (replaced && tag == SNAME("input") && attr_or_empty(dom, p_node, "type").to_lower() == "hidden") {
		return INVALID_BOX;
	}
	// `content: <image>` on an element that is not already a replaced one: it is replaced by the image (what it has inside is not shown).
	const bool content_image = !replaced && !dom.get(p_node).internal && p_style->single_content_image() != nullptr;
	replaced = replaced || content_image;
	// A broken <img> with alt text is not a replaced element: it shows the broken image icon and the text (Chrome).
	String alt_text;
	if (replaced && tag == SNAME("img") && img_is_broken(p_ctx, p_node)) {
		alt_text = dom.get_display_attribute(p_node, SNAME("alt"));
		if (!alt_text.strip_edges().is_empty()) {
			replaced = false;
			if (p_display != DISPLAY_INLINE) {
				// A box of its own clips what does not fit it.
				ComputedStyle *clipped = memnew(ComputedStyle);
				*clipped = *p_style;
				clipped->overflow_x = OVERFLOW_CLIP; // (clip keeps the baseline of the content: not a scroll container)
				clipped->overflow_y = OVERFLOW_CLIP;
				p_ctx.tree.anonymous_styles.push_back(clipped);
				p_style = clipped;
			}
		} else {
			alt_text = String();
		}
	}
	// A list box's rows scroll in its list part, which takes the select's overflow (Chrome's select is the scroller itself, so the author's
	// overflow decides its bars): the select's own box is not a scroll container.
	if (tag == SNAME("select") && !dom.get(p_node).internal && (p_style->overflow_x != OVERFLOW_VISIBLE || p_style->overflow_y != OVERFLOW_VISIBLE)) {
		const String *size_attr = dom.get_attribute(p_node, SNAME("size"));
		if (dom.has_attribute(p_node, SNAME("multiple")) || (size_attr && size_attr->strip_edges().is_valid_int() && size_attr->strip_edges().to_int() > 1)) {
			ComputedStyle *plain = memnew(ComputedStyle);
			*plain = *p_style;
			plain->overflow_x = OVERFLOW_VISIBLE;
			plain->overflow_y = OVERFLOW_VISIBLE;
			p_ctx.tree.anonymous_styles.push_back(plain);
			p_style = plain;
		}
	}
	Display d = p_display;
	BoxType type = BOX_BLOCK_CONTAINER;
	bool inline_level = false;
	switch (d) {
		case DISPLAY_INLINE:
		case DISPLAY_RUBY:
		case DISPLAY_RUBY_BASE:
			type = BOX_INLINE;
			inline_level = true;
			break;
		case DISPLAY_INLINE_BLOCK:
			inline_level = true;
			break;
		case DISPLAY_FLEX:
			type = BOX_FLEX;
			break;
		case DISPLAY_INLINE_FLEX:
			type = BOX_FLEX;
			inline_level = true;
			break;
		case DISPLAY_GRID:
			type = BOX_GRID;
			break;
		case DISPLAY_INLINE_GRID:
			type = BOX_GRID;
			inline_level = true;
			break;
		case DISPLAY_INLINE_TABLE:
			inline_level = true;
			break;
		default:
			break;
	}
	if (replaced) {
		type = BOX_REPLACED;
	}
	BoxId id = add_box(p_ctx, type, p_node, p_style, PSEUDO_ELEMENT_NONE, false);
	p_ctx.b(id).content_image = content_image;
	{
		Box &bx = p_ctx.b(id);
		bx.inline_level = inline_level;
		// A <fieldset> is a block formatting context root (HTML 15.3.15): the margin of its last child stays inside it.
		bx.establishes_bfc = p_is_root || box_establishes_bfc(*p_style, d, p_parent_flex_or_grid) || (p_node != INVALID_NODE && p_ctx.dom.get(p_node).tag == SNAME("fieldset"));
	}
	p_ctx.tree.node_to_box[p_node] = id;
	p_ctx.b(id).top_layer = (dom.get(p_node).state & STATE_TOP_LAYER) != 0;
	if (tag == SNAME("input") && !replaced) {
		const String input_type = attr_or_empty(dom, p_node, "type").to_lower();
		p_ctx.b(id).border_edge_baseline = input_type == "checkbox" || input_type == "radio" || input_type == "range";
	}
	append_child_box(p_ctx, p_parent, id);
	if (!p_parent_flex_or_grid && p_style->float_side != 0 && p_style->position != POSITION_ABSOLUTE && p_style->position != POSITION_FIXED) {
		// Block layout looks ahead for floats in a subtree only where there are some.
		for (BoxId a = p_parent; a != INVALID_BOX; a = p_ctx.b(a).parent) {
			p_ctx.b(a).contains_float = true;
			if (p_ctx.b(a).establishes_bfc && p_ctx.b(a).type != BOX_INLINE) {
				break; // (an inline box has no formatting context of its own in layout, whatever its style says: its floats go to the block around it)
			}
		}
	}

	if (!alt_text.is_empty()) {
		build_alt_fallback(p_ctx, id, p_node, alt_text, p_style);
		return id;
	}
	if (replaced) {
		compute_replaced_intrinsics(p_ctx, id, p_node);
		// A replaced box has no children of its own: the parts of the control that show beside it (its validation message, which
		// is a fixed box) are laid out as its siblings.
		for (NodeId c = dom.get(p_node).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (!dom.get(c).internal || dom.get(c).type != NODE_ELEMENT) {
				continue;
			}
			const ComputedStyle *cs = p_ctx.styles.get(dom, c);
			if (cs && cs->display != DISPLAY_NONE) {
				if (tag == SNAME("input") && cs->position == POSITION_ABSOLUTE) {
					// The number spin button, the search cancel button: positioned against the field's content box, so boxes of the
					// field itself (it is their containing block), laid out and moved with it.
					p_ctx.b(id).field_parts = true;
					build_element_box(p_ctx, id, c, cs, effective_display(*cs, false, false), false, false);
				} else if (tag == SNAME("video")) {
					// The control bar: the video's own children, laid out over its picture against its box (a positioned containing block).
					build_element_box(p_ctx, id, c, cs, effective_display(*cs, false, false), false, false);
				} else {
					build_element_box(p_ctx, p_parent, c, cs, effective_display(*cs, p_parent_flex_or_grid, false), p_parent_flex_or_grid, false);
				}
			}
		}
		return id;
	}
	if (tag == SNAME("br")) {
		p_ctx.b(id).type = BOX_LINE_BREAK;
		p_ctx.b(id).inline_level = true;
		return id;
	}
	if (tag == SNAME("wbr")) {
		p_ctx.b(id).type = BOX_TEXT;
		p_ctx.b(id).inline_level = true;
		p_ctx.b(id).text = String::chr(0x200B);
		return id;
	}

	bool flex_or_grid = type == BOX_FLEX || type == BOX_GRID;
	if (d == DISPLAY_LIST_ITEM) {
		build_list_marker(p_ctx, id, p_node, p_style);
	}
	if (tag == SNAME("-godot-pe-datetime-edit") && dom.get(p_node).internal) {
		const float extent = datetime_edit_extent(p_ctx, p_node, *p_style);
		if (extent > 0.0f) {
			ComputedStyle *sized = memnew(ComputedStyle);
			*sized = *p_style;
			// the room goes after the last field: at the right of a horizontal area, at the bottom of one that runs down the page (the top in
			// sideways-lr, and when the direction is right to left), where the fields' own start is
			Length &min_along = frame_vertical(frame_of_writing_mode(p_style->writing_mode)) ? sized->min_height : sized->min_width;
			min_along = Length::make_px(extent);
			p_ctx.tree.anonymous_styles.push_back(sized);
			p_ctx.b(id).style = sized;
		}
	}
	build_pseudo(p_ctx, id, p_node, PSEUDO_ELEMENT_BEFORE, flex_or_grid);
	build_children(p_ctx, id, p_node, flex_or_grid);
	build_pseudo(p_ctx, split_tail_of(p_ctx, id), p_node, PSEUDO_ELEMENT_AFTER, flex_or_grid);
	if (d == DISPLAY_RUBY) {
		restructure_ruby(p_ctx, id);
	} else if (d == DISPLAY_RUBY_TEXT) {
		p_ctx.b(id).establishes_bfc = true;
		p_ctx.b(id).ruby = 3;
	}
	return id;
}

// p_details_pass: 0 everything; for a <details> that has a ::details-content box (it always has): 1 builds only its first <summary>, 2 builds the rest (the content), into the box.
void build_children_in_scope(FlowCtx &p_ctx, BoxId p_parent_in, NodeId p_element, bool p_parent_flex_or_grid, int p_details_pass = 0);

// ---- White space that gets no box (task 697) ----
// The builder used to make a box for every text node and let fix_up_container() drop the ones that are only collapsible white space in a
// place where it generates nothing: between blocks, at the edge of a block that holds blocks, between the items of a flex or grid
// container, between the parts of a table. A box is 1.1 KB, and a flex container made an anonymous block and a style for the run too.
// These helpers say, when the text node is met, that the fix-up is certain to drop it, so none is made. Where they are not certain (a
// neighbour that is not a plain block in flow, a text node beside it, anything that is not white-space: normal) the box is made as before.

// Whether a text node of white space is dropped in a table, row group, row or column group (fix_up_table_container(), and the column group case).
bool parent_drops_all_white_space(FlowCtx &p_ctx, BoxId p_parent) {
	const Box &pb = p_ctx.b(p_parent);
	if (pb.type != BOX_BLOCK_CONTAINER || !pb.style || pb.pseudo != PSEUDO_ELEMENT_NONE) {
		return false;
	}
	const Display td = pb.style->display;
	return td == DISPLAY_TABLE || td == DISPLAY_INLINE_TABLE || td == DISPLAY_TABLE_ROW_GROUP || td == DISPLAY_TABLE_HEADER_GROUP || td == DISPLAY_TABLE_FOOTER_GROUP || td == DISPLAY_TABLE_ROW || td == DISPLAY_TABLE_COLUMN_GROUP;
}

// Whether the child element makes exactly one box, a plain block-level box in the flow (a block, flex, grid, flow-root, list-item or table
// box that is not positioned, floated, replaced, in the top layer or a part of a control): what ends a run of inline content.
bool makes_plain_block_in_flow(FlowCtx &p_ctx, NodeId p_child) {
	const Dom &dom = p_ctx.dom;
	const Node &cn = dom.get(p_child);
	if (cn.type != NODE_ELEMENT || cn.internal || (cn.state & STATE_TOP_LAYER) != 0) {
		return false;
	}
	const ComputedStyle *cs = p_ctx.styles.get(dom, p_child);
	if (!cs || cs->position == POSITION_ABSOLUTE || cs->position == POSITION_FIXED || cs->float_side != 0 || cs->writing_mode != WRITING_MODE_HORIZONTAL_TB || cs->single_content_image() != nullptr || cs->uses_anchor_positioning()) {
		return false;
	}
	const Display d = effective_display(*cs, false, false);
	if (d != DISPLAY_BLOCK && d != DISPLAY_FLEX && d != DISPLAY_GRID && d != DISPLAY_FLOW_ROOT && d != DISPLAY_LIST_ITEM && d != DISPLAY_TABLE) {
		return false;
	}
	const StringName &tag = cn.tag;
	return !is_replaced_element(dom, p_child) && tag != SNAME("br") && tag != SNAME("wbr") && tag != SNAME("select") && tag != SNAME("details") && tag != SNAME("summary") && tag != SNAME("input") && tag != SNAME("button") && tag != SNAME("textarea") && tag != SNAME("img");
}

// Whether the child element, met next in a flex or grid container, closes the run of text before it: it makes a box (or a part of the
// container's own) and is not display: none or contents.
bool ws_neighbour_ends_run(FlowCtx &p_ctx, NodeId p_child) {
	const Node &cn = p_ctx.dom.get(p_child);
	const ComputedStyle *cs = cn.type == NODE_ELEMENT && !cn.internal ? p_ctx.styles.get(p_ctx.dom, p_child) : nullptr;
	if (!cs) {
		return false;
	}
	const Display d = effective_display(*cs, true, false);
	return d != DISPLAY_NONE && d != DISPLAY_CONTENTS;
}

// Whether the box built last in p_parent is a plain block-level box in the flow of an element (or there is none: the start of the box).
bool last_box_is_plain_block_or_none(FlowCtx &p_ctx, BoxId p_parent) {
	const BoxId last = p_ctx.b(p_parent).last_child;
	if (last == INVALID_BOX) {
		return true;
	}
	const Box &lb = p_ctx.b(last);
	return lb.style && lb.node != INVALID_NODE && !lb.anonymous && lb.pseudo == PSEUDO_ELEMENT_NONE && !lb.inline_level && (lb.type == BOX_BLOCK_CONTAINER || lb.type == BOX_FLEX || lb.type == BOX_GRID) && lb.style->position != POSITION_ABSOLUTE && lb.style->position != POSITION_FIXED && lb.style->float_side == 0 && !lb.top_layer;
}

// The children of an element with style containment see none of the counters outside it and leave none behind (its own ::before and
// ::after, built by the caller, are outside that scope: Chrome 159 shows the element's own counter-increment in its ::before).
void build_children(FlowCtx &p_ctx, BoxId p_parent_in, NodeId p_element, bool p_parent_flex_or_grid) {
	const ComputedStyle *own = p_ctx.dom.get(p_element).type == NODE_ELEMENT && !p_ctx.dom.get(p_element).internal ? p_ctx.styles.get(p_ctx.dom, p_element) : nullptr;
	const bool isolate = own && counters_contained(*own) && own->display != DISPLAY_CONTENTS;
	const int quote_depth = p_ctx.quote_depth; // style containment keeps the depth inside it from reaching what follows (it starts from the outer one)
	if (isolate) {
		p_ctx.counters.push_isolated_frame();
	}
	build_children_in_scope(p_ctx, p_parent_in, p_element, p_parent_flex_or_grid);
	if (isolate) {
		p_ctx.counters.pop_frame();
		p_ctx.quote_depth = quote_depth;
	}
}

// The box of a details element's ::details-content (CSS Pseudo 4): a block (or what its display says) after the summary that holds the rest of the children.
// INVALID_BOX when its display is none (the content is not shown) or contents (the caller builds the content into the details box itself).
BoxId build_details_content_box(FlowCtx &p_ctx, BoxId p_parent, NodeId p_element, const ComputedStyle *p_style, bool p_parent_flex_or_grid) {
	const Display d = effective_display(*p_style, p_parent_flex_or_grid, false);
	if (d == DISPLAY_NONE || d == DISPLAY_CONTENTS) {
		return INVALID_BOX;
	}
	BoxType type = BOX_BLOCK_CONTAINER;
	bool inline_level = false;
	switch (d) {
		case DISPLAY_INLINE:
			type = BOX_INLINE;
			inline_level = true;
			break;
		case DISPLAY_INLINE_BLOCK:
			inline_level = true;
			break;
		case DISPLAY_FLEX:
			type = BOX_FLEX;
			break;
		case DISPLAY_INLINE_FLEX:
			type = BOX_FLEX;
			inline_level = true;
			break;
		case DISPLAY_GRID:
			type = BOX_GRID;
			break;
		case DISPLAY_INLINE_GRID:
			type = BOX_GRID;
			inline_level = true;
			break;
		case DISPLAY_INLINE_TABLE:
			inline_level = true;
			break;
		default:
			break;
	}
	BoxId id = add_box(p_ctx, type, p_element, p_style, PSEUDO_ELEMENT_DETAILS_CONTENT, false);
	p_ctx.b(id).inline_level = inline_level;
	p_ctx.b(id).establishes_bfc = !(d == DISPLAY_INLINE || d == DISPLAY_BLOCK || d == DISPLAY_LIST_ITEM) || p_style->overflow_x == OVERFLOW_HIDDEN || p_style->overflow_x == OVERFLOW_SCROLL || p_style->overflow_x == OVERFLOW_AUTO || p_style->overflow_x == OVERFLOW_CLIP || p_style->overflow_y == OVERFLOW_HIDDEN || p_style->overflow_y == OVERFLOW_SCROLL || p_style->overflow_y == OVERFLOW_AUTO || p_style->overflow_y == OVERFLOW_CLIP;
	append_child_box(p_ctx, p_parent, id);
	return id;
}

void build_children_in_scope(FlowCtx &p_ctx, BoxId p_parent_in, NodeId p_element, bool p_parent_flex_or_grid, int p_details_pass) {
	const Dom &dom = p_ctx.dom;
	if (p_details_pass == 0 && dom.get(p_element).tag == SNAME("details") && !dom.get(p_element).internal) {
		const ComputedStyle *content_style = p_ctx.styles.get_pseudo(p_element, PSEUDO_ELEMENT_DETAILS_CONTENT);
		if (content_style) {
			// The summary, then the box of ::details-content with everything else in it (a closed one is empty: its content is skipped, its padding and border are not).
			build_children_in_scope(p_ctx, p_parent_in, p_element, p_parent_flex_or_grid, 1);
			const BoxId wrap = build_details_content_box(p_ctx, split_tail_of(p_ctx, p_parent_in), p_element, content_style, p_parent_flex_or_grid);
			if (wrap != INVALID_BOX) {
				if (dom.has_attribute(p_element, SNAME("open"))) {
					const BoxType wt = p_ctx.b(wrap).type;
					build_children_in_scope(p_ctx, wrap, p_element, wt == BOX_FLEX || wt == BOX_GRID, 2);
				}
			} else if (effective_display(*content_style, p_parent_flex_or_grid, false) == DISPLAY_CONTENTS && dom.has_attribute(p_element, SNAME("open"))) {
				build_children_in_scope(p_ctx, p_parent_in, p_element, p_parent_flex_or_grid, 2);
			}
			return;
		}
	}
	BoxId p_parent = p_parent_in;
	BoxId open_run = INVALID_BOX; // flex/grid: the anonymous item collecting the current run of text
	// Which children become boxes. A select shows its own parts, or (a list box, or its picker, which is a part of its own)
	// its options; an option is not part of what the select lays out otherwise.
	enum ChildMode { CHILDREN_ALL,
		CHILDREN_PUBLIC,
		CHILDREN_INTERNAL } mode = CHILDREN_ALL;
	NodeId select_button = INVALID_NODE; // base-select: the author's <button> is the select's face
	if (dom.get(p_element).tag == SNAME("select")) {
		mode = CHILDREN_INTERNAL;
		const ComputedStyle *sel_style = p_ctx.styles.get(dom, p_element);
		if (sel_style && sel_style->appearance == 2) {
			for (NodeId c = dom.get(p_element).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
				if (!dom.get(c).internal && dom.get(c).type == NODE_ELEMENT && dom.get(c).tag == SNAME("button")) {
					select_button = c;
					break;
				}
			}
		}
	} else if (dom.get(p_element).internal && dom.get(p_element).parent != INVALID_NODE && dom.get(dom.get(p_element).parent).tag == SNAME("select") && (dom.get(p_element).tag == SNAME("-godot-pe-picker") || dom.get(p_element).tag == SNAME("-godot-pe-select-list"))) {
		mode = CHILDREN_PUBLIC;
		p_element = dom.get(p_element).parent; // The picker (or the list of a list box) holds the options of its select.
	}
	// A closed <details> shows its first <summary> and nothing else (HTML 15.4.3).
	NodeId only_child = INVALID_NODE;
	NodeId first_summary = INVALID_NODE; // p_details_pass: which child is the summary
	if (p_details_pass != 0) {
		for (NodeId c = dom.get(p_element).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (dom.get(c).type == NODE_ELEMENT && dom.get(c).tag == SNAME("summary")) {
				first_summary = c;
				break;
			}
		}
	}
	bool closed_details = false;
	if (dom.get(p_element).tag == SNAME("details") && !dom.has_attribute(p_element, SNAME("open"))) {
		closed_details = true;
		for (NodeId c = dom.get(p_element).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (dom.get(c).type == NODE_ELEMENT && dom.get(c).tag == SNAME("summary")) {
				only_child = c;
				break;
			}
		}
	}
	// A <details> with no <summary> shows the one its shadow tree supplies: a disclosure marker and "Details" (Chrome 159, one line high).
	if (p_details_pass != 2 && dom.get(p_element).tag == SNAME("details") && !dom.get(p_element).internal) {
		bool has_summary = false;
		for (NodeId c = dom.get(p_element).first_child; c != INVALID_NODE && !has_summary; c = dom.get(c).next_sibling) {
			has_summary = dom.get(c).type == NODE_ELEMENT && dom.get(c).tag == SNAME("summary");
		}
		const ComputedStyle *details_style = p_ctx.styles.get(dom, p_element);
		if (!has_summary && details_style) {
			BoxId parent = split_tail_of(p_ctx, p_parent_in);
			ComputedStyle *item_style = p_ctx.make_anonymous_style(details_style, DISPLAY_LIST_ITEM);
			item_style->list_style_type = dom.has_attribute(p_element, SNAME("open")) ? 14 : 13;
			item_style->list_style_position = 1;
			BoxId item = add_box(p_ctx, BOX_BLOCK_CONTAINER, INVALID_NODE, p_ctx.make_anonymous_style(details_style, DISPLAY_BLOCK), PSEUDO_ELEMENT_NONE, true);
			p_ctx.b(item).establishes_bfc = false;
			p_ctx.b(item).has_inline_children = true;
			append_child_box(p_ctx, parent, item);
			build_list_marker(p_ctx, item, p_element, item_style);
			ComputedStyle *text_style = p_ctx.make_anonymous_style(details_style, DISPLAY_INLINE);
			BoxId text = add_box(p_ctx, BOX_TEXT, INVALID_NODE, text_style, PSEUDO_ELEMENT_NONE, true);
			p_ctx.b(text).inline_level = true;
			p_ctx.b(text).text = "Details";
			append_child_box(p_ctx, item, text);
		}
	}
	// The children in the order they are shown in: the DOM's, except that a translated paragraph may order its elements otherwise.
	LocalVector<NodeId> shown_children;
	for (NodeId c = dom.get(p_element).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		shown_children.push_back(c);
	}
	{
		LocalVector<NodeId> element_order;
		if (dom.get_display_element_order(p_element, element_order)) {
			uint32_t next = 0;
			for (uint32_t i = 0; i < shown_children.size(); i++) {
				if (element_order.find(shown_children[i]) >= 0 && next < element_order.size()) {
					shown_children[i] = element_order[next++]; // an element of the paragraph: the next one the translation shows
				}
			}
		}
	}
	for (uint32_t si = 0; si < shown_children.size(); si++) {
		const NodeId c = shown_children[si];
		p_parent = split_tail_of(p_ctx, p_parent_in); // a block-level descendant may have split the inline since
		if (closed_details && c != only_child) {
			continue;
		}
		if ((p_details_pass == 1 && c != first_summary) || (p_details_pass == 2 && c == first_summary)) {
			continue;
		}
		const Node &cn = dom.get(c);
		if (select_button != INVALID_NODE && cn.internal && cn.tag == SNAME("-godot-pe-select-text")) {
			continue; // the author's button is the face
		}
		if (cn.internal && cn.tag == SNAME("-godot-pe-resizer")) {
			continue; // built beside the box (build_element_box)
		}
		if (mode == CHILDREN_PUBLIC && cn.type == NODE_ELEMENT && !cn.internal && cn.tag == SNAME("button") && dom.get(p_element).tag == SNAME("select")) {
			continue; // the face of a customizable select, not one of its options
		}
		if ((mode == CHILDREN_PUBLIC && cn.internal) || (mode == CHILDREN_INTERNAL && !cn.internal && c != select_button)) {
			continue;
		}
		if (cn.type == NODE_TEXT) {
			if (cn.text.is_empty()) {
				continue;
			}
			const ComputedStyle *ts = p_ctx.styles.get(dom, c);
			if (!ts) {
				continue;
			}
			if (p_ctx.tree.white_space_skip_enabled && mode == CHILDREN_ALL && !closed_details && ts->white_space_collapse == WS_COLLAPSE && is_collapsible_whitespace_only(cn.text)) {
				// White space the fix-up would drop: when it is the whole of a run of text between the items of a flex or grid container
				// (nothing before it in the run, and the next child an element that ends the run, or none), or between blocks (a block in
				// the flow before it or nothing, a block in the flow after it or nothing, and at least one of them), or in a table part.
				const bool after_none = si + 1 >= shown_children.size();
				bool skip = false;
				if (p_parent_flex_or_grid) {
					skip = open_run == INVALID_BOX && (after_none || ws_neighbour_ends_run(p_ctx, shown_children[si + 1]));
				} else if (parent_drops_all_white_space(p_ctx, p_parent)) {
					skip = true;
				} else if (p_ctx.b(p_parent).type == BOX_BLOCK_CONTAINER && p_ctx.b(p_parent).pseudo == PSEUDO_ELEMENT_NONE) {
					const bool before_none = p_ctx.b(p_parent).last_child == INVALID_BOX;
					skip = last_box_is_plain_block_or_none(p_ctx, p_parent) && (after_none || makes_plain_block_in_flow(p_ctx, shown_children[si + 1])) && !(before_none && after_none);
				}
				if (skip) {
					p_ctx.tree.white_space_skipped_total++;
					continue;
				}
			}
			if (p_parent_flex_or_grid) {
				if (open_run == INVALID_BOX) {
					const ComputedStyle *parent_style = p_ctx.b(p_parent).style;
					const ComputedStyle *as = p_ctx.shared_anonymous_style(parent_style, DISPLAY_BLOCK);
					open_run = add_box(p_ctx, BOX_BLOCK_CONTAINER, INVALID_NODE, as, PSEUDO_ELEMENT_NONE, true);
					p_ctx.b(open_run).establishes_bfc = true;
					p_ctx.b(open_run).has_inline_children = true;
					append_child_box(p_ctx, p_parent, open_run);
				}
				BoxId t = add_box(p_ctx, BOX_TEXT, c, ts, PSEUDO_ELEMENT_NONE, false);
				p_ctx.b(t).inline_level = true;
				p_ctx.tree.node_to_box[c] = t;
				append_child_box(p_ctx, open_run, t);
			} else {
				BoxId t = add_box(p_ctx, BOX_TEXT, c, ts, PSEUDO_ELEMENT_NONE, false);
				p_ctx.b(t).inline_level = true;
				p_ctx.tree.node_to_box[c] = t;
				append_child_box(p_ctx, p_parent, t);
			}
			continue;
		}
		if (cn.type != NODE_ELEMENT) {
			continue;
		}
		const ComputedStyle *cs = p_ctx.styles.get(dom, c);
		if (!cs) {
			continue;
		}
		Display d = effective_display(*cs, p_parent_flex_or_grid, false);
		if (d == DISPLAY_NONE) {
			continue;
		}
		if (d == DISPLAY_CONTENTS) {
			// The element generates no box of its own; its children (and pseudo-elements) are the parent's.
			build_pseudo(p_ctx, p_parent, c, PSEUDO_ELEMENT_BEFORE, p_parent_flex_or_grid);
			build_children(p_ctx, p_parent, c, p_parent_flex_or_grid);
			build_pseudo(p_ctx, p_parent, c, PSEUDO_ELEMENT_AFTER, p_parent_flex_or_grid);
			continue;
		}
		open_run = INVALID_BOX;
		if (!p_parent_flex_or_grid && is_block_level_display(d) && cs->position != POSITION_ABSOLUTE && cs->position != POSITION_FIXED && cs->float_side == 0) {
			const Box &pb = p_ctx.b(p_parent);
			if (pb.type == BOX_INLINE && pb.pseudo == PSEUDO_ELEMENT_NONE && !pb.anonymous) {
				if (hoist_block(p_ctx, p_parent, c, cs, d) != INVALID_BOX) {
					continue;
				}
			}
		}
		build_element_box(p_ctx, p_parent, c, cs, d, p_parent_flex_or_grid, false);
	}
}

bool is_ignorable_whitespace_box(FlowCtx &p_ctx, BoxId p_box) {
	const Box &bx = p_ctx.b(p_box);
	if (bx.type != BOX_TEXT || bx.pseudo != PSEUDO_ELEMENT_NONE || bx.node == INVALID_NODE || !bx.style) {
		return false;
	}
	return bx.style->white_space_collapse == WS_COLLAPSE && is_collapsible_whitespace_only(p_ctx.dom.get(bx.node).text);
}

BoxId make_anonymous_table_box(FlowCtx &p_ctx, const ComputedStyle *p_parent_style, Display p_display, const LocalVector<BoxId> &p_children) {
	const ComputedStyle *as = p_ctx.shared_anonymous_style(p_parent_style, p_display);
	BoxId anon = add_box(p_ctx, BOX_BLOCK_CONTAINER, INVALID_NODE, as, PSEUDO_ELEMENT_NONE, true);
	p_ctx.b(anon).establishes_bfc = true;
	relink_children(p_ctx, anon, p_children);
	return anon;
}

void fix_up_container(FlowCtx &p_ctx, BoxId p_box);

// CSS 2 section 17.2.1: children a table, row group or row cannot have are wrapped in anonymous rows and cells; collapsible
// whitespace between the parts generates nothing.
void fix_up_table_container(FlowCtx &p_ctx, BoxId p_box) {
	const Display pd = p_ctx.b(p_box).style->display;
	LocalVector<BoxId> kids;
	collect_children(p_ctx, p_box, kids);
	LocalVector<BoxId> result;
	LocalVector<BoxId> run;
	const bool is_row = pd == DISPLAY_TABLE_ROW;
	const bool is_table = pd == DISPLAY_TABLE || pd == DISPLAY_INLINE_TABLE;
	auto allowed = [&](BoxId k) {
		const Box &kb = p_ctx.b(k);
		if (!kb.style || kb.type == BOX_TEXT) {
			return false;
		}
		const Display d = kb.style->display;
		if (is_row) {
			return d == DISPLAY_TABLE_CELL;
		}
		if (is_table) {
			return d == DISPLAY_TABLE_CAPTION || d == DISPLAY_TABLE_COLUMN || d == DISPLAY_TABLE_COLUMN_GROUP || d == DISPLAY_TABLE_ROW || d == DISPLAY_TABLE_ROW_GROUP || d == DISPLAY_TABLE_HEADER_GROUP || d == DISPLAY_TABLE_FOOTER_GROUP;
		}
		return d == DISPLAY_TABLE_ROW;
	};
	auto flush = [&]() {
		if (run.is_empty()) {
			return;
		}
		BoxId anon = make_anonymous_table_box(p_ctx, p_ctx.b(p_box).style, is_row ? DISPLAY_TABLE_CELL : DISPLAY_TABLE_ROW, run);
		for (BoxId r : run) {
			if (p_ctx.is_float(r) || p_ctx.b(r).contains_float) {
				p_ctx.b(anon).contains_float = true;
			}
		}
		fix_up_container(p_ctx, anon);
		result.push_back(anon);
		run.clear();
	};
	for (BoxId k : kids) {
		if (is_ignorable_whitespace_box(p_ctx, k)) {
			drop_box(p_ctx, p_box, k);
			continue;
		}
		if (allowed(k) || (p_ctx.is_out_of_flow(k) && !p_ctx.is_outside_marker(k))) {
			flush();
			result.push_back(k);
		} else {
			run.push_back(k);
		}
	}
	flush();
	relink_children(p_ctx, p_box, result);
	p_ctx.b(p_box).has_inline_children = false;
}

// A table part whose parent is not a table (a loose display: table-cell, or a <td> outside any <table>): runs of them are
// wrapped in an anonymous table (CSS 2 section 17.2.1, stage 3), which then gets its own anonymous rows and cells.
void wrap_loose_table_parts(FlowCtx &p_ctx, BoxId p_box) {
	LocalVector<BoxId> kids;
	collect_children(p_ctx, p_box, kids);
	auto is_part = [&](BoxId k) {
		const Box &kb = p_ctx.b(k);
		return kb.style && kb.type != BOX_TEXT && kb.style->display >= DISPLAY_TABLE_ROW_GROUP && kb.style->display <= DISPLAY_TABLE_COLUMN;
	};
	bool any = false;
	for (BoxId k : kids) {
		any = any || is_part(k);
	}
	if (!any) {
		return;
	}
	LocalVector<BoxId> result;
	LocalVector<BoxId> run;
	LocalVector<BoxId> pending_ws;
	auto flush = [&]() {
		if (!run.is_empty()) {
			BoxId anon = make_anonymous_table_box(p_ctx, p_ctx.b(p_box).style, DISPLAY_TABLE, run);
			fix_up_container(p_ctx, anon);
			result.push_back(anon);
			run.clear();
		}
		for (BoxId w : pending_ws) {
			result.push_back(w);
		}
		pending_ws.clear();
	};
	for (BoxId k : kids) {
		if (is_part(k)) {
			for (BoxId w : pending_ws) {
				drop_box(p_ctx, p_box, w);
			}
			pending_ws.clear();
			run.push_back(k);
		} else if (!run.is_empty() && is_ignorable_whitespace_box(p_ctx, k)) {
			pending_ws.push_back(k);
		} else {
			flush();
			result.push_back(k);
		}
	}
	flush();
	relink_children(p_ctx, p_box, result);
}

// Wraps runs of inline-level children of a block container that also has block-level children into anonymous blocks, and
// flags containers whose children are all inline-level as inline formatting context roots.
void fix_up_container(FlowCtx &p_ctx, BoxId p_box) {
	{
		const Box &tb = p_ctx.b(p_box);
		if (tb.type == BOX_BLOCK_CONTAINER && tb.style && tb.pseudo == PSEUDO_ELEMENT_NONE) {
			const Display td = tb.style->display;
			if (td == DISPLAY_TABLE || td == DISPLAY_INLINE_TABLE || td == DISPLAY_TABLE_ROW_GROUP || td == DISPLAY_TABLE_HEADER_GROUP || td == DISPLAY_TABLE_FOOTER_GROUP || td == DISPLAY_TABLE_ROW) {
				fix_up_table_container(p_ctx, p_box);
				return;
			}
			if (td == DISPLAY_TABLE_COLUMN_GROUP) {
				LocalVector<BoxId> cols;
				collect_children(p_ctx, p_box, cols);
				LocalVector<BoxId> keep;
				for (BoxId c : cols) {
					if (!is_ignorable_whitespace_box(p_ctx, c)) {
						keep.push_back(c);
					} else {
						drop_box(p_ctx, p_box, c);
					}
				}
				relink_children(p_ctx, p_box, keep);
				return;
			}
		}
	}
	if (p_ctx.b(p_box).type == BOX_BLOCK_CONTAINER || p_box == 0) {
		wrap_loose_table_parts(p_ctx, p_box);
	}
	Box &bx = p_ctx.b(p_box);
	if (bx.type == BOX_BLOCK_CONTAINER || p_box == 0) {
		LocalVector<BoxId> kids;
		collect_children(p_ctx, p_box, kids);
		bool has_block = false;
		bool has_inline = false;
		for (BoxId k : kids) {
			Box &kb = p_ctx.b(k);
			if (p_ctx.is_out_of_flow(k) || p_ctx.is_float(k)) {
				continue;
			}
			if (kb.inline_level) {
				has_inline = true;
			} else {
				has_block = true;
			}
		}
		if (!has_block) {
			p_ctx.b(p_box).has_inline_children = has_inline;
		} else if (has_inline) {
			LocalVector<BoxId> result;
			LocalVector<BoxId> run;
			auto flush = [&]() {
				if (run.is_empty()) {
					return;
				}
				// A run of only collapsible whitespace (and out-of-flow boxes) generates no anonymous block.
				bool real = false;
				for (BoxId r : run) {
					Box &rb = p_ctx.b(r);
					if (p_ctx.is_out_of_flow(r) || p_ctx.is_float(r)) {
						continue;
					}
					if (rb.type == BOX_TEXT && rb.pseudo == PSEUDO_ELEMENT_NONE && rb.node != INVALID_NODE) {
						const ComputedStyle &ts = *rb.style;
						if (ts.white_space_collapse == WS_COLLAPSE && is_collapsible_whitespace_only(p_ctx.dom.get(rb.node).text)) {
							continue;
						}
					}
					real = true;
					break;
				}
				if (!real) {
					for (BoxId r : run) {
						if (p_ctx.is_out_of_flow(r) || p_ctx.is_float(r)) {
							result.push_back(r);
						} else {
							drop_box(p_ctx, p_box, r);
						}
					}
					run.clear();
					return;
				}
				const ComputedStyle *as = p_ctx.shared_anonymous_style(p_ctx.b(p_box).style, DISPLAY_BLOCK);
				BoxId anon = add_box(p_ctx, BOX_BLOCK_CONTAINER, INVALID_NODE, as, PSEUDO_ELEMENT_NONE, true);
				p_ctx.b(anon).has_inline_children = true;
				for (BoxId r : run) {
					if (p_ctx.is_float(r) || p_ctx.b(r).contains_float) {
						p_ctx.b(anon).contains_float = true;
					}
				}
				relink_children(p_ctx, anon, run);
				result.push_back(anon);
				run.clear();
			};
			for (BoxId k : kids) {
				Box &kb = p_ctx.b(k);
				bool in_run = kb.inline_level || p_ctx.is_float(k) || (p_ctx.is_out_of_flow(k) && !p_ctx.is_outside_marker(k));
				if (in_run) {
					run.push_back(k);
				} else {
					flush();
					result.push_back(k);
				}
			}
			flush();
			relink_children(p_ctx, p_box, result);
		}
	} else if (bx.type == BOX_FLEX || bx.type == BOX_GRID) {
		// Anonymous items that only hold whitespace generate nothing (CSS Flexbox 1 section 4).
		LocalVector<BoxId> kids;
		collect_children(p_ctx, p_box, kids);
		LocalVector<BoxId> result;
		for (BoxId k : kids) {
			Box &kb = p_ctx.b(k);
			if (kb.anonymous && kb.node == INVALID_NODE && kb.type == BOX_BLOCK_CONTAINER && kb.pseudo == PSEUDO_ELEMENT_NONE) {
				bool real = false;
				for (BoxId t = kb.first_child; t != INVALID_BOX; t = p_ctx.b(t).next_sibling) {
					Box &tb = p_ctx.b(t);
					if (tb.node != INVALID_NODE && p_ctx.dom.get(tb.node).type == NODE_TEXT && is_collapsible_whitespace_only(p_ctx.dom.get(tb.node).text) && tb.style->white_space_collapse == WS_COLLAPSE) {
						continue;
					}
					real = true;
					break;
				}
				if (!real) {
					drop_box(p_ctx, p_box, k);
					continue;
				}
			}
			result.push_back(k);
		}
		if (result.size() != kids.size()) {
			relink_children(p_ctx, p_box, result);
		}
	}
}

// ---- ::first-letter (CSS Pseudo 4, section 3.2) ----

// Unicode punctuation (the P categories) the first letter takes with it: quotes, brackets, dashes, marks of the common scripts.
bool is_first_letter_punctuation(char32_t p_c) {
	if (p_c < 0x80) {
		switch (p_c) {
			case '!':
			case '"':
			case '#':
			case '%':
			case '&':
			case '\'':
			case '(':
			case ')':
			case '*':
			case ',':
			case '-':
			case '.':
			case '/':
			case ':':
			case ';':
			case '?':
			case '@':
			case '[':
			case '\\':
			case ']':
			case '_':
			case '{':
			case '}':
				return true;
			default:
				return false;
		}
	}
	return p_c == 0xA1 || p_c == 0xA7 || p_c == 0xAB || p_c == 0xB6 || p_c == 0xB7 || p_c == 0xBB || p_c == 0xBF || (p_c >= 0x2010 && p_c <= 0x2027) || (p_c >= 0x2030 && p_c <= 0x205E) || (p_c >= 0x3001 && p_c <= 0x3003) || (p_c >= 0x3008 && p_c <= 0x3011) || (p_c >= 0x3014 && p_c <= 0x301F) || (p_c >= 0xFF01 && p_c <= 0xFF0F && p_c != 0xFF04 && p_c != 0xFF0B) || p_c == 0xFF1A || p_c == 0xFF1B || p_c == 0xFF1F;
}

bool is_combining_mark(char32_t p_c) {
	return (p_c >= 0x0300 && p_c <= 0x036F) || (p_c >= 0x1AB0 && p_c <= 0x1AFF) || (p_c >= 0x1DC0 && p_c <= 0x1DFF) || (p_c >= 0x20D0 && p_c <= 0x20FF) || (p_c >= 0xFE20 && p_c <= 0xFE2F) || p_c == 0x200D || (p_c >= 0xFE00 && p_c <= 0xFE0F);
}

// How much of a text run is its first letter: leading punctuation, one letter unit, trailing punctuation. 0 when there is none.
// p_skip: the length of the collapsible white space before it, which goes along (it is not rendered).
int first_letter_length(const String &p_raw, bool p_collapses) {
	const int n = p_raw.length();
	int i = 0;
	if (p_collapses) {
		while (i < n && (p_raw[i] == ' ' || p_raw[i] == '\t' || p_raw[i] == '\n' || p_raw[i] == '\r' || p_raw[i] == '\f')) {
			i++;
		}
	}
	while (i < n && is_first_letter_punctuation(p_raw[i])) {
		i++;
	}
	if (i >= n || p_raw[i] == ' ' || p_raw[i] == '\t' || p_raw[i] == '\n' || p_raw[i] == '\r' || p_raw[i] == '\f' || p_raw[i] == 0xA0) {
		return 0;
	}
	i++;
	while (i < n && is_combining_mark(p_raw[i])) {
		i++;
	}
	while (i < n && is_first_letter_punctuation(p_raw[i])) {
		i++;
	}
	return i;
}

// The first in-flow content of a block container's inline content, when it is text: the text box ::first-letter acts on. Floats,
// out-of-flow boxes and collapsible white space are skipped, and so are the boxes of inline elements around the text. r_blocked: the
// first thing is not text (an image, an inline-block, a line break), so there is no first letter.
BoxId first_letter_text_box(FlowCtx &p_ctx, BoxId p_parent, bool &r_blocked) {
	for (BoxId c = p_ctx.b(p_parent).first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
		const Box &cb = p_ctx.b(c);
		if (p_ctx.is_float(c) || p_ctx.is_out_of_flow(c)) {
			continue;
		}
		if (cb.type == BOX_TEXT) {
			if (cb.pseudo == PSEUDO_ELEMENT_NONE && cb.node != INVALID_NODE && cb.style && cb.style->white_space_collapse == WS_COLLAPSE && is_collapsible_whitespace_only(p_ctx.dom.get(cb.node).text)) {
				continue;
			}
			if (cb.text.is_empty() && cb.pseudo != PSEUDO_ELEMENT_NONE) {
				continue;
			}
			return c;
		}
		if (cb.type == BOX_INLINE) {
			const BoxId found = first_letter_text_box(p_ctx, c, r_blocked);
			if (found != INVALID_BOX || r_blocked) {
				return found;
			}
			continue;
		}
		r_blocked = true;
		return INVALID_BOX;
	}
	return INVALID_BOX;
}

// Whether p_box is the first in-flow child of its parent (no content, not even text, before it).
bool is_first_in_flow_child(FlowCtx &p_ctx, BoxId p_box) {
	const BoxId parent = p_ctx.b(p_box).parent;
	for (BoxId c = p_ctx.b(parent).first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
		if (c == p_box) {
			return true;
		}
		if (p_ctx.is_float(c) || p_ctx.is_out_of_flow(c) || is_ignorable_whitespace_box(p_ctx, c)) {
			continue;
		}
		return false;
	}
	return false;
}

// The ::first-letter / ::first-line style that applies to the inline formatting context root p_root: its own element's, or that of
// the nearest block ancestor whose first formatted content it is (CSS Pseudo 4: the pseudo-element reaches into nested blocks).
const ComputedStyle *first_part_style(FlowCtx &p_ctx, BoxId p_root, PseudoElement p_which) {
	for (BoxId a = p_root; a != INVALID_BOX && a != 0;) {
		const Box &ab = p_ctx.b(a);
		if (ab.type != BOX_BLOCK_CONTAINER || !ab.style || ab.pseudo != PSEUDO_ELEMENT_NONE || (p_ctx.is_float(a) == false && ab.style->display == DISPLAY_NONE)) {
			break;
		}
		if (!ab.anonymous && ab.node != INVALID_NODE) {
			if (const ComputedStyle *ps = p_ctx.styles.get_pseudo(ab.node, p_which)) {
				return ps;
			}
		}
		if (ab.parent == INVALID_BOX || ab.parent == 0 || !is_first_in_flow_child(p_ctx, a)) {
			break;
		}
		a = ab.parent;
	}
	return nullptr;
}

} // namespace

void FlowCtx::first_line_sources(BoxId p_root, LocalVector<FirstLineSource> &r_out) {
	LocalVector<FirstLineSource> inner_first;
	for (BoxId a = p_root; a != INVALID_BOX && a != 0;) {
		const Box &ab = b(a);
		if (ab.type != BOX_BLOCK_CONTAINER || !ab.style || ab.pseudo != PSEUDO_ELEMENT_NONE) {
			break;
		}
		if (!ab.anonymous && ab.node != INVALID_NODE && dom.get(ab.node).type == NODE_ELEMENT) {
			const int32_t *index = styles.pseudo_index.getptr((uint64_t(ab.node) << 8) | uint64_t(PSEUDO_ELEMENT_FIRST_LINE));
			if (index && styles.pseudo_styles[*index].style_index >= 0) {
				const ComputedStyle *ps = styles.get_pseudo(ab.node, PSEUDO_ELEMENT_FIRST_LINE);
				if (ps) {
					FirstLineSource src;
					src.style = ps;
					src.declared = &styles.pseudo_styles[*index].declared;
					inner_first.push_back(src);
				}
			}
		}
		if (ab.parent == INVALID_BOX || ab.parent == 0 || !is_first_in_flow_child(*this, a)) {
			break;
		}
		a = ab.parent;
	}
	for (int i = (int)inner_first.size() - 1; i >= 0; i--) {
		r_out.push_back(inner_first[i]);
	}
}

namespace {

// Whether any element has a ::first-letter style in this result (first_part_style() finds nothing otherwise).
bool result_has_first_letter(const StyleResult &p_styles) {
	for (const StyleResult::PseudoStyle &ps : p_styles.pseudo_styles) {
		if (ps.which == PSEUDO_ELEMENT_FIRST_LETTER) {
			return true;
		}
	}
	return false;
}

void apply_first_letter(FlowCtx &p_ctx, BoxId p_root) {
	{
		const Box &rb = p_ctx.b(p_root);
		if (rb.type != BOX_BLOCK_CONTAINER || !rb.has_inline_children || rb.pseudo != PSEUDO_ELEMENT_NONE || !rb.style) {
			return;
		}
	}
	const ComputedStyle *fl = first_part_style(p_ctx, p_root, PSEUDO_ELEMENT_FIRST_LETTER);
	if (!fl) {
		return;
	}
	bool blocked = false;
	const BoxId tid = first_letter_text_box(p_ctx, p_root, blocked);
	if (tid == INVALID_BOX) {
		return;
	}
	const Display d = effective_display(*fl, false, false);
	if (d == DISPLAY_NONE || d == DISPLAY_CONTENTS) {
		return;
	}
	const bool floated = fl->float_side != 0;
	Box &tb = p_ctx.b(tid);
	const bool from_node = tb.pseudo == PSEUDO_ELEMENT_NONE && tb.node != INVALID_NODE && p_ctx.dom.is_alive(tb.node) && p_ctx.dom.get(tb.node).type == NODE_TEXT;
	String raw = from_node ? p_ctx.dom.get_display_text(tb.node) : tb.text;
	const int base = from_node ? tb.raw_begin : 0;
	if (from_node) {
		const int end = tb.raw_end >= 0 ? tb.raw_end : raw.length();
		raw = raw.substr(base, end - base);
	}
	const int length = first_letter_length(raw, tb.style->white_space_collapse == WS_COLLAPSE || tb.style->white_space_collapse == WS_PRESERVE_BREAKS);
	if (length <= 0) {
		return;
	}
	const ComputedStyle *original_style = tb.style;
	const int old_raw_end = tb.raw_end;
	const BoxId parent = tb.parent;
	const NodeId element = p_ctx.b(p_root).node;

	// The wrapper: an inline box, or the float of a drop cap, in the text's place.
	const bool inline_level = d == DISPLAY_INLINE || d == DISPLAY_INLINE_BLOCK;
	const BoxId wrapper = add_box(p_ctx, floated || !inline_level ? BOX_BLOCK_CONTAINER : BOX_INLINE, element, fl, PSEUDO_ELEMENT_FIRST_LETTER, false);
	{
		Box &wb = p_ctx.b(wrapper);
		wb.inline_level = inline_level && !floated;
		wb.establishes_bfc = floated || !inline_level;
		wb.has_inline_children = floated || !inline_level;
	}
	// The rest of the text, after it.
	BoxId rest = INVALID_BOX;
	if (length < raw.length()) {
		rest = add_box(p_ctx, BOX_TEXT, p_ctx.b(tid).node, original_style, p_ctx.b(tid).pseudo, p_ctx.b(tid).anonymous);
		Box &rb = p_ctx.b(rest);
		rb.inline_level = true;
		if (from_node) {
			rb.raw_begin = base + length;
			rb.raw_end = old_raw_end;
		} else {
			rb.text = raw.substr(length);
		}
	}
	{
		Box &lb = p_ctx.b(tid);
		lb.style = fl;
		if (from_node) {
			lb.raw_begin = base;
			lb.raw_end = base + length;
		} else {
			lb.text = raw.substr(0, length);
		}
	}
	LocalVector<BoxId> kids;
	collect_children(p_ctx, parent, kids);
	LocalVector<BoxId> result;
	for (BoxId k : kids) {
		if (k == tid) {
			result.push_back(wrapper);
			if (rest != INVALID_BOX) {
				result.push_back(rest);
			}
		} else {
			result.push_back(k);
		}
	}
	relink_children(p_ctx, parent, result);
	p_ctx.b(wrapper).first_child = p_ctx.b(wrapper).last_child = tid;
	p_ctx.b(tid).parent = wrapper;
	p_ctx.b(tid).next_sibling = INVALID_BOX;
	if (floated) {
		for (BoxId a = parent; a != INVALID_BOX; a = p_ctx.b(a).parent) {
			p_ctx.b(a).contains_float = true;
			if (p_ctx.b(a).establishes_bfc && p_ctx.b(a).type != BOX_INLINE) {
				break; // (an inline box has no formatting context of its own in layout, whatever its style says: its floats go to the block around it)
			}
		}
	}
}

} // namespace

// ---- The counters at every element, for a rebuild of one subtree (task 745) ----

bool FlowCtx::counters_listed(NodeId p_node) {
	// A page with no counters of its own: its lists, and what is directly in them, are all there is to know the counters of.
	if (is_list_container(dom.get(p_node).tag)) {
		return true;
	}
	const NodeId parent = dom.get(p_node).parent;
	return parent != INVALID_NODE && dom.get(parent).type == NODE_ELEMENT && is_list_container(dom.get(parent).tag);
}

bool FlowCtx::counters_kept_for(NodeId p_node) {
	CounterStates *cs = tree.counter_states;
	if (!record_counters || !cs || !cs->complete) {
		return false;
	}
	return tree.counters_author || (cs->lists_only && counters_listed(p_node));
}

void FlowCtx::counters_record(NodeId p_node, bool p_exit) {
	CounterStates *cs = tree.counter_states;
	if (!cs || !cs->complete || (cs->lists_only && !counters_listed(p_node))) {
		return;
	}
	CounterStates::Pair &pair = cs->nodes[p_node];
	LocalVector<CounterScope::Instance> &into = p_exit ? pair.exit : pair.entry;
	cs->instances -= into.size();
	into = counters.get_instances();
	cs->instances += into.size();
	for (const CounterScope::Instance &inst : into) {
		cs->reversed = cs->reversed || inst.reversed;
	}
	if (cs->instances > CounterStates::MAX_INSTANCES) {
		cs->complete = false;
		counters_failed = true; // (a full build drops the states, and the layout after it goes on without them)
	}
}

bool FlowCtx::counters_seed(NodeId p_node, bool p_inserted) {
	CounterStates *cs = tree.counter_states;
	if (!cs || !cs->complete) {
		return false;
	}
	if (!p_inserted) {
		const CounterStates::Pair *pair = cs->nodes.getptr(p_node);
		if (!pair) {
			return false;
		}
		counters.set_instances(pair->entry);
		return true;
	}
	// An element with no box yet: where the one before it left off. Elements that show nothing (display: none) and what is not an element
	// leave the counters as they were.
	for (NodeId s = dom.get(p_node).prev_sibling; s != INVALID_NODE; s = dom.get(s).prev_sibling) {
		if (dom.get(s).type != NODE_ELEMENT) {
			continue;
		}
		const ComputedStyle *ss = styles.get(dom, s);
		if (!ss) {
			return false;
		}
		if (!tree.node_to_box.find(s)) {
			if (ss->display == DISPLAY_NONE) {
				continue; // (not built)
			}
			return false; // (display: contents has no box and does apply counters)
		}
		if ((dom.get(s).dirty & (DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST)) && !counters_rebuilt.has(s)) {
			return false; // it is not built again yet: its states are the ones of before, or of a node that had its number
		}
		const CounterStates::Pair *pair = cs->nodes.getptr(s);
		if (!pair) {
			return false;
		}
		counters.set_instances(pair->exit);
		return true;
	}
	// The first element in its parent: where the parent's own counter properties, and its ::before, left the document.
	const NodeId parent = dom.get(p_node).parent;
	const CounterStates::Pair *parent_pair = parent != INVALID_NODE && dom.get(parent).type == NODE_ELEMENT ? cs->nodes.getptr(parent) : nullptr;
	const NodeBoxMap::ConstIterator parent_box = parent_pair ? tree.node_to_box.find(parent) : NodeBoxMap::ConstIterator();
	if (!parent_box || !b(parent_box->value).style || b(parent_box->value).anonymous || b(parent_box->value).pseudo != PSEUDO_ELEMENT_NONE) {
		return false;
	}
	const Box &pb = b(parent_box->value);
	const bool grand_flex_or_grid = pb.parent != INVALID_BOX && (b(pb.parent).type == BOX_FLEX || b(pb.parent).type == BOX_GRID);
	const Display pd = effective_display(*pb.style, grand_flex_or_grid, pb.parent == 0);
	counters.set_instances(parent_pair->entry);
	counters_enter(*this, parent, *pb.style, pd);
	const ComputedStyle *before = styles.get_pseudo(parent, PSEUDO_ELEMENT_BEFORE);
	if (before && !before->content_none) {
		const bool parent_flex_or_grid = pb.type == BOX_FLEX || pb.type == BOX_GRID;
		const Display bd = effective_display(*before, parent_flex_or_grid, false);
		if (bd != DISPLAY_NONE && bd != DISPLAY_CONTENTS) {
			counters_apply(*this, parent, *before, bd, parent, false);
		}
	}
	return true;
}

// Whether an element, or its ::before, ::after or marker, reads or changes a counter of the name (a list item reads list-item).
static bool counters_reads(const StyleResult &p_styles, const Dom &p_dom, NodeId p_node, const StringName &p_name, bool p_after_only) {
	const ComputedStyle *own = p_styles.get(p_dom, p_node);
	auto style_reads = [&](const ComputedStyle *p_style) {
		if (!p_style) {
			return false;
		}
		if (counter_ops_name(p_style->misc().counter_reset, p_name) || counter_ops_name(p_style->misc().counter_increment, p_name) || counter_ops_name(p_style->misc().counter_set, p_name)) {
			return true;
		}
		for (const ContentItem &item : p_style->content_items) {
			if ((item.kind == ContentItem::COUNTER || item.kind == ContentItem::COUNTERS) && item.name == p_name) {
				return true;
			}
		}
		return false;
	};
	if (!p_after_only) {
		if (style_reads(own)) {
			return true;
		}
		if (p_name == SNAME("list-item") && ((own && own->display == DISPLAY_LIST_ITEM) || is_list_container(p_dom.get(p_node).tag))) {
			return true;
		}
		if (style_reads(p_styles.get_pseudo(p_node, PSEUDO_ELEMENT_BEFORE)) || style_reads(p_styles.get_pseudo(p_node, PSEUDO_ELEMENT_MARKER))) {
			return true;
		}
	}
	return style_reads(p_styles.get_pseudo(p_node, PSEUDO_ELEMENT_AFTER));
}

// How an element in the scope of a counter that changed takes part in it, for what follows a change (counters_settle()).
enum CounterTouch : uint8_t {
	COUNTER_TOUCH_NONE,
	COUNTER_TOUCH_READ, // its text shows the counter (content, a list item's marker): the box that holds it is built again
	COUNTER_TOUCH_BARRIER, // it resets or sets the counter, or isolates its scope: what follows it does not move with the change, and the page is laid out in full
};

// An element, or its ::before, ::after or marker, that resets or sets the counter (a list is one for list-item, and so is an item with a value), or
// has style containment, is a barrier. One that reads it, in its content or by being a list item that shows a number, is a reader. One that only
// increments it follows the change on its own (its states move by what the rest moved by).
static CounterTouch counters_touch(const StyleResult &p_styles, const Dom &p_dom, NodeId p_node, const StringName &p_name) {
	const ComputedStyle *own = p_styles.get(p_dom, p_node);
	bool reads = false;
	const ComputedStyle *list[4] = { own, p_styles.get_pseudo(p_node, PSEUDO_ELEMENT_BEFORE), p_styles.get_pseudo(p_node, PSEUDO_ELEMENT_MARKER), p_styles.get_pseudo(p_node, PSEUDO_ELEMENT_AFTER) };
	for (const ComputedStyle *style : list) {
		if (!style) {
			continue;
		}
		if (counter_ops_name(style->misc().counter_reset, p_name) || counter_ops_name(style->misc().counter_set, p_name) || counters_contained(*style)) {
			return COUNTER_TOUCH_BARRIER;
		}
		for (const ContentItem &item : style->content_items) {
			if ((item.kind == ContentItem::COUNTER || item.kind == ContentItem::COUNTERS) && item.name == p_name) {
				reads = true;
			}
		}
	}
	if (p_name == SNAME("list-item")) {
		const Node &n = p_dom.get(p_node);
		if (is_list_container(n.tag)) {
			return COUNTER_TOUCH_BARRIER; // (it resets list-item)
		}
		if (own && own->display == DISPLAY_LIST_ITEM) {
			if (n.tag == SNAME("li") && p_dom.has_attribute(p_node, SNAME("value"))) {
				return COUNTER_TOUCH_BARRIER; // (it sets list-item)
			}
			reads = true;
		}
	}
	return reads ? COUNTER_TOUCH_READ : COUNTER_TOUCH_NONE;
}

void FlowCtx::counters_settle(NodeId p_parent, NodeId p_prev, const LocalVector<CounterScope::Instance> &p_old_exit, const LocalVector<CounterScope::Instance> &p_new_exit) {
	if (counters_failed) {
		return;
	}
	CounterStates *cs = tree.counter_states;
	if (!cs || p_old_exit.size() != p_new_exit.size() || p_parent == INVALID_NODE || !dom.is_alive(p_parent)) {
		counters_failed = true;
		return;
	}
	LocalVector<uint32_t> changed;
	for (uint32_t i = 0; i < p_old_exit.size(); i++) {
		const CounterScope::Instance &a = p_old_exit[i];
		const CounterScope::Instance &b = p_new_exit[i];
		if (a.name != b.name || a.creator_parent != b.creator_parent || a.reversed != b.reversed) {
			counters_failed = true;
			return;
		}
		if (a.value != b.value) {
			changed.push_back(i);
		}
	}
	// Nothing the rest of the page sees changed when `changed` is empty: an edit that touches no counter, or a subtree that numbers as it did.
	for (const uint32_t i : changed) {
		const StringName name = p_new_exit[i].name;
		const NodeId creator = p_new_exit[i].creator_parent;
		const int delta = p_new_exit[i].value - p_old_exit[i].value;
		// A counter lives from the element that made it to the end of its parent: what it changed is seen by the elements after the
		// subtree, up to there, and by the ::after of every element around the subtree up to there.
		if (creator == INVALID_NODE || !dom.is_alive(creator) || !dom.is_inclusive_ancestor(creator, p_parent)) {
			counters_failed = true;
			return;
		}
		LocalVector<NodeId> around;
		for (NodeId a = p_parent; a != INVALID_NODE; a = dom.get(a).parent) {
			if (counters_reads(styles, dom, a, name, true)) {
				counters_failed = true;
				return;
			}
			if (a == creator) {
				break;
			}
			around.push_back(a);
		}
		// What follows the changed run (p_prev is the element it follows, or its own element: the walk starts after it and its subtree).
		NodeId first = INVALID_NODE;
		if (p_prev != INVALID_NODE) {
			first = dom.next_skipping_children(p_prev, creator);
		} else if (dom.get(p_parent).first_child != INVALID_NODE) {
			first = dom.get(p_parent).first_child;
		} else {
			first = dom.next_skipping_children(p_parent, creator);
		}
		LocalVector<NodeId> readers;
		for (NodeId n = first; n != INVALID_NODE;) {
			if (dom.get(n).type != NODE_ELEMENT) {
				n = dom.next_in_tree_order(n, creator);
				continue;
			}
			const ComputedStyle *ns = styles.get(dom, n);
			if (ns && ns->display == DISPLAY_NONE) {
				n = dom.next_skipping_children(n, creator); // (not built: it does nothing to the counters, and nothing in it shows one)
				continue;
			}
			const CounterTouch touch = counters_touch(styles, dom, n, name);
			if (touch == COUNTER_TOUCH_BARRIER) {
				counters_failed = true;
				return;
			}
			if (touch == COUNTER_TOUCH_READ) {
				// It is rebuilt with the child of the parent that holds it: a reader anywhere else is not something this layout reaches.
				NodeId top = n;
				while (top != INVALID_NODE && dom.get(top).parent != p_parent) {
					top = dom.get(top).parent;
				}
				if (top == INVALID_NODE) {
					counters_failed = true;
					return;
				}
				if (readers.is_empty() || readers[readers.size() - 1] != top) { // (in the document's order: the ones that show it are together)
					readers.push_back(top);
				}
			}
			n = dom.next_in_tree_order(n, creator);
		}
		// The states of the elements that see it follow, and the readers are to be built again.
		auto follow = [&](LocalVector<CounterScope::Instance> &r_list) {
			for (CounterScope::Instance &inst : r_list) {
				if (inst.name == name && inst.creator_parent == creator) {
					inst.value += delta;
				}
			}
		};
		for (const NodeId a : around) {
			if (CounterStates::Pair *pair = cs->nodes.getptr(a)) {
				follow(pair->exit);
			}
		}
		for (NodeId n = first; n != INVALID_NODE; n = dom.next_in_tree_order(n, creator)) {
			if (CounterStates::Pair *pair = cs->nodes.getptr(n)) {
				follow(pair->entry);
				follow(pair->exit);
			}
		}
		for (const NodeId r : readers) {
			if (!counters_followers_seen.has(r)) {
				counters_followers_seen.insert(r);
				counters_followers.push_back(r);
			}
		}
	}
}

void FlowCtx::counters_removed(NodeId p_node) {
	CounterStates *cs = tree.counter_states;
	CounterStates::Pair *pair = cs ? cs->nodes.getptr(p_node) : nullptr;
	if (!pair || !dom.is_alive(p_node)) {
		counters_failed = true;
		return;
	}
	const LocalVector<CounterScope::Instance> was(pair->exit);
	const LocalVector<CounterScope::Instance> now(pair->entry);
	pair->exit = pair->entry;
	counters_settle(dom.get(p_node).parent, p_node, was, now);
}

void FlowCtx::counters_gone(NodeId p_node, NodeId p_parent, NodeId p_prev) {
	CounterStates *cs = tree.counter_states;
	CounterStates::Pair *pair = cs ? cs->nodes.getptr(p_node) : nullptr;
	if (!pair) {
		counters_failed = true;
		return;
	}
	const LocalVector<CounterScope::Instance> was(pair->exit);
	const LocalVector<CounterScope::Instance> now(pair->entry);
	pair->exit = pair->entry;
	counters_settle(p_parent, p_prev, was, now);
}

bool FlowCtx::is_outside_marker(BoxId p_box) {
	const Box &bx = tree.boxes[p_box];
	return bx.pseudo == PSEUDO_ELEMENT_MARKER && bx.type == BOX_BLOCK_CONTAINER && !bx.inline_level;
}

bool FlowCtx::is_out_of_flow(BoxId p_box) {
	const Box &bx = tree.boxes[p_box];
	if (bx.style && (bx.style->position == POSITION_ABSOLUTE || bx.style->position == POSITION_FIXED) && bx.type != BOX_TEXT) {
		return true;
	}
	return is_outside_marker(p_box);
}

bool FlowCtx::is_float(BoxId p_box) {
	const Box &bx = tree.boxes[p_box];
	if (!bx.style || bx.type == BOX_TEXT || bx.style->float_side == 0 || bx.style->position == POSITION_ABSOLUTE || bx.style->position == POSITION_FIXED || is_outside_marker(p_box)) {
		return false;
	}
	// Flex and grid items are blockified and never float.
	return bx.parent == INVALID_BOX || (tree.boxes[bx.parent].type != BOX_FLEX && tree.boxes[bx.parent].type != BOX_GRID);
}

bool FlowCtx::establishes_positioned_cb(BoxId p_box) {
	const Box &bx = tree.boxes[p_box];
	if (!bx.style || bx.type == BOX_TEXT) {
		return false;
	}
	// A replaced box with children is a <video> with controls (its bar) or a text field with parts: they are positioned against it.
	return bx.style->position != POSITION_STATIC || bx.style->makes_containing_block() || bx.field_parts || (bx.type == BOX_REPLACED && bx.first_child != INVALID_BOX);
}

// The top layer (Dom::get_top_layer()) as boxes: the element's own box stays where the document put it (its descendants and
// the inheritance of its style are the DOM's), its ::backdrop box is a child of the initial containing block, and both lay out
// against the initial containing block and are painted last, in the top layer's order.
static void build_top_layer(FlowCtx &p_ctx, BoxId p_icb) {
	LayoutTree &tree = p_ctx.tree;
	tree.top_layer.clear();
	tree.top_layer_nodes.clear();
	for (NodeId n : p_ctx.dom.get_top_layer()) {
		tree.top_layer_nodes.push_back(n);
		const NodeBoxMap::ConstIterator it = tree.node_to_box.find(n);
		if (!it) {
			continue;
		}
		LayoutTree::TopLayerEntry entry;
		entry.node = n;
		entry.box = it->value;
		const ComputedStyle *bs = p_ctx.styles.get_pseudo(n, PSEUDO_ELEMENT_BACKDROP);
		if (bs && bs->display != DISPLAY_NONE) {
			BoxId id = add_box(p_ctx, BOX_BLOCK_CONTAINER, n, bs, PSEUDO_ELEMENT_BACKDROP, false);
			Box &bx = p_ctx.b(id);
			bx.establishes_bfc = true;
			bx.top_layer = true;
			append_child_box(p_ctx, p_icb, id);
			entry.backdrop = id;
		}
		tree.top_layer.push_back(entry);
	}
}

// The element and text nodes of the document that are not under a display: none element: about how many boxes a build makes.
static uint32_t count_rendered_nodes(const Dom &p_dom, const StyleResult &p_styles) {
	uint32_t count = 0;
	const NodeId root = p_dom.get_document_element();
	NodeId id = root;
	while (id != INVALID_NODE) {
		const Node &n = p_dom.get(id);
		bool descend = false;
		if (n.type == NODE_TEXT) {
			count++;
		} else if (n.type == NODE_ELEMENT) {
			const ComputedStyle *style = p_styles.get(p_dom, id);
			if (style && effective_display(*style, false, false) != DISPLAY_NONE) {
				count++;
				descend = true;
			}
		}
		if (descend && n.first_child != INVALID_NODE) {
			id = n.first_child;
			continue;
		}
		// The next sibling of this node, or of the nearest ancestor that has one.
		while (id != root && p_dom.get(id).next_sibling == INVALID_NODE) {
			id = p_dom.get(id).parent;
		}
		id = id == root ? INVALID_NODE : p_dom.get(id).next_sibling;
	}
	return count;
}

void FlowCtx::build() {
	// Reset.
	tree.boxes.clear();
	{
		// A box for about every node that can have one (a few more for anonymous and pseudo-element ones): one block for the array, not a growth
		// by half at a time. (A small page is left to grow by itself: a few boxes cost less than the room for a handful too many.) What is
		// under display: none has no box, and is often most of a page (a tooltip in every cell, closed menus and dialogues), so it is not
		// counted (task 817).
		const uint32_t live = dom.get_live_node_count();
		if (live > 64 && tree.boxes.get_capacity() < live + live / 8) {
			const uint32_t rendered = count_rendered_nodes(dom, styles);
			const uint32_t wanted = rendered + rendered / 8;
			if (tree.boxes.get_capacity() < wanted) {
				tree.boxes.reserve(wanted);
			}
		}
	}
	tree.node_to_box.clear();
	tree.positioned_children.clear();
	// The counters at every element are kept for a page whose styles have counters (task 745): the first layout that finds author counters
	// is thereby made of the same build.
	record_counters = (styles.may_have_counters || styles.may_have_numbered_lists) && dom.get_top_layer().is_empty();
	if (record_counters) {
		if (!tree.counter_states) {
			tree.counter_states = memnew(CounterStates);
		}
		tree.counter_states->clear();
		// (A page whose styles have no counters of their own keeps the counters of its lists alone, task 789.)
		tree.counter_states->lists_only = !styles.may_have_counters;
	} else if (tree.counter_states) {
		memdelete(tree.counter_states);
		tree.counter_states = nullptr;
	}
	// The initial containing block.
	const ComputedStyle *icb_style = shared_icb_style();
	BoxId icb = add_box(*this, BOX_BLOCK_CONTAINER, INVALID_NODE, icb_style, PSEUDO_ELEMENT_NONE, true);
	b(icb).establishes_bfc = true;
	b(icb).border_rect = Rect2(0, 0, tree.viewport_width, tree.viewport_height);

	NodeId root = dom.get_document_element();
	if (root == INVALID_NODE || !dom.is_alive(root)) {
		return;
	}
	const ComputedStyle *rs = styles.get(dom, root);
	if (!rs) {
		return;
	}
	Display d = effective_display(*rs, false, true);
	if (d == DISPLAY_NONE) {
		return;
	}
	if (d == DISPLAY_CONTENTS) {
		d = DISPLAY_BLOCK;
	}
	build_element_box(*this, icb, root, rs, d, false, true);
	// (Kept for a page with counters of its own, at every element, or for one with only lists, at them: a page that turned out to have counters its styles
	// did not say has the states of its lists only, which would not do.)
	if (tree.counter_states && (!tree.counter_states->complete || tree.counter_states->lists_only == tree.counters_author)) {
		memdelete(tree.counter_states); // (nothing to start a rebuild from, or nothing that needs it)
		tree.counter_states = nullptr;
	}
	record_counters = false;

	// Box-tree fix-ups in tree order (anonymous wrapping creates new boxes, which need no further fix-up).
	uint32_t count = tree.boxes.size();
	for (uint32_t i = 0; i < count; i++) {
		fix_up_container(*this, i);
	}
	count = tree.boxes.size();
	if (result_has_first_letter(styles)) { // (a page with no ::first-letter rule skips the pass over every box)
		for (uint32_t i = 0; i < count; i++) {
			apply_first_letter(*this, i); // after every inline formatting context root is known
		}
	}

	build_top_layer(*this, icb);

	tree.has_sticky = false;
	tree.sticky_boxes.clear();
	tree.has_collapsed_tables = false;
	for (uint32_t i = 0; i < tree.boxes.size(); i++) {
		const Box &bx = b(i);
		if (bx.style && bx.type != BOX_TEXT) {
			if (bx.style->position == POSITION_STICKY) {
				tree.has_sticky = true;
				tree.sticky_boxes.push_back(i);
			}
			if (bx.style->border_collapse && (bx.style->display == DISPLAY_TABLE || bx.style->display == DISPLAY_INLINE_TABLE)) {
				tree.has_collapsed_tables = true;
			}
		}
	}
	// Border-collapse tables: the grid lines' widths, from the styles alone.
	if (tree.has_collapsed_tables) {
		for (uint32_t i = 0; i < tree.boxes.size(); i++) {
			if (is_table_box(i) && b(i).style->border_collapse) {
				resolve_collapsed_borders(i);
			}
		}
	}

	// Containing blocks of absolutely and fixed positioned boxes.
	struct Frame {
		BoxId box;
		BoxId abs_cb;
		BoxId fixed_cb;
	};
	LocalVector<Frame> stack;
	stack.push_back({ icb, icb, icb });
	while (!stack.is_empty()) {
		Frame f = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		BoxId abs_cb = f.abs_cb;
		BoxId fixed_cb = f.fixed_cb;
		Box &bx = b(f.box);
		if (f.box != icb && bx.style && bx.type != BOX_TEXT) {
			if (bx.style->position == POSITION_ABSOLUTE || bx.style->position == POSITION_FIXED) {
				// A box in the top layer is contained by the initial containing block whatever its ancestors are.
				const BoxId cb = bx.top_layer ? icb : (bx.style->position == POSITION_ABSOLUTE ? f.abs_cb : f.fixed_cb);
				bx.containing_block = cb;
				tree.positioned_children[cb].push_back(f.box);
			}
			if (establishes_positioned_cb(f.box)) {
				abs_cb = f.box;
				if (bx.style->makes_containing_block()) {
					fixed_cb = f.box;
				}
			}
		}
		// Push children in reverse so positioned_children keeps tree order.
		LocalVector<BoxId> kids;
		for (BoxId c = b(f.box).first_child; c != INVALID_BOX; c = b(c).next_sibling) {
			kids.push_back(c);
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back({ kids[i], abs_cb, fixed_cb });
		}
	}
}

// Perf package (incremental layout): throws away the boxes below an element's box and builds them again from the DOM, the
// way build_element_box() does for a container (list marker, ::before, children, ::after), then applies the same fix-ups.
// The box's own type and style do not change. The caller has freed the old children.
void FlowCtx::rebuild_children(BoxId p_box) {
	Box &bx = b(p_box);
	const NodeId node = bx.node;
	const bool flex_or_grid = bx.type == BOX_FLEX || bx.type == BOX_GRID;
	const ComputedStyle *style = bx.style;
	bx.first_child = INVALID_BOX;
	bx.last_child = INVALID_BOX;
	bx.has_inline_children = false;
	const bool parent_flex_or_grid = bx.parent != INVALID_BOX && (b(bx.parent).type == BOX_FLEX || b(bx.parent).type == BOX_GRID);
	const Display d = effective_display(*style, parent_flex_or_grid, bx.parent == 0);
	const uint32_t first_new = tree.boxes.size();
	// Counters are rebuilt from the owner on: the document has none of its own (layout_incremental() checks), so what a list
	// item needs is its list's counter.
	// A page with counters of its own starts where the document stood at the element (task 745), and what it leaves for the rest of the page
	// is compared with what it left.
	const bool kept_states = counters_kept_for(node);
	LocalVector<CounterScope::Instance> old_exit;
	bool seeded = false;
	if (kept_states) {
		const CounterStates::Pair *pair = tree.counter_states->nodes.getptr(node);
		if (pair) {
			old_exit = pair->exit;
		}
		seeded = pair && counters_seed(node, false);
		if (!seeded) {
			counters_failed = true;
		}
	}
	if (!seeded) {
		counters.clear();
		if (d == DISPLAY_LIST_ITEM) {
			counters_seed_list_item(*this, node);
		}
	}
	counters_enter(*this, node, *style, d);
	if (d == DISPLAY_LIST_ITEM) {
		build_list_marker(*this, p_box, node, style);
	}
	build_pseudo(*this, p_box, node, PSEUDO_ELEMENT_BEFORE, flex_or_grid);
	build_children(*this, p_box, node, flex_or_grid);
	build_pseudo(*this, p_box, node, PSEUDO_ELEMENT_AFTER, flex_or_grid);
	counters_leave(*this);
	if (seeded) {
		counters_rebuilt.insert(node);
		counters_record(node, true);
		if (!counters_failed) {
			counters_settle(dom.get(node).parent, node, old_exit, counters.get_instances());
		}
	}
	fix_up_container(*this, p_box);
	const uint32_t count = tree.boxes.size();
	for (uint32_t i = first_new; i < count; i++) {
		fix_up_container(*this, i);
	}
	apply_first_letter(*this, p_box);
	const uint32_t after = tree.boxes.size();
	for (uint32_t i = first_new; i < after; i++) {
		apply_first_letter(*this, i);
	}
}

// Perf package (board task 208): one child rebuilt without its siblings.

namespace {

// A box that is exactly what the full box tree builds for a plain element child of a block container, flex container or grid
// container: not anonymous, no pseudo-element, a block-level container, flex or grid box. (Replaced boxes are not: they bring parts of
// the control as siblings.)
bool is_plain_block_child(const Box &p_box, const Dom &p_dom) {
	return !p_box.anonymous && p_box.pseudo == PSEUDO_ELEMENT_NONE && p_box.node != INVALID_NODE && p_dom.is_alive(p_box.node) && p_dom.get(p_box.node).type == NODE_ELEMENT && !p_box.inline_level && (p_box.type == BOX_BLOCK_CONTAINER || p_box.type == BOX_FLEX || p_box.type == BOX_GRID);
}

// The box of a child element the DOM has taken away (so its element is gone, or is somewhere else): what plan_child_rebuild() accepts
// as a plain block child, when the element cannot be asked.
bool is_plain_gone_block(const Box &p_box) {
	if (p_box.anonymous || p_box.pseudo != PSEUDO_ELEMENT_NONE || p_box.node == INVALID_NODE || p_box.inline_level || (p_box.type != BOX_BLOCK_CONTAINER && p_box.type != BOX_FLEX && p_box.type != BOX_GRID) || p_box.containing_block != INVALID_BOX || p_box.top_layer || !p_box.style) {
		return false;
	}
	const ComputedStyle &s = *p_box.style;
	// (What plan_child_rebuild() takes for a box that comes, less what only the element could say.)
	return (s.display == DISPLAY_BLOCK || s.display == DISPLAY_FLEX || s.display == DISPLAY_GRID || s.display == DISPLAY_FLOW_ROOT || s.display == DISPLAY_LIST_ITEM) && s.position != POSITION_ABSOLUTE && s.position != POSITION_FIXED && s.position != POSITION_STICKY && s.float_side == 0 && !s.uses_anchor_positioning() && s.writing_mode == WRITING_MODE_HORIZONTAL_TB;
}

} // namespace

// Whether an element whose style changed in geometry alone (Node::layout_geometry_only) can keep its boxes: it has a plain block-level box
// in the flow, that a build of its new style would make again, not a part of a control, not in a page whose boxes are in frames (vertical
// writing), and not the <img> that shows its alt text. An element with nothing in it has its box made new in place instead (renew_empty_child()).
bool FlowCtx::can_keep_boxes(NodeId p_node) {
	if (!dom.is_alive(p_node)) {
		return false;
	}
	const Node &kn = dom.get(p_node);
	if (!tree.keep_geometry_enabled || kn.type != NODE_ELEMENT || !kn.layout_geometry_only || kn.first_child == INVALID_NODE || kn.internal || tree.has_flows || kn.tag == SNAME("img") || (kn.state & STATE_TOP_LAYER) != 0) {
		return false;
	}
	const NodeBoxMap::ConstIterator it = tree.node_to_box.find(p_node);
	if (!it) {
		return false;
	}
	const Box &bx = b(it->value);
	if (!is_plain_block_child(bx, dom) || !bx.style || bx.field_parts || bx.content_image || bx.top_layer || bx.containing_block != INVALID_BOX) {
		return false;
	}
	if (bx.style->position == POSITION_ABSOLUTE || bx.style->position == POSITION_FIXED || bx.style->position == POSITION_STICKY || bx.style->float_side != 0 || bx.style->is_multicol()) {
		return false;
	}
	// Directly in the box of its parent's element, and neither it nor that is a part of a table (a table wraps what it holds, and its columns read
	// every cell) or in columns (a box there may be split across them).
	if (bx.parent == INVALID_BOX || (bx.style->display >= DISPLAY_TABLE && bx.style->display <= DISPLAY_TABLE_CAPTION)) {
		return false;
	}
	for (BoxId a = bx.parent; a != INVALID_BOX; a = b(a).parent) {
		const Box &ab = b(a);
		if (a == bx.parent && (ab.anonymous || ab.node != kn.parent || !ab.style || (ab.style->display >= DISPLAY_TABLE && ab.style->display <= DISPLAY_TABLE_CAPTION))) {
			return false;
		}
		if (ab.style && ab.type == BOX_BLOCK_CONTAINER && ab.style->is_multicol()) {
			return false;
		}
	}
	return true;
}

// The boxes of the owner's children whose element the DOM has taken from it (removed, or put somewhere else): only a plain block child
// is looked at, anything else among the boxes (white space, inline content, a part) is left for plan_child_rebuild() to refuse.
void FlowCtx::find_gone_children(BoxId p_owner, LocalVector<BoxId> &r_gone) {
	r_gone.clear();
	const Box &ob = b(p_owner);
	LocalVector<BoxId> kids;
	get_child_boxes(p_owner, kids);
	for (BoxId k : kids) {
		const Box &kb = b(k);
		if (kb.node != INVALID_NODE && !kb.anonymous && kb.pseudo == PSEUDO_ELEMENT_NONE && (!dom.is_alive(kb.node) || dom.get(kb.node).parent != ob.node)) {
			r_gone.push_back(k);
		}
	}
}

bool FlowCtx::counters_known_at(NodeId p_owner) {
	// Not where a counter counts down: the start value of a reversed one counts what is in its list, which a child that comes or goes changes
	// (an <ol reversed>, reversed()). A page with no counters of its own knows them at its lists and what is in them.
	return record_counters && tree.counters_tracked() && !tree.counter_states->reversed && list_item_step(dom, p_owner) > 0 && (tree.counters_author || is_list_container(dom.get(p_owner).tag));
}

FlowCtx::ChildRebuild FlowCtx::plan_child_rebuild(BoxId p_owner, NodeId p_child, bool p_allow_shape_change, int &r_index, const LocalVector<BoxId> *p_gone, bool p_batch) {
	r_index = -1;
	const Box &ob = b(p_owner);
	if ((ob.type != BOX_BLOCK_CONTAINER && ob.type != BOX_FLEX && ob.type != BOX_GRID) || ob.has_inline_children || ob.anonymous || ob.node == INVALID_NODE || !ob.style) {
		return CHILD_REBUILD_NO;
	}
	if (p_child == INVALID_NODE) {
		return p_gone && !p_gone->is_empty() ? plan_children_gone(p_owner, *p_gone, r_index) : CHILD_REBUILD_NO;
	}
	if (!dom.is_alive(p_child) || dom.get(p_child).type != NODE_ELEMENT || dom.get(p_child).parent != ob.node) {
		return CHILD_REBUILD_NO;
	}
	const bool parent_flex_or_grid = ob.type == BOX_FLEX || ob.type == BOX_GRID;
	const ComputedStyle *cs = styles.get(dom, p_child);
	if (!cs) {
		return CHILD_REBUILD_NO;
	}
	const Display d = effective_display(*cs, parent_flex_or_grid, false);
	// A page whose counters are known at every element (task 745) takes a child that applies counter properties of its own (a row that
	// increments, a list item) like any other: it is built from the counters before it, and counters_settle() checks what it leaves against
	// what it left (task 630). Not where a counter counts down: the start value of a reversed one counts what is in its list, which this
	// child is one of (an <ol reversed>, reversed()).
	const bool counters_known = counters_known_at(ob.node);
	// An absolutely positioned child is only ever replaced by one (its box is placed by its containing block, which the caller finds
	// again once it replaced it: LayoutEngine::layout_incremental() assigns the containing blocks when a positioned box came or went).
	// One that appears, goes away or stops being positioned changes what its siblings are: all of them are rebuilt.
	const bool new_out_of_flow = cs->position == POSITION_ABSOLUTE || cs->position == POSITION_FIXED;
	// What the new box would be.
	bool new_box = false;
	if (d == DISPLAY_NONE) {
		new_box = false;
	} else if ((d == DISPLAY_BLOCK || d == DISPLAY_FLEX || d == DISPLAY_GRID || d == DISPLAY_FLOW_ROOT || d == DISPLAY_LIST_ITEM) && cs->position != POSITION_STICKY && cs->float_side == 0 && !cs->uses_anchor_positioning() && cs->writing_mode == WRITING_MODE_HORIZONTAL_TB && !is_replaced_element(dom, p_child) && (dom.get(p_child).state & STATE_TOP_LAYER) == 0) {
		new_box = true;
		const StringName &tag = dom.get(p_child).tag;
		if (tag == SNAME("br") || tag == SNAME("wbr") || tag == SNAME("select") || tag == SNAME("details") || tag == SNAME("summary")) {
			return CHILD_REBUILD_NO;
		}
		if ((!counters_known && (!cs->misc().counter_reset.is_empty() || !cs->misc().counter_increment.is_empty() || !cs->misc().counter_set.is_empty())) || !cs->content_items.is_empty()) {
			return CHILD_REBUILD_NO;
		}
	} else {
		return CHILD_REBUILD_NO;
	}
	if (is_table_display(ob.style->display)) {
		return CHILD_REBUILD_NO; // a table part wraps its children that are not parts of the next kind down in anonymous ones
	}
	if (!counters_known && is_list_container(dom.get(ob.node).tag) && !can_keep_boxes(p_child)) { // (an item whose geometry alone changed keeps its boxes, and so its number: task 630)
		// The items of a list number each other: a child that is not an item, among children that are not, changes no number.
		if (d == DISPLAY_LIST_ITEM) {
			return CHILD_REBUILD_NO;
		}
		for (NodeId c = dom.get(ob.node).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (c != p_child && dom.get(c).type == NODE_ELEMENT) {
				const ComputedStyle *ss = styles.get(dom, c);
				if (ss && ss->display == DISPLAY_LIST_ITEM) {
					return CHILD_REBUILD_NO;
				}
			}
		}
	}
	// What it is now.
	const NodeBoxMap::ConstIterator it = tree.node_to_box.find(p_child);
	bool old_box = false;
	if (it) {
		const Box &old = b(it->value);
		const bool old_out_of_flow = old.style && (old.style->position == POSITION_ABSOLUTE || old.style->position == POSITION_FIXED);
		if (old.parent != p_owner || old.node != p_child || !is_plain_block_child(old, dom) || (old.containing_block != INVALID_BOX && !old_out_of_flow) || old.top_layer || old_out_of_flow != new_out_of_flow) {
			return CHILD_REBUILD_NO;
		}
		old_box = true;
	}
	const bool has_gone = p_gone && !p_gone->is_empty();
	if (new_out_of_flow && (!(old_box && new_box) || parent_flex_or_grid || has_gone)) {
		return CHILD_REBUILD_NO;
	}
	if (old_box && new_box) {
		if (new_out_of_flow) {
			// Beside inline content a positioned box sits in a line or splits it: only among boxes of elements (the owner's other
			// children are all plain boxes) is it replaced alone.
			LocalVector<BoxId> siblings;
			get_child_boxes(p_owner, siblings);
			for (BoxId k : siblings) {
				if (!is_plain_block_child(b(k), dom) || dom.get(b(k).node).internal) {
					return CHILD_REBUILD_NO; // (the parts of a form control are placed after layout: the owner is rebuilt whole)
				}
			}
		}
		if (has_gone && !p_batch) {
			return CHILD_REBUILD_NO;
		}
		// Only its geometry changed (a size, a margin, a padding, a border width, a gap or a flex factor: Node::layout_geometry_only): the
		// boxes are what a build of the new style would make, so the element keeps them, and is laid out again.
		if (can_keep_boxes(p_child)) {
			return CHILD_REBUILD_KEEP;
		}
		return CHILD_REBUILD_REPLACE;
	}
	if (!old_box && !new_box) {
		return has_gone && !p_batch ? CHILD_REBUILD_NO : CHILD_REBUILD_NOTHING;
	}
	// A box that appears or goes away: the children of the owner stay what a full build makes of them only when each of them is
	// a plain box of an element (so there is no inline content around that the box would split or join, no pseudo-element box
	// to be placed before or after) and the list of them follows the element children in order.
	if (!p_allow_shape_change) {
		return CHILD_REBUILD_NO;
	}
	if (p_batch) {
		// (The owner's list is checked once for all the changed children: batch_shape_ok().)
		return old_box ? CHILD_REBUILD_REMOVE : CHILD_REBUILD_INSERT;
	}
	LocalVector<BoxId> kids;
	get_child_boxes(p_owner, kids);
	if (has_gone) {
		for (BoxId g : *p_gone) {
			if (!is_plain_gone_block(b(g)) || (!counters_known && b(g).style && b(g).style->display == DISPLAY_LIST_ITEM && is_list_container(dom.get(ob.node).tag))) {
				return CHILD_REBUILD_NO;
			}
			kids.erase(g);
		}
	}
	for (BoxId k : kids) {
		if (!is_plain_block_child(b(k), dom)) {
			return CHILD_REBUILD_NO;
		}
	}
	uint32_t at = 0; // the next of kids the DOM's children must meet
	int index = -1;
	for (NodeId c = dom.get(ob.node).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		const Node &cn = dom.get(c);
		if (cn.type != NODE_ELEMENT) {
			continue;
		}
		if (c == p_child) {
			index = (int)at;
			if (old_box) {
				if (at >= kids.size() || b(kids[at]).node != c) {
					return CHILD_REBUILD_NO;
				}
				at++;
			}
			continue;
		}
		if (at < kids.size() && b(kids[at]).node == c) {
			at++;
			continue;
		}
		const ComputedStyle *ss = styles.get(dom, c);
		if (!ss || ss->display != DISPLAY_NONE || cn.internal) {
			return CHILD_REBUILD_NO; // a child without a box that is not hidden (display: contents, details, ...)
		}
	}
	if (index < 0 || at != kids.size()) {
		return CHILD_REBUILD_NO;
	}
	if (old_box) {
		// What is left must still hold a block in flow, or the owner would hold inline content (white space) after all.
		bool in_flow = false;
		for (BoxId k : kids) {
			if (b(k).node != p_child && !is_out_of_flow(k)) {
				in_flow = true;
			}
		}
		if (!in_flow) {
			return CHILD_REBUILD_NO;
		}
	}
	r_index = index;
	return old_box ? CHILD_REBUILD_REMOVE : CHILD_REBUILD_INSERT;
}

// Children went from an owner and none came: the owner's boxes are what a full build makes of what is left when each box that
// stays is a plain element box, in the DOM's order, and one of them is in flow.
FlowCtx::ChildRebuild FlowCtx::plan_children_gone(BoxId p_owner, const LocalVector<BoxId> &p_gone, int &r_index) {
	r_index = -1;
	const Box &ob = b(p_owner);
	if (is_table_display(ob.style->display)) {
		return CHILD_REBUILD_NO;
	}
	// (The items of a list number each other: but where the counters are known at every element, what follows a list item that went is built again.)
	const bool list = is_list_container(dom.get(ob.node).tag) && !counters_known_at(ob.node);
	LocalVector<BoxId> kids;
	get_child_boxes(p_owner, kids);
	for (BoxId g : p_gone) {
		if (!is_plain_gone_block(b(g)) || (list && b(g).style && b(g).style->display == DISPLAY_LIST_ITEM)) {
			return CHILD_REBUILD_NO;
		}
		kids.erase(g);
	}
	for (BoxId k : kids) {
		if (!is_plain_block_child(b(k), dom)) {
			return CHILD_REBUILD_NO;
		}
	}
	uint32_t at = 0;
	bool in_flow = false;
	for (NodeId c = dom.get(ob.node).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		const Node &cn = dom.get(c);
		if (cn.type != NODE_ELEMENT) {
			continue;
		}
		if (at < kids.size() && b(kids[at]).node == c) {
			in_flow = in_flow || !is_out_of_flow(kids[at]);
			at++;
			continue;
		}
		const ComputedStyle *ss = styles.get(dom, c);
		if (!ss || ss->display != DISPLAY_NONE || cn.internal) {
			return CHILD_REBUILD_NO;
		}
		if (list && ss->display == DISPLAY_LIST_ITEM) {
			return CHILD_REBUILD_NO;
		}
	}
	if (at != kids.size() || !in_flow) {
		return CHILD_REBUILD_NO;
	}
	if (list) {
		for (BoxId k : kids) {
			if (b(k).style && b(k).style->display == DISPLAY_LIST_ITEM) {
				return CHILD_REBUILD_NO;
			}
		}
	}
	return CHILD_REBUILD_REMOVE;
}

// Several children of an owner came, went or changed in one update (task 696): each was planned alone (p_batch), and the owner's boxes are
// what a full build makes of it when every box that stays is a plain element box and they follow the DOM's elements, with the ones that
// come put in their places. The walk is the one plan_child_rebuild() makes for a single child, over all of them.
bool FlowCtx::batch_shape_ok(BoxId p_owner, const LocalVector<NodeId> &p_children, const LocalVector<ChildRebuild> &p_kinds, const LocalVector<BoxId> &p_gone) {
	const Box &ob = b(p_owner);
	const bool list = is_list_container(dom.get(ob.node).tag) && !counters_known_at(ob.node);
	LocalVector<BoxId> kids;
	get_child_boxes(p_owner, kids);
	for (BoxId g : p_gone) {
		if (!is_plain_gone_block(b(g)) || (list && b(g).style && b(g).style->display == DISPLAY_LIST_ITEM)) {
			return false;
		}
		kids.erase(g);
	}
	bool removed = !p_gone.is_empty();
	for (uint32_t k = 0; k < p_children.size(); k++) {
		if (p_kinds[k] != CHILD_REBUILD_REMOVE) {
			continue;
		}
		removed = true;
		int at = -1;
		for (uint32_t i = 0; i < kids.size(); i++) {
			if (b(kids[i]).node == p_children[k]) {
				at = (int)i;
				break;
			}
		}
		if (at < 0) {
			return false;
		}
		kids.remove_at(at);
	}
	for (BoxId k : kids) {
		if (!is_plain_block_child(b(k), dom)) {
			return false;
		}
	}
	// (The old box of a child that is rebuilt or kept is not one that stays in its place: where its box goes is the DOM's order, for a child that
	// moved as well.)
	for (uint32_t k = 0; k < p_children.size(); k++) {
		for (uint32_t i = 0; i < kids.size(); i++) {
			if (b(kids[i]).node == p_children[k]) {
				kids.remove_at(i);
				break;
			}
		}
	}
	HashMap<NodeId, ChildRebuild> changed;
	for (uint32_t k = 0; k < p_children.size(); k++) {
		changed[p_children[k]] = p_kinds[k];
	}
	uint32_t at = 0; // the next of kids the DOM's children must meet
	bool inserted = false;
	for (NodeId c = dom.get(ob.node).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		const Node &cn = dom.get(c);
		if (cn.type != NODE_ELEMENT) {
			continue;
		}
		const ChildRebuild *kind = changed.getptr(c);
		if (kind) {
			const ComputedStyle *cs = styles.get(dom, c);
			inserted = inserted || *kind == CHILD_REBUILD_INSERT || ((*kind == CHILD_REBUILD_REPLACE || *kind == CHILD_REBUILD_KEEP) && cs && cs->display != DISPLAY_NONE && cs->position != POSITION_ABSOLUTE && cs->position != POSITION_FIXED && cs->float_side == 0);
			continue; // its box (if it has one) goes where the DOM has the element
		}
		if (at < kids.size() && b(kids[at]).node == c) {
			at++;
			continue;
		}
		const ComputedStyle *ss = styles.get(dom, c);
		if (!ss || ss->display != DISPLAY_NONE || cn.internal) {
			return false; // a child without a box that is not hidden (display: contents, details, ...)
		}
	}
	if (at != kids.size()) {
		return false;
	}
	if (removed) {
		// What is left must still hold a block in flow, or the owner would hold inline content (white space) after all.
		bool in_flow = inserted;
		for (BoxId k : kids) {
			in_flow = in_flow || !is_out_of_flow(k);
		}
		if (!in_flow) {
			return false;
		}
	}
	if (list) {
		// The items of a list number each other: a list with an item that comes, goes or changes is rebuilt whole (plan_child_rebuild() takes no item).
		for (BoxId k : kids) {
			if (b(k).style && b(k).style->display == DISPLAY_LIST_ITEM) {
				return false;
			}
		}
	}
	return true;
}

void FlowCtx::order_child_boxes(BoxId p_owner, const LocalVector<NodeId> &p_children, const LocalVector<BoxId> &p_new_boxes, LocalVector<BoxId> &r_out) {
	// (r_out is the owner's list as it stands, the boxes that went taken out, the old boxes of the changed children still in it.)
	LocalVector<BoxId> kids;
	kids.resize(r_out.size());
	for (uint32_t i = 0; i < r_out.size(); i++) {
		kids[i] = r_out[i];
	}
	r_out.clear();
	HashMap<NodeId, BoxId> existing;
	for (BoxId k : kids) {
		if (b(k).node != INVALID_NODE) {
			existing[b(k).node] = k;
		}
	}
	HashMap<NodeId, BoxId> now;
	for (uint32_t k = 0; k < p_children.size(); k++) {
		now[p_children[k]] = p_new_boxes[k];
	}
	for (NodeId c = dom.get(b(p_owner).node).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		if (dom.get(c).type != NODE_ELEMENT) {
			continue;
		}
		if (const BoxId *nb = now.getptr(c)) {
			if (*nb != INVALID_BOX) {
				r_out.push_back(*nb);
			}
		} else if (const BoxId *eb = existing.getptr(c)) {
			r_out.push_back(*eb);
		}
	}
}

void FlowCtx::get_child_boxes(BoxId p_owner, LocalVector<BoxId> &r_out) {
	collect_children(*this, p_owner, r_out);
}

void FlowCtx::set_child_boxes(BoxId p_owner, const LocalVector<BoxId> &p_children) {
	relink_children(*this, p_owner, p_children);
}

// The rebuild of a child (one plan_child_rebuild() said is CHILD_REBUILD_REPLACE) whose element is empty, the fill of a bar or the spacer
// of a slider: there is nothing in its box but what its style says, so the box it has is made new where it is. False when that is not
// so, and nothing was touched.
bool FlowCtx::renew_empty_child(BoxId p_owner, NodeId p_child, BoxId p_box) {
	const Node &n = dom.get(p_child);
	const Box &old = b(p_box);
	if (tree.counters_author) {
		return false; // (what an element does to the counters is part of building it)
	}
	if (n.first_child != INVALID_NODE || (n.state & STATE_TOP_LAYER) || old.type != BOX_BLOCK_CONTAINER || old.first_child != INVALID_BOX || old.contains_float || old.containing_block != INVALID_BOX || old.ruby != 0 || !old.lines.is_empty() || old.paragraph.is_valid() || !old.text_fragments.is_empty() || old.split_primary != INVALID_BOX || old.split_tail != INVALID_BOX) {
		return false;
	}
	if (!tree.split_groups.is_empty() || !tree.mc_undo.is_empty() || !tree.mc_plan.is_empty() || !tree.mc_planned.is_empty() || !tree.mc_nested.is_empty() || tree.dropped_children.has(p_box)) {
		return false;
	}
	const ComputedStyle *cs = styles.get(dom, p_child);
	const bool parent_flex_or_grid = b(p_owner).type == BOX_FLEX || b(p_owner).type == BOX_GRID;
	if (!cs || effective_display(*cs, parent_flex_or_grid, false) != DISPLAY_BLOCK || cs->position == POSITION_ABSOLUTE || cs->position == POSITION_FIXED || styles.get_pseudo(p_child, PSEUDO_ELEMENT_BEFORE) || styles.get_pseudo(p_child, PSEUDO_ELEMENT_AFTER)) {
		return false;
	}
	// The elements whose box is made from more than their style.
	if (is_replaced_element(dom, p_child) || (!n.internal && n.tag != SNAME("div") && n.tag != SNAME("span") && n.tag != SNAME("i") && n.tag != SNAME("b")) || n.tag == SNAME("-godot-pe-datetime-edit")) {
		return false;
	}
	Box fresh; // what add_box() and build_element_box_inner() make
	fresh.type = BOX_BLOCK_CONTAINER;
	fresh.node = p_child;
	fresh.style = cs;
	fresh.establishes_bfc = box_establishes_bfc(*cs, DISPLAY_BLOCK, parent_flex_or_grid);
	fresh.parent = p_owner;
	fresh.next_sibling = old.next_sibling;
	b(p_box) = std::move(fresh);
	tree.positioned_children.erase(p_box);
	return true;
}

// The box of one child element, built the way build_children() builds it. It is left out of the owner's list (the caller puts it
// in with set_child_boxes()); its own subtree gets the fix-ups. Returns INVALID_BOX when the child generates no box.
BoxId FlowCtx::rebuild_child(BoxId p_owner, NodeId p_child, bool p_inserted) {
	Box &ob = b(p_owner);
	const bool parent_flex_or_grid = ob.type == BOX_FLEX || ob.type == BOX_GRID;
	const ComputedStyle *cs = styles.get(dom, p_child);
	ERR_FAIL_NULL_V(cs, INVALID_BOX);
	const Display d = effective_display(*cs, parent_flex_or_grid, false);
	const BoxId saved_first = ob.first_child;
	const BoxId saved_last = ob.last_child;
	// What the counters are in the owner's scope is not known here: the document has no counters of its own (layout_incremental()
	// checks) and the owner is not a list, so a list item here is one outside a list, which is only built if it is not numbered.
	const bool kept_states = counters_kept_for(p_child);
	LocalVector<CounterScope::Instance> old_exit;
	bool seeded = false;
	if (kept_states) {
		// The counters at the child (task 745): its own states, or for one that has no box yet what the element before it left.
		seeded = counters_seed(p_child, p_inserted);
		if (seeded) {
			if (p_inserted) {
				old_exit = counters.get_instances(); // (it did nothing to the counters before)
			} else {
				old_exit = tree.counter_states->nodes[p_child].exit;
			}
		} else {
			counters_failed = true;
		}
	}
	if (!seeded) {
		counters.clear();
	}
	const uint32_t first_new = tree.boxes.size();
	const BoxId nb = build_element_box(*this, p_owner, p_child, cs, d, parent_flex_or_grid, false);
	if (seeded) {
		counters_rebuilt.insert(p_child);
		if (!counters_failed) {
			if (nb == INVALID_BOX) {
				counters_failed = true; // (it left no states)
			} else if (const CounterStates::Pair *pair = tree.counter_states->nodes.getptr(p_child)) {
				counters_settle(dom.get(p_child).parent, p_child, old_exit, pair->exit);
			} else {
				counters_failed = true;
			}
		}
	}
	// build_element_box() appended the box to the owner's list: take it out again.
	{
		Box &o2 = b(p_owner);
		o2.first_child = saved_first;
		o2.last_child = saved_last;
		if (saved_last != INVALID_BOX) {
			b(saved_last).next_sibling = INVALID_BOX;
		}
	}
	if (nb == INVALID_BOX) {
		return INVALID_BOX;
	}
	b(nb).parent = INVALID_BOX;
	b(nb).next_sibling = INVALID_BOX;
	const uint32_t count = tree.boxes.size();
	for (uint32_t i = first_new; i < count; i++) {
		fix_up_container(*this, i);
	}
	const uint32_t after = tree.boxes.size();
	for (uint32_t i = first_new; i < after; i++) {
		apply_first_letter(*this, i);
	}
	return nb;
}

void LayoutEngine::build_box_tree() {
	FlowCtx ctx(*this);
	ctx.build();
}

} // namespace HtmlUI
