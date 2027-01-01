/**************************************************************************/
/*  html_view_images.cpp                                                  */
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

#include "../layout/image_source.h"
#include "../paint/display_list_builder.h"
#include "../paint/image_decode.h"
#include "html_view.h"

using namespace HtmlUI;

namespace {

// What in a style names pictures: the layout depends on the content image, the list marker's image and a generated image box (their
// size is the picture's); the backgrounds, masks and border image only paint it.
struct StyleImageUse {
	bool layout = false;
	bool paint = false;
};

uint64_t g_key_builds = 0;

} // namespace

uint64_t HtmlView::get_image_key_builds_for_test() {
	return g_key_builds;
}

// The elements that use one of the pictures that has just arrived are marked for layout and paint, and nothing else is: the <img>,
// image input and video poster by their attributes, every element by the urls in its style (and its pseudo-element styles).
void HtmlView::_images_arrived(const Vector<String> &p_keys, bool p_all) {
	HashSet<String> keys;
	for (const String &k : p_keys) {
		keys.insert(k);
	}
	HashMap<String, bool> named; // an address -> whether it is one of the pictures that arrived
	const auto names = [&](const String &p_url) {
		if (p_url.is_empty()) {
			return false;
		}
		if (p_all) {
			return true;
		}
		HashMap<String, bool>::Iterator seen = named.find(p_url);
		if (seen) {
			return seen->value;
		}
		g_key_builds++;
		const bool is_one = keys.has(ImageDecode::key_for(p_url, base_path));
		named.insert(p_url, is_one);
		return is_one;
	};
	const auto layer_uses = [&](const BackgroundLayer &p_layer) {
		return p_layer.image_kind == BackgroundLayer::IMAGE_URL && names(p_layer.url);
	};
	const auto style_uses = [&](const ComputedStyle &p_style, StyleImageUse &r_use) {
		if (names(p_style.generated_image_url) || layer_uses(p_style.inherited_text().list_style_image)) {
			r_use.layout = true;
		}
		for (const ContentItem &item : p_style.content_items) {
			if (item.kind == ContentItem::IMAGE && !item.is_gradient() && names(item.text)) {
				r_use.layout = true;
			}
		}
		if (layer_uses(p_style.effects().border_image_source) || layer_uses(p_style.mask().mask_border_source)) {
			r_use.paint = true;
		}
		for (const BackgroundLayer &l : p_style.background_layers) {
			if (layer_uses(l)) {
				r_use.paint = true;
			}
		}
		for (const BackgroundLayer &l : p_style.mask().mask_image) {
			if (layer_uses(l)) {
				r_use.paint = true;
			}
		}
	};
	bool any = false;
	if (dom.is_alive(dom.get_document())) {
		static const StringName img_tag("img"), input_tag("input"), video_tag("video"), src_attr("src"), poster_attr("poster");
		for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
			if (dom.get(n).type != NODE_ELEMENT) {
				continue;
			}
			StyleImageUse use;
			const StringName &tag = dom.get(n).tag;
			if (tag == img_tag) {
				// (every candidate of a srcset the element could choose is not asked: the one it chose waited)
				use.layout = names(select_image_source(dom, n, &last_env).url);
			} else if (tag == input_tag) {
				const String *src = dom.get_attribute(n, src_attr);
				use.layout = src && names(*src);
			} else if (tag == video_tag) {
				const String *poster = dom.get_attribute(n, poster_attr);
				use.layout = poster && names(*poster);
			}
			if (const ComputedStyle *cs = style_result.get(dom, n)) {
				style_uses(*cs, use);
			}
			if (use.layout) {
				dom.mark_dirty(n, DIRTY_LAYOUT | DIRTY_LAYOUT_SELF | DIRTY_PAINT);
				any = true;
			} else if (use.paint) {
				dom.mark_dirty(n, DIRTY_PAINT);
				any = true;
			}
		}
		for (const StyleResult::PseudoStyle &ps : style_result.pseudo_styles) {
			if (!style_result.styles.has_slot(ps.style_index) || !dom.is_alive(ps.element)) {
				continue;
			}
			StyleImageUse use;
			style_uses(style_result.styles[ps.style_index], use);
			if (use.layout) {
				dom.mark_dirty(ps.element, DIRTY_LAYOUT | DIRTY_LAYOUT_SELF | DIRTY_PAINT);
				any = true;
			} else if (use.paint) {
				dom.mark_dirty(ps.element, DIRTY_PAINT);
				any = true;
			}
		}
	}
	if (any) {
		paint_forced = true;
		queue_update();
	}
}
