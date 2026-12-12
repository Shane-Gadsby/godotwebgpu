/**************************************************************************/
/*  computed_style.cpp                                                    */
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

#include "computed_style.h"

#include "css_values.h"

namespace HtmlUI {

float Length::resolve(float p_basis) const {
	if (kind != FIXED) {
		return 0.0f;
	}
	float r;
	if (calc.is_valid()) {
		r = Object::cast_to<CalcNode>(calc.ptr())->eval(p_basis);
	} else {
		r = px;
		if (p_basis >= 0.0f && percent != 0.0f) {
			r += percent * p_basis / 100.0f;
		}
	}
	return r != r ? 0.0f : CLAMP(r, -CSS_MAX_LENGTH, CSS_MAX_LENGTH); // NaN is 0, infinity is the largest length
}

bool ComputedStyle::has_3d_transform() const {
	for (const TransformFunction &f : transform) {
		switch (f.kind) {
			case TransformFunction::TRANSLATE:
				if (f.z != 0.0f) {
					return true;
				}
				break;
			case TransformFunction::SCALE:
				if (f.z != 1.0f) {
					return true;
				}
				break;
			case TransformFunction::ROTATE3D:
				if (f.axis[0] != 0.0f || f.axis[1] != 0.0f) {
					return true;
				}
				break;
			case TransformFunction::PERSPECTIVE:
			case TransformFunction::BLEND:
				return true;
			case TransformFunction::MATRIX3D:
				// Only the entries that take a point out of the plane or give it depth count.
				if (f.matrix[2] != 0.0f || f.matrix[3] != 0.0f || f.matrix[6] != 0.0f || f.matrix[7] != 0.0f || f.matrix[8] != 0.0f || f.matrix[9] != 0.0f || f.matrix[10] != 1.0f || f.matrix[11] != 0.0f || f.matrix[14] != 0.0f || f.matrix[15] != 1.0f) {
					return true;
				}
				break;
			default:
				break;
		}
	}
	return (translate_property.set && translate_property.z != 0.0f) || (rotate_property.set && (rotate_property.axis[0] != 0.0f || rotate_property.axis[1] != 0.0f)) || (scale_property.set && scale_property.s[2] != 1.0f);
}

bool Length::operator==(const Length &p_other) const {
	if (kind != p_other.kind || px != p_other.px || percent != p_other.percent) {
		return false;
	}
	if (calc.is_valid() != p_other.calc.is_valid()) {
		return false;
	}
	if (calc.is_valid()) {
		return CalcNode::equal(Object::cast_to<CalcNode>(calc.ptr()), Object::cast_to<CalcNode>(p_other.calc.ptr()));
	}
	return true;
}

float ComputedStyle::computed_line_height() const {
	switch (line_height.kind) {
		case LineHeight::LENGTH:
			return line_height.value;
		case LineHeight::NUMBER:
			return line_height.value * font_size;
		default: {
			FontMetrics m = css_get_font_metrics(*this);
			return m.ascent + m.descent + m.line_gap;
		}
	}
}

const ComputedStyle *StyleResult::get(const Dom &p_dom, NodeId p_node) const {
	NodeId id = p_node;
	while (id != INVALID_NODE && p_dom.is_alive(id)) {
		const Node &n = p_dom.get(id);
		if (n.type == NODE_ELEMENT) {
			return n.style_index >= 0 && n.style_index < styles.size() ? &styles[n.style_index] : nullptr;
		}
		id = n.parent;
	}
	return nullptr;
}

const ComputedStyle *StyleResult::get_pseudo(NodeId p_element, PseudoElement p_which) const {
	const int32_t *idx = pseudo_index.getptr((uint64_t(p_element) << 8) | uint64_t(p_which));
	if (!idx || *idx < 0 || *idx >= pseudo_styles.size()) {
		return nullptr;
	}
	int32_t s = pseudo_styles[*idx].style_index;
	return s >= 0 && s < styles.size() ? &styles[s] : nullptr;
}

void css_font_variant_features(const FontVariant &p_variant, Dictionary &r_features) {
	// font-variant-caps
	switch (p_variant.caps) {
		case 1:
			r_features["smcp"] = 1;
			break;
		case 2:
			r_features["smcp"] = 1;
			r_features["c2sc"] = 1;
			break;
		case 3:
			r_features["pcap"] = 1;
			break;
		case 4:
			r_features["pcap"] = 1;
			r_features["c2pc"] = 1;
			break;
		case 5:
			r_features["unic"] = 1;
			break;
		case 6:
			r_features["titl"] = 1;
			break;
		default:
			break;
	}
	// font-variant-position
	if (p_variant.position == 1) {
		r_features["subs"] = 1;
	} else if (p_variant.position == 2) {
		r_features["sups"] = 1;
	}
	// font-variant-ligatures: bits of css_keyword_tables.h's LIG_*.
	const uint16_t lig = p_variant.ligatures;
	if (lig & 1) { // none
		r_features["liga"] = 0;
		r_features["clig"] = 0;
		r_features["dlig"] = 0;
		r_features["hlig"] = 0;
		r_features["calt"] = 0;
	}
	if (lig & 2) {
		r_features["liga"] = 1;
		r_features["clig"] = 1;
	}
	if (lig & 4) {
		r_features["liga"] = 0;
		r_features["clig"] = 0;
	}
	if (lig & 8) {
		r_features["dlig"] = 1;
	}
	if (lig & 16) {
		r_features["dlig"] = 0;
	}
	if (lig & 32) {
		r_features["hlig"] = 1;
	}
	if (lig & 64) {
		r_features["hlig"] = 0;
	}
	if (lig & 128) {
		r_features["calt"] = 1;
	}
	if (lig & 256) {
		r_features["calt"] = 0;
	}
	// font-variant-numeric
	const uint16_t num = p_variant.numeric;
	static const char *const num_tags[8] = { "lnum", "onum", "pnum", "tnum", "frac", "afrc", "ordn", "zero" };
	for (int i = 0; i < 8; i++) {
		if (num & (1 << i)) {
			r_features[num_tags[i]] = 1;
		}
	}
	// font-variant-east-asian
	const uint16_t ea = p_variant.east_asian;
	static const char *const ea_tags[9] = { "jp78", "jp83", "jp90", "jp04", "smpl", "trad", "fwid", "pwid", "ruby" };
	for (int i = 0; i < 9; i++) {
		if (ea & (1 << i)) {
			r_features[ea_tags[i]] = 1;
		}
	}
}

} // namespace HtmlUI
