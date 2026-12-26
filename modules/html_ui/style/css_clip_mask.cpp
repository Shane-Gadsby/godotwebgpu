/**************************************************************************/
/*  css_clip_mask.cpp                                                     */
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

#include "css_keyword_tables.h"
#include "css_values.h"

// clip-path, -webkit-box-reflect (CSS Masking 1 and the WebKit extension): parsing, serialising, interpolating. The mask-* longhands
// are plain lists parsed beside the background ones in style_apply.cpp.

namespace HtmlUI {

bool BasicShape::operator==(const BasicShape &p_other) const {
	if (kind != p_other.kind || evenodd != p_other.evenodd) {
		return false;
	}
	for (int i = 0; i < 4; i++) {
		if (!(edge[i] == p_other.edge[i]) || !(corner[i][0] == p_other.corner[i][0]) || !(corner[i][1] == p_other.corner[i][1])) {
			return false;
		}
	}
	for (int i = 0; i < 2; i++) {
		if (!(radius[i] == p_other.radius[i]) || radius_keyword[i] != p_other.radius_keyword[i] || !(center[i] == p_other.center[i])) {
			return false;
		}
	}
	if (points.size() != p_other.points.size() || path != p_other.path) {
		return false;
	}
	for (int i = 0; i < points.size(); i++) {
		if (!(points[i] == p_other.points[i])) {
			return false;
		}
	}
	return true;
}

bool ClipPath::operator==(const ClipPath &p_other) const {
	return kind == p_other.kind && box == p_other.box && box_written == p_other.box_written && url == p_other.url && (kind != SHAPE || shape == p_other.shape);
}

bool BoxReflect::operator==(const BoxReflect &p_other) const {
	if (none != p_other.none) {
		return false;
	}
	if (none) {
		return true;
	}
	return direction == p_other.direction && offset == p_other.offset && mask.image_kind == p_other.mask.image_kind && mask.url == p_other.mask.url && (mask.image_kind != BackgroundLayer::IMAGE_GRADIENT || mask.gradient.stops.size() == p_other.mask.gradient.stops.size()) && mask_geometry == p_other.mask_geometry;
}

namespace {

const CssKeyword kw_geometry_box[] = { { "border-box", 0 }, { "padding-box", 1 }, { "content-box", 2 }, { "margin-box", 3 }, { "fill-box", 2 }, { "stroke-box", 0 }, { "view-box", 0 } };

bool read_box(TokenReader &r, uint8_t &r_box) {
	const CssToken *k = r.peek();
	if (!k || k->type != CSS_TOKEN_IDENT) {
		return false;
	}
	const int v = css_find_keyword(k->value, kw_geometry_box, 7);
	if (v < 0) {
		return false;
	}
	r.next();
	r_box = (uint8_t)kw_geometry_box[v].value;
	return true;
}

bool parse_lp(TokenReader &r, const StyleContext &p_ctx, Length &r_out, bool p_non_negative = false) {
	return css_parse_length_percentage(r, p_ctx, r_out, p_non_negative ? (uint32_t)LP_NON_NEGATIVE : 0u);
}

// One to four <length-percentage>, expanded as a margin is (top right bottom left).
bool parse_four(TokenReader &r, const StyleContext &p_ctx, Length r_out[4], bool p_non_negative) {
	int n = 0;
	Length v[4];
	while (n < 4 && !r.at_end() && !r.peek_ident("round") && !r.peek_delim('/')) {
		if (!parse_lp(r, p_ctx, v[n], p_non_negative)) {
			return false;
		}
		n++;
	}
	if (n == 0) {
		return false;
	}
	r_out[0] = v[0];
	r_out[1] = n > 1 ? v[1] : v[0];
	r_out[2] = n > 2 ? v[2] : v[0];
	r_out[3] = n > 3 ? v[3] : (n > 1 ? v[1] : v[0]);
	return true;
}

// `round <border-radius>`: one to four radii, optionally `/` one to four vertical ones.
bool parse_round(TokenReader &r, const StyleContext &p_ctx, BasicShape &r_shape) {
	Length h[4], v[4];
	if (!parse_four(r, p_ctx, h, true)) {
		return false;
	}
	if (r.accept_delim('/')) {
		if (!parse_four(r, p_ctx, v, true)) {
			return false;
		}
	} else {
		for (int i = 0; i < 4; i++) {
			v[i] = h[i];
		}
	}
	// The values are in top-left, top-right, bottom-right, bottom-left order, which parse_four's "top right bottom left" expansion matches.
	for (int i = 0; i < 4; i++) {
		r_shape.corner[i][0] = h[i];
		r_shape.corner[i][1] = v[i];
	}
	return true;
}

bool length_has_calc(const Length &p_l) {
	return p_l.calc.is_valid();
}

// rect() and xywh() become an inset(): the offsets from the right and bottom edges are 100% minus the position.
Length from_far_edge(const Length &p_pos) {
	Length l;
	l.px = -p_pos.px;
	l.percent = 100.0f - p_pos.percent;
	return l;
}

bool parse_fill_rule(TokenReader &r, bool &r_evenodd) {
	if (r.accept_ident("evenodd")) {
		r_evenodd = true;
		return true;
	}
	if (r.accept_ident("nonzero")) {
		r_evenodd = false;
		return true;
	}
	return false;
}

bool parse_shape(TokenReader &r_reader, const StyleContext &p_ctx, BasicShape &r_shape) {
	const CssToken *k = r_reader.peek();
	if (!k || k->type != CSS_TOKEN_FUNCTION) {
		return false;
	}
	const String name = k->value.to_lower();
	TokenReader in;
	r_reader.enter_block(in);
	if (name == "inset") {
		r_shape.kind = BasicShape::INSET;
		if (!parse_four(in, p_ctx, r_shape.edge, false)) {
			return false;
		}
		if (in.accept_ident("round") && !parse_round(in, p_ctx, r_shape)) {
			return false;
		}
		return in.at_end();
	}
	if (name == "rect" || name == "xywh") {
		const bool rect = name == "rect";
		r_shape.kind = BasicShape::INSET;
		Length v[4];
		for (int i = 0; i < 4; i++) {
			if (rect && in.accept_ident("auto")) {
				v[i] = (i == 0 || i == 3) ? Length::make_px(0) : Length::make_percent(100);
				continue;
			}
			if (!parse_lp(in, p_ctx, v[i], !rect && i >= 2) || length_has_calc(v[i])) {
				return false;
			}
		}
		if (rect) {
			r_shape.edge[0] = v[0];
			r_shape.edge[1] = from_far_edge(v[1]);
			r_shape.edge[2] = from_far_edge(v[2]);
			r_shape.edge[3] = v[3];
		} else {
			r_shape.edge[0] = v[1];
			r_shape.edge[3] = v[0];
			Length right = from_far_edge(v[0]);
			right.px -= v[2].px;
			right.percent -= v[2].percent;
			Length bottom = from_far_edge(v[1]);
			bottom.px -= v[3].px;
			bottom.percent -= v[3].percent;
			r_shape.edge[1] = right;
			r_shape.edge[2] = bottom;
		}
		if (in.accept_ident("round") && !parse_round(in, p_ctx, r_shape)) {
			return false;
		}
		return in.at_end();
	}
	if (name == "circle" || name == "ellipse") {
		const bool circle = name == "circle";
		r_shape.kind = circle ? BasicShape::CIRCLE : BasicShape::ELLIPSE;
		r_shape.radius_keyword[0] = r_shape.radius_keyword[1] = BasicShape::RADIUS_CLOSEST_SIDE; // omitted
		// 0: no radius here, 1: read one, -1: not a radius.
		auto read_radius = [&](int i) -> int {
			if (in.accept_ident("closest-side")) {
				r_shape.radius_keyword[i] = BasicShape::RADIUS_CLOSEST_SIDE;
				return 1;
			}
			if (in.accept_ident("farthest-side")) {
				r_shape.radius_keyword[i] = BasicShape::RADIUS_FARTHEST_SIDE;
				return 1;
			}
			if (in.at_end() || in.peek_ident("at")) {
				return 0;
			}
			r_shape.radius_keyword[i] = BasicShape::RADIUS_LENGTH;
			return parse_lp(in, p_ctx, r_shape.radius[i], true) ? 1 : -1;
		};
		const int first = read_radius(0);
		if (first < 0) {
			return false;
		}
		if (circle) {
			r_shape.radius_keyword[1] = r_shape.radius_keyword[0];
			r_shape.radius[1] = r_shape.radius[0];
		} else if (first == 1) {
			if (read_radius(1) != 1) {
				return false; // ellipse() takes both radii or none
			}
		}
		if (in.accept_ident("at")) {
			if (!css_parse_position(in, p_ctx, r_shape.center)) {
				return false;
			}
			r_shape.center_written = true;
		}
		return in.at_end();
	}
	if (name == "polygon") {
		r_shape.kind = BasicShape::POLYGON;
		TokenReader save = in;
		if (parse_fill_rule(in, r_shape.evenodd)) {
			if (!in.accept(CSS_TOKEN_COMMA)) {
				return false;
			}
		} else {
			in = save;
		}
		TokenReader part;
		int count = 0;
		while (in.split_comma(part)) {
			Length x, y;
			if (!parse_lp(part, p_ctx, x) || !parse_lp(part, p_ctx, y) || !part.at_end()) {
				return false;
			}
			r_shape.points.push_back(x);
			r_shape.points.push_back(y);
			if (++count > 4096) {
				return false;
			}
		}
		return count >= 1;
	}
	if (name == "path") {
		r_shape.kind = BasicShape::PATH;
		TokenReader save = in;
		if (parse_fill_rule(in, r_shape.evenodd)) {
			if (!in.accept(CSS_TOKEN_COMMA)) {
				return false;
			}
		} else {
			in = save;
		}
		const CssToken *s = in.next();
		if (!s || s->type != CSS_TOKEN_STRING || s->value.length() > 65536) {
			return false;
		}
		r_shape.path = s->value;
		return in.at_end();
	}
	return false;
}

} // namespace

bool css_parse_clip_path(TokenReader &r_reader, const StyleContext &p_ctx, ClipPath &r_out) {
	r_out = ClipPath();
	if (r_reader.accept_ident("none")) {
		return r_reader.at_end();
	}
	const CssToken *k = r_reader.peek();
	if (k && (k->type == CSS_TOKEN_URL || (k->type == CSS_TOKEN_FUNCTION && css_ascii_eq(k->value, "url")))) {
		r_out.kind = ClipPath::URL;
		return css_parse_url(r_reader, p_ctx, r_out.url) && r_reader.at_end();
	}
	// <basic-shape> || <geometry-box>, either order.
	bool have_shape = false, have_box = false;
	while (!r_reader.at_end()) {
		const CssToken *t = r_reader.peek();
		if (t->type == CSS_TOKEN_FUNCTION && !have_shape) {
			if (!parse_shape(r_reader, p_ctx, r_out.shape)) {
				return false;
			}
			have_shape = true;
		} else if (t->type == CSS_TOKEN_IDENT && !have_box && read_box(r_reader, r_out.box)) {
			have_box = true;
		} else {
			return false;
		}
	}
	if (!have_shape && !have_box) {
		return false;
	}
	r_out.kind = have_shape ? ClipPath::SHAPE : ClipPath::BOX;
	r_out.box_written = have_box;
	return true;
}

namespace {

String four_text(const Length p_v[4]) {
	if (p_v[0] == p_v[1] && p_v[1] == p_v[2] && p_v[2] == p_v[3]) {
		return css_serialize_length(p_v[0]);
	}
	if (p_v[0] == p_v[2] && p_v[1] == p_v[3]) {
		return css_serialize_length(p_v[0]) + " " + css_serialize_length(p_v[1]);
	}
	if (p_v[1] == p_v[3]) {
		return css_serialize_length(p_v[0]) + " " + css_serialize_length(p_v[1]) + " " + css_serialize_length(p_v[2]);
	}
	return css_serialize_length(p_v[0]) + " " + css_serialize_length(p_v[1]) + " " + css_serialize_length(p_v[2]) + " " + css_serialize_length(p_v[3]);
}

// A centre component: a written 0% (or left, top) stays "0%", where a zero length is "0px".
String position_text(const Length &p_l) {
	return p_l.kind == Length::FIXED && p_l.calc.is_null() && p_l.percent_unit && p_l.px == 0.0f && p_l.percent == 0.0f ? String("0%") : css_serialize_length(p_l);
}

String radius_text(const BasicShape &p_s, int i) {
	if (p_s.radius_keyword[i] == BasicShape::RADIUS_CLOSEST_SIDE) {
		return "closest-side";
	}
	if (p_s.radius_keyword[i] == BasicShape::RADIUS_FARTHEST_SIDE) {
		return "farthest-side";
	}
	return css_serialize_length(p_s.radius[i]);
}

} // namespace

String css_serialize_basic_shape(const BasicShape &p_s) {
	switch (p_s.kind) {
		case BasicShape::INSET: {
			String out = "inset(" + four_text(p_s.edge);
			bool round = false;
			for (int i = 0; i < 4; i++) {
				round = round || css_serialize_length(p_s.corner[i][0]) != "0px" || css_serialize_length(p_s.corner[i][1]) != "0px";
			}
			if (round) {
				Length h[4] = { p_s.corner[0][0], p_s.corner[1][0], p_s.corner[2][0], p_s.corner[3][0] };
				Length v[4] = { p_s.corner[0][1], p_s.corner[1][1], p_s.corner[2][1], p_s.corner[3][1] };
				out += " round " + four_text(h);
				bool same = true;
				for (int i = 0; i < 4; i++) {
					same = same && h[i] == v[i];
				}
				if (!same) {
					out += " / " + four_text(v);
				}
			}
			return out + ")";
		}
		case BasicShape::CIRCLE: {
			// Chrome leaves out a closest-side radius and a centre that was not written; a written 0% or a keyword (left, top) stays 0%.
			String out = p_s.radius_keyword[0] == BasicShape::RADIUS_CLOSEST_SIDE ? String() : radius_text(p_s, 0);
			if (p_s.center_written || !(p_s.center[0] == Length::make_percent(50)) || !(p_s.center[1] == Length::make_percent(50))) {
				out += String(out.is_empty() ? "at " : " at ") + position_text(p_s.center[0]) + " " + position_text(p_s.center[1]);
			}
			return "circle(" + out + ")";
		}
		case BasicShape::ELLIPSE: {
			String out = p_s.radius_keyword[0] == BasicShape::RADIUS_CLOSEST_SIDE && p_s.radius_keyword[1] == BasicShape::RADIUS_CLOSEST_SIDE ? String() : radius_text(p_s, 0) + " " + radius_text(p_s, 1);
			if (p_s.center_written || !(p_s.center[0] == Length::make_percent(50)) || !(p_s.center[1] == Length::make_percent(50))) {
				out += String(out.is_empty() ? "at " : " at ") + position_text(p_s.center[0]) + " " + position_text(p_s.center[1]);
			}
			return "ellipse(" + out + ")";
		}
		case BasicShape::POLYGON: {
			String out = p_s.evenodd ? "polygon(evenodd, " : "polygon(";
			for (int i = 0; i + 1 < p_s.points.size(); i += 2) {
				out += (i ? ", " : "") + css_serialize_length(p_s.points[i]) + " " + css_serialize_length(p_s.points[i + 1]);
			}
			return out + ")";
		}
		case BasicShape::PATH:
			return String(p_s.evenodd ? "path(evenodd, \"" : "path(\"") + p_s.path + "\")";
	}
	return String();
}

String css_serialize_clip_path(const ClipPath &p_c) {
	static const char *box_names[] = { "border-box", "padding-box", "content-box", "margin-box" };
	switch (p_c.kind) {
		case ClipPath::NONE:
			return "none";
		case ClipPath::URL:
			return "url(\"" + p_c.url + "\")";
		case ClipPath::BOX:
			return box_names[p_c.box & 3];
		case ClipPath::SHAPE:
			return css_serialize_basic_shape(p_c.shape) + (p_c.box_written ? String(" ") + box_names[p_c.box & 3] : String());
	}
	return String();
}

// Basic shapes interpolate when they are of the same kind (a circle with an ellipse too), and polygons with the same number of
// points and fill rule. A shape and none, or two shapes that do not match, flip halfway.
bool css_lerp_clip_path(const ClipPath &p_a, const ClipPath &p_b, double p_t, ClipPath &r_out) {
	if (p_a.kind != ClipPath::SHAPE || p_b.kind != ClipPath::SHAPE || p_a.box != p_b.box) {
		return false;
	}
	const BasicShape &a = p_a.shape;
	const BasicShape &b = p_b.shape;
	const bool round_a = a.kind == BasicShape::CIRCLE || a.kind == BasicShape::ELLIPSE;
	const bool round_b = b.kind == BasicShape::CIRCLE || b.kind == BasicShape::ELLIPSE;
	BasicShape s;
	if (a.kind == BasicShape::INSET && b.kind == BasicShape::INSET) {
		s.kind = BasicShape::INSET;
		for (int i = 0; i < 4; i++) {
			s.edge[i] = css_lerp_length(a.edge[i], b.edge[i], p_t);
			s.corner[i][0] = css_lerp_length(a.corner[i][0], b.corner[i][0], p_t);
			s.corner[i][1] = css_lerp_length(a.corner[i][1], b.corner[i][1], p_t);
		}
	} else if (round_a && round_b) {
		for (int i = 0; i < 2; i++) {
			if (a.radius_keyword[i] != b.radius_keyword[i] || (a.radius_keyword[i] == 0 && false)) {
				return false;
			}
		}
		s.kind = (a.kind == BasicShape::CIRCLE && b.kind == BasicShape::CIRCLE) ? BasicShape::CIRCLE : BasicShape::ELLIPSE;
		s.center_written = a.center_written || b.center_written;
		for (int i = 0; i < 2; i++) {
			const Length ra = a.kind == BasicShape::CIRCLE ? a.radius[0] : a.radius[i];
			const Length rb = b.kind == BasicShape::CIRCLE ? b.radius[0] : b.radius[i];
			s.radius[i] = css_lerp_length(ra, rb, p_t);
			s.radius_keyword[i] = a.radius_keyword[a.kind == BasicShape::CIRCLE ? 0 : i];
			s.center[i] = css_lerp_length(a.center[i], b.center[i], p_t);
		}
	} else if (a.kind == BasicShape::POLYGON && b.kind == BasicShape::POLYGON && a.points.size() == b.points.size() && a.evenodd == b.evenodd) {
		s.kind = BasicShape::POLYGON;
		s.evenodd = a.evenodd;
		for (int i = 0; i < a.points.size(); i++) {
			s.points.push_back(css_lerp_length(a.points[i], b.points[i], p_t));
		}
	} else {
		return false;
	}
	r_out = p_a;
	r_out.shape = s;
	return true;
}

namespace {

bool is_slash(const CssToken *p_token) {
	return p_token && p_token->type == CSS_TOKEN_DELIM && p_token->value == "/";
}

// <number>{1,4} || fill: numbers (px of the image) and percentages (of it). Stops at anything else. False when there is no number.
bool box_image_slice(TokenReader &r, BorderImageSlice &r_out) {
	Length v[4];
	int count = 0;
	bool fill = false;
	for (;;) {
		const CssToken *k = r.peek();
		if (k && k->type == CSS_TOKEN_IDENT && css_ascii_eq(k->value, "fill")) {
			if (fill) {
				return false;
			}
			fill = true;
			r.next();
		} else if (k && (k->type == CSS_TOKEN_NUMBER || k->type == CSS_TOKEN_PERCENTAGE)) {
			if (count >= 4 || k->number < 0.0) {
				return false;
			}
			v[count++] = k->type == CSS_TOKEN_NUMBER ? Length::make_px((float)k->number) : Length::make_percent((float)k->number);
			r.next();
		} else {
			break;
		}
	}
	if (count == 0) {
		return false;
	}
	static const int map[4][4] = { { 0, 0, 0, 0 }, { 0, 1, 0, 1 }, { 0, 1, 2, 1 }, { 0, 1, 2, 3 } };
	for (int i = 0; i < 4; i++) {
		r_out.value[i] = v[map[count - 1][i]];
	}
	r_out.fill = fill;
	return true;
}

// The width (auto, numbers, lengths, percentages) or outset (numbers, lengths) of a box image, up to a `/`, a repeat keyword or the end.
bool box_image_edges(TokenReader &r, const StyleContext &p_ctx, bool p_width, BorderImageEdges &r_out) {
	BorderImageEdge v[4];
	int count = 0;
	for (;;) {
		const CssToken *k = r.peek();
		if (!k || is_slash(k) || (k->type == CSS_TOKEN_IDENT && !(p_width && css_ascii_eq(k->value, "auto")))) {
			break;
		}
		if (count >= 4) {
			return false;
		}
		BorderImageEdge e;
		if (p_width && r.accept_ident("auto")) {
			e.kind = BorderImageEdge::AUTO;
		} else if (k->type == CSS_TOKEN_NUMBER) {
			if (k->number < 0.0) {
				return false;
			}
			e.kind = BorderImageEdge::NUMBER;
			e.number = (float)k->number;
			r.next();
		} else {
			e.kind = BorderImageEdge::LENGTH;
			if (!css_parse_length_percentage(r, p_ctx, e.length, LP_NON_NEGATIVE | (p_width ? 0u : (uint32_t)LP_NO_PERCENT))) {
				return false;
			}
		}
		v[count++] = e;
	}
	if (count == 0) {
		return false;
	}
	static const int map[4][4] = { { 0, 0, 0, 0 }, { 0, 1, 0, 1 }, { 0, 1, 2, 1 }, { 0, 1, 2, 3 } };
	for (int i = 0; i < 4; i++) {
		r_out.side[i] = v[map[count - 1][i]];
	}
	return true;
}

bool box_image_repeat(TokenReader &r, uint8_t &r_x, uint8_t &r_y) {
	auto read = [&](int &r_value) {
		const CssToken *k = r.peek();
		const int i = k && k->type == CSS_TOKEN_IDENT ? css_find_keyword(k->value, kw_border_image_repeat, 4) : -1;
		if (i < 0) {
			return false;
		}
		r.next();
		r_value = kw_border_image_repeat[i].value;
		return true;
	};
	int a = 0, b = 0;
	if (!read(a)) {
		return false;
	}
	b = a;
	read(b);
	r_x = (uint8_t)a;
	r_y = (uint8_t)b;
	return true;
}

// What follows the image of a mask box image: <slice> [/ <width>? [/ <outset>]?]? <repeat>?, in the order of the border-image
// shorthand (as Chrome's -webkit-mask-box-image and -webkit-box-reflect take it). A written slice has `fill`, as Chrome computes it.
bool css_parse_box_image_tail(TokenReader &r, const StyleContext &p_ctx, BorderImageGeometry &r_out) {
	r_out = BorderImageGeometry();
	const CssToken *k = r.peek();
	if (k && (k->type == CSS_TOKEN_NUMBER || k->type == CSS_TOKEN_PERCENTAGE || (k->type == CSS_TOKEN_IDENT && css_ascii_eq(k->value, "fill")))) {
		if (!box_image_slice(r, r_out.slice)) {
			return false;
		}
		r_out.slice.fill = true;
	}
	if (is_slash(r.peek())) {
		r.next();
		const CssToken *w = r.peek();
		if (w && !is_slash(w) && !(w->type == CSS_TOKEN_IDENT && !css_ascii_eq(w->value, "auto"))) {
			if (!box_image_edges(r, p_ctx, true, r_out.width)) {
				return false;
			}
		}
		if (is_slash(r.peek())) {
			r.next();
			if (!box_image_edges(r, p_ctx, false, r_out.outset)) {
				return false;
			}
		}
	}
	if (!r.at_end() && !box_image_repeat(r, r_out.repeat_x, r_out.repeat_y)) {
		return false;
	}
	return r.at_end();
}

String box_image_four_text(const Vector<String> &p_sides) {
	if (p_sides[0] == p_sides[1] && p_sides[1] == p_sides[2] && p_sides[2] == p_sides[3]) {
		return p_sides[0];
	}
	if (p_sides[0] == p_sides[2] && p_sides[1] == p_sides[3]) {
		return p_sides[0] + " " + p_sides[1];
	}
	if (p_sides[1] == p_sides[3]) {
		return p_sides[0] + " " + p_sides[1] + " " + p_sides[2];
	}
	return p_sides[0] + " " + p_sides[1] + " " + p_sides[2] + " " + p_sides[3];
}

String box_image_slice_text(const BorderImageSlice &p_slice) {
	Vector<String> sides;
	for (int i = 0; i < 4; i++) {
		sides.push_back(p_slice.value[i].percent != 0.0f ? css_format_number(p_slice.value[i].percent) + "%" : css_format_number(p_slice.value[i].px));
	}
	return box_image_four_text(sides) + (p_slice.fill ? " fill" : "");
}

String box_image_edges_text(const BorderImageEdges &p_edges) {
	Vector<String> sides;
	for (int i = 0; i < 4; i++) {
		const BorderImageEdge &e = p_edges.side[i];
		sides.push_back(e.kind == BorderImageEdge::AUTO ? String("auto") : (e.kind == BorderImageEdge::NUMBER ? css_format_number(e.number) : css_serialize_length(e.length)));
	}
	return box_image_four_text(sides);
}

String box_image_repeat_text(const BorderImageGeometry &p_g) {
	const String x = css_keyword_name(p_g.repeat_x, kw_border_image_repeat);
	return p_g.repeat_x == p_g.repeat_y ? x : x + " " + css_keyword_name(p_g.repeat_y, kw_border_image_repeat);
}

} // namespace

String css_serialize_box_image_geometry(const BorderImageGeometry &p_g) {
	return box_image_slice_text(p_g.slice) + " / " + box_image_edges_text(p_g.width) + " / " + box_image_edges_text(p_g.outset) + " " + box_image_repeat_text(p_g);
}

// -webkit-box-reflect: none | [above | below | left | right]? <length-percentage>? <image>?
bool css_parse_box_reflect(TokenReader &r_reader, const StyleContext &p_ctx, BoxReflect &r_out) {
	r_out = BoxReflect();
	if (r_reader.accept_ident("none")) {
		return r_reader.at_end();
	}
	r_out.none = false;
	r_out.direction = BoxReflect::BELOW;
	if (r_reader.accept_ident("above")) {
		r_out.direction = BoxReflect::ABOVE;
	} else if (r_reader.accept_ident("below")) {
		r_out.direction = BoxReflect::BELOW;
	} else if (r_reader.accept_ident("left")) {
		r_out.direction = BoxReflect::LEFT;
	} else if (r_reader.accept_ident("right")) {
		r_out.direction = BoxReflect::RIGHT;
	}
	if (!r_reader.at_end()) {
		const CssToken *k = r_reader.peek();
		if (k && (k->type == CSS_TOKEN_DIMENSION || k->type == CSS_TOKEN_PERCENTAGE || k->type == CSS_TOKEN_NUMBER || (k->type == CSS_TOKEN_FUNCTION && (css_ascii_eq(k->value, "calc") || css_ascii_eq(k->value, "min") || css_ascii_eq(k->value, "max") || css_ascii_eq(k->value, "clamp"))))) {
			if (!css_parse_length_percentage(r_reader, p_ctx, r_out.offset)) {
				return false;
			}
		}
	}
	if (!r_reader.at_end()) {
		if (!css_parse_image(r_reader, p_ctx, r_out.mask)) {
			return false;
		}
		// A mask box image: the image, and how it is sliced over the border box.
		return css_parse_box_image_tail(r_reader, p_ctx, r_out.mask_geometry);
	}
	return r_reader.at_end();
}

String css_serialize_box_reflect(const BoxReflect &p_r, const String &p_image) {
	if (p_r.none) {
		return "none";
	}
	static const char *dirs[] = { "below", "above", "left", "right" };
	String out = String(dirs[p_r.direction]) + " " + css_serialize_length(p_r.offset);
	if (!p_image.is_empty()) {
		out += " " + p_image + " " + css_serialize_box_image_geometry(p_r.mask_geometry);
	}
	return out;
}

// ---- mask-* longhands, text stroke, paint-order ----

namespace {

template <typename T, typename F>
bool parse_comma_list(TokenReader &r, Vector<T> &r_items, F p_item) {
	r_items.clear();
	TokenReader part;
	while (r.split_comma(part)) {
		T item;
		if (!p_item(part, item) || !part.at_end()) {
			return false;
		}
		r_items.push_back(item);
	}
	return !r_items.is_empty();
}

const CssKeyword kw_mask_composite[] = { { "add", 0 }, { "subtract", 1 }, { "intersect", 2 }, { "exclude", 3 }, { "source-over", 0 }, { "source-out", 1 }, { "source-in", 2 }, { "xor", 3 } };
const CssKeyword kw_mask_mode[] = { { "match-source", 0 }, { "alpha", 1 }, { "luminance", 2 } };
const CssKeyword kw_mask_repeat1[] = { { "repeat", 0 }, { "no-repeat", 1 }, { "space", 2 }, { "round", 3 } };
// paint-order: the orders of fill, stroke and markers a list of up to three keywords spells (omitted ones follow in that order).
const char *const paint_order_names[6] = { "normal", "fill markers stroke", "stroke fill markers", "stroke markers fill", "markers fill stroke", "markers stroke fill" };

bool mask_read_kw(TokenReader &r, const CssKeyword *p_table, int p_count, int &r_out) {
	const CssToken *k = r.peek();
	if (!k || k->type != CSS_TOKEN_IDENT) {
		return false;
	}
	const int i = css_find_keyword(k->value, p_table, p_count);
	if (i < 0) {
		return false;
	}
	r.next();
	r_out = p_table[i].value;
	return true;
}

} // namespace

// The mask longhands, -webkit-text-stroke-*, -webkit-text-fill-color, paint-order, clip-path and -webkit-box-reflect. -1: p_prop is not
// one of them; 0: the value is invalid; 1: stored.
int css_apply_masking_longhand(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	switch (p) {
		case CSS_PROP_CLIP_PATH: {
			ClipPath v = s.clip().clip_path;
			if (!css_parse_clip_path(r, ctx, v)) {
				return 0;
			}
			s.set_rare(&clip_record::clip_path, v);
			return 1;
		}
		case CSS_PROP_CLIP: {
			// auto | rect(<top>, <right>, <bottom>, <left>), each a length or auto (commas optional). Lengths only: Chrome refuses a percentage.
			ClipRect v;
			if (r.accept_ident("auto")) {
				if (!r.at_end()) {
					return 0;
				}
				s.set_rare(&clip_record::clip_rect, v);
				return 1;
			}
			const CssToken *k = r.peek();
			if (!k || k->type != CSS_TOKEN_FUNCTION || !css_ascii_eq(k->value, "rect")) {
				return 0;
			}
			TokenReader in;
			r.enter_block(in);
			if (!r.at_end()) {
				return 0;
			}
			for (int i = 0; i < 4; i++) {
				if (i > 0) {
					in.accept(CSS_TOKEN_COMMA);
				}
				if (in.accept_ident("auto")) {
					continue;
				}
				float px = 0.0f;
				if (!css_parse_length(in, ctx, px)) {
					return 0;
				}
				v.auto_edge[i] = false;
				v.px[i] = px;
			}
			if (!in.at_end()) {
				return 0;
			}
			v.set = true;
			s.set_rare(&clip_record::clip_rect, v);
			return 1;
		}
		case CSS_PROP__WEBKIT_BOX_REFLECT: {
			BoxReflect v = s.mask().box_reflect;
			if (!css_parse_box_reflect(r, ctx, v)) {
				return 0;
			}
			s.set_rare(&MaskStyle::box_reflect, v);
			return 1;
		}
		case CSS_PROP_MASK_IMAGE: {
			Vector<BackgroundLayer> items;
			if (!parse_comma_list(r, items, [&](TokenReader &part, BackgroundLayer &l) { return css_parse_image(part, ctx, l, true); })) {
				return 0;
			}
			s.set_rare(&mask_record::mask_image, items);
			return 1;
		}
		case CSS_PROP_MASK_POSITION: {
			Vector<MaskPosition> items;
			if (!parse_comma_list(r, items, [&](TokenReader &part, MaskPosition &m) { return css_parse_position(part, ctx, m.v); })) {
				return 0;
			}
			s.set_rare(&mask_record::mask_position, items);
			return 1;
		}
		case CSS_PROP_MASK_SIZE: {
			Vector<MaskSize> items;
			if (!parse_comma_list(r, items, [&](TokenReader &part, MaskSize &z) {
					if (part.accept_ident("cover")) {
						z.keyword = 1;
						return true;
					}
					if (part.accept_ident("contain")) {
						z.keyword = 2;
						return true;
					}
					if (!css_parse_length_percentage(part, ctx, z.v[0], LP_AUTO | LP_NON_NEGATIVE)) {
						return false;
					}
					if (!part.at_end()) {
						return css_parse_length_percentage(part, ctx, z.v[1], LP_AUTO | LP_NON_NEGATIVE);
					}
					return true;
				})) {
				return 0;
			}
			s.set_rare(&mask_record::mask_size, items);
			return 1;
		}
		case CSS_PROP_MASK_REPEAT: {
			Vector<MaskRepeat> items;
			if (!parse_comma_list(r, items, [&](TokenReader &part, MaskRepeat &z) {
					if (part.accept_ident("repeat-x")) {
						z.x = 0;
						z.y = 1;
						return true;
					}
					if (part.accept_ident("repeat-y")) {
						z.x = 1;
						z.y = 0;
						return true;
					}
					int a, b;
					if (!mask_read_kw(part, kw_mask_repeat1, 4, a)) {
						return false;
					}
					b = a;
					if (!part.at_end() && !mask_read_kw(part, kw_mask_repeat1, 4, b)) {
						return false;
					}
					z.x = (uint8_t)a;
					z.y = (uint8_t)b;
					return true;
				})) {
				return 0;
			}
			s.set_rare(&mask_record::mask_repeat, items);
			return 1;
		}
		case CSS_PROP_MASK_ORIGIN:
		case CSS_PROP_MASK_CLIP: {
			const bool clip = p == CSS_PROP_MASK_CLIP;
			Vector<uint8_t> items;
			if (!parse_comma_list(r, items, [&](TokenReader &part, uint8_t &out) {
					if (clip && part.accept_ident("no-clip")) {
						out = 4;
						return true;
					}
					return read_box(part, out);
				})) {
				return 0;
			}
			s.set_rare(clip ? &mask_record::mask_clip : &mask_record::mask_origin, items);
			return 1;
		}
		case CSS_PROP_MASK_COMPOSITE:
		case CSS_PROP_MASK_MODE: {
			const bool composite = p == CSS_PROP_MASK_COMPOSITE;
			Vector<uint8_t> items;
			if (!parse_comma_list(r, items, [&](TokenReader &part, uint8_t &out) {
					int v = 0;
					if (!(composite ? mask_read_kw(part, kw_mask_composite, 8, v) : mask_read_kw(part, kw_mask_mode, 3, v))) {
						return false;
					}
					out = (uint8_t)v;
					return true;
				})) {
				return 0;
			}
			s.set_rare(composite ? &mask_record::mask_composite : &mask_record::mask_mode, items);
			return 1;
		}
		case CSS_PROP_MASK_BORDER_SOURCE: {
			BackgroundLayer l;
			if (!css_parse_image(r, ctx, l) || !r.at_end()) {
				return 0;
			}
			s.set_rare(&MaskStyle::mask_border_source, l);
			return 1;
		}
		case CSS_PROP_MASK_BORDER_SLICE: {
			BorderImageGeometry g = s.mask().mask_border;
			if (!(box_image_slice(r, g.slice) && r.at_end())) {
				return 0;
			}
			s.set_rare(&MaskStyle::mask_border, g);
			return 1;
		}
		case CSS_PROP_MASK_BORDER_WIDTH: {
			BorderImageGeometry g = s.mask().mask_border;
			if (!(box_image_edges(r, ctx, true, g.width) && r.at_end())) {
				return 0;
			}
			s.set_rare(&MaskStyle::mask_border, g);
			return 1;
		}
		case CSS_PROP_MASK_BORDER_OUTSET: {
			BorderImageGeometry g = s.mask().mask_border;
			if (!(box_image_edges(r, ctx, false, g.outset) && r.at_end())) {
				return 0;
			}
			s.set_rare(&MaskStyle::mask_border, g);
			return 1;
		}
		case CSS_PROP_MASK_BORDER_REPEAT: {
			BorderImageGeometry g = s.mask().mask_border;
			if (!(box_image_repeat(r, g.repeat_x, g.repeat_y) && r.at_end())) {
				return 0;
			}
			s.set_rare(&MaskStyle::mask_border, g);
			return 1;
		}
		case CSS_PROP_MASK_BORDER_MODE: {
			uint8_t mode = 0;
			if (r.accept_ident("alpha")) {
				mode = 0;
			} else if (r.accept_ident("luminance")) {
				mode = 1;
			} else {
				return 0;
			}
			s.set_rare(&MaskStyle::mask_border_mode, mode);
			return r.at_end() ? 1 : 0;
		}
		case CSS_PROP_MASK_TYPE: {
			if (r.accept_ident("luminance")) {
				s.set_rare(&mask_record::mask_type, 0);
			} else if (r.accept_ident("alpha")) {
				s.set_rare(&mask_record::mask_type, 1);
			} else {
				return 0;
			}
			return r.at_end() ? 1 : 0;
		}
		case CSS_PROP__WEBKIT_TEXT_STROKE_WIDTH: {
			if (r.accept_ident("thin")) {
				s.text_stroke_width = 1.0f;
			} else if (r.accept_ident("medium")) {
				s.text_stroke_width = 3.0f;
			} else if (r.accept_ident("thick")) {
				s.text_stroke_width = 5.0f;
			} else if (!css_parse_length(r, ctx, s.text_stroke_width, true)) {
				return 0;
			}
			return r.at_end() ? 1 : 0;
		}
		case CSS_PROP__WEBKIT_TEXT_STROKE_COLOR:
		case CSS_PROP__WEBKIT_TEXT_FILL_COLOR: {
			const bool stroke = p == CSS_PROP__WEBKIT_TEXT_STROKE_COLOR;
			bool &current = stroke ? s.text_stroke_current : s.text_fill_current;
			Color &color = stroke ? s.text_stroke_color : s.text_fill_color;
			if (r.accept_ident("currentcolor")) {
				current = true;
				return r.at_end() ? 1 : 0;
			}
			if (!css_parse_color(r, ctx, color) || !r.at_end()) {
				return 0;
			}
			current = false;
			return 1;
		}
		case CSS_PROP_PAINT_ORDER: {
			if (r.accept_ident("normal")) {
				s.paint_order = 0;
				return r.at_end() ? 1 : 0;
			}
			int order[3] = {};
			int n = 0;
			bool seen[3] = {};
			while (!r.at_end() && n < 3) {
				int k = -1;
				if (r.accept_ident("fill")) {
					k = 0;
				} else if (r.accept_ident("stroke")) {
					k = 1;
				} else if (r.accept_ident("markers")) {
					k = 2;
				} else {
					return 0;
				}
				if (seen[k]) {
					return 0;
				}
				seen[k] = true;
				order[n++] = k;
			}
			if (n == 0 || !r.at_end()) {
				return 0;
			}
			for (int k = 0; k < 3; k++) { // keywords left out follow, in the order fill, stroke, markers
				if (!seen[k]) {
					order[n++] = k;
				}
			}
			static const int perms[6][3] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 } };
			for (int i = 0; i < 6; i++) {
				if (perms[i][0] == order[0] && perms[i][1] == order[1] && perms[i][2] == order[2]) {
					s.paint_order = (uint8_t)i;
				}
			}
			return 1;
		}
		default:
			return -1;
	}
}

// One part of the mask border (0 slice, 1 width, 2 outset, 3 repeat), copied; a style with no record that gets the initial one stays so.
static void rare_copy_mask_border(const ComputedStyle &from, ComputedStyle &to, int p_part) {
	BorderImageGeometry g = to.mask().mask_border;
	const BorderImageGeometry &f = from.mask().mask_border;
	switch (p_part) {
		case 0:
			g.slice = f.slice;
			break;
		case 1:
			g.width = f.width;
			break;
		case 2:
			g.outset = f.outset;
			break;
		default:
			g.repeat_x = f.repeat_x;
			g.repeat_y = f.repeat_y;
			break;
	}
	to.set_rare(&MaskStyle::mask_border, g);
}

// Copies one of the longhands above (inherit, initial, unset, animation). False when p is not one.
bool css_copy_masking_property(CssProp p, const ComputedStyle &from, ComputedStyle &to) {
	switch (p) {
		case CSS_PROP_CLIP_PATH:
			to.set_rare(&clip_record::clip_path, from.clip().clip_path);
			return true;
		case CSS_PROP_CLIP:
			to.set_rare(&clip_record::clip_rect, from.clip().clip_rect);
			return true;
		case CSS_PROP__WEBKIT_BOX_REFLECT:
			to.set_rare(&MaskStyle::box_reflect, from.mask().box_reflect);
			return true;
		case CSS_PROP_MASK_IMAGE:
			to.set_rare(&mask_record::mask_image, from.mask().mask_image);
			return true;
		case CSS_PROP_MASK_POSITION:
			to.set_rare(&mask_record::mask_position, from.mask().mask_position);
			return true;
		case CSS_PROP_MASK_SIZE:
			to.set_rare(&mask_record::mask_size, from.mask().mask_size);
			return true;
		case CSS_PROP_MASK_REPEAT:
			to.set_rare(&mask_record::mask_repeat, from.mask().mask_repeat);
			return true;
		case CSS_PROP_MASK_ORIGIN:
			to.set_rare(&mask_record::mask_origin, from.mask().mask_origin);
			return true;
		case CSS_PROP_MASK_CLIP:
			to.set_rare(&mask_record::mask_clip, from.mask().mask_clip);
			return true;
		case CSS_PROP_MASK_COMPOSITE:
			to.set_rare(&mask_record::mask_composite, from.mask().mask_composite);
			return true;
		case CSS_PROP_MASK_MODE:
			to.set_rare(&mask_record::mask_mode, from.mask().mask_mode);
			return true;
		case CSS_PROP_MASK_TYPE:
			to.set_rare(&mask_record::mask_type, from.mask().mask_type);
			return true;
		case CSS_PROP_MASK_BORDER_SOURCE:
			to.set_rare(&MaskStyle::mask_border_source, from.mask().mask_border_source);
			return true;
		case CSS_PROP_MASK_BORDER_SLICE:
			rare_copy_mask_border(from, to, 0);
			return true;
		case CSS_PROP_MASK_BORDER_WIDTH:
			rare_copy_mask_border(from, to, 1);
			return true;
		case CSS_PROP_MASK_BORDER_OUTSET:
			rare_copy_mask_border(from, to, 2);
			return true;
		case CSS_PROP_MASK_BORDER_REPEAT:
			rare_copy_mask_border(from, to, 3);
			return true;
		case CSS_PROP_MASK_BORDER_MODE:
			to.set_rare(&MaskStyle::mask_border_mode, from.mask().mask_border_mode);
			return true;
		case CSS_PROP__WEBKIT_TEXT_STROKE_WIDTH:
			to.text_stroke_width = from.text_stroke_width;
			return true;
		case CSS_PROP__WEBKIT_TEXT_STROKE_COLOR:
			to.text_stroke_color = from.text_stroke_color;
			to.text_stroke_current = from.text_stroke_current;
			return true;
		case CSS_PROP__WEBKIT_TEXT_FILL_COLOR:
			to.text_fill_color = from.text_fill_color;
			to.text_fill_current = from.text_fill_current;
			return true;
		case CSS_PROP_PAINT_ORDER:
			to.paint_order = from.paint_order;
			return true;
		default:
			return false;
	}
}

bool css_masking_styles_differ(const ComputedStyle &a, const ComputedStyle &b) {
	auto same_layer = [](const BackgroundLayer &x, const BackgroundLayer &y) {
		if (x.image_kind != y.image_kind || x.url != y.url) {
			return false;
		}
		if (x.image_kind == BackgroundLayer::IMAGE_GRADIENT) {
			const Gradient &g = x.gradient, &h = y.gradient;
			if (g.kind != h.kind || g.repeating != h.repeating || g.angle_deg != h.angle_deg || g.to_corner != h.to_corner || g.radial_circle != h.radial_circle || g.radial_extent != h.radial_extent || g.stops.size() != h.stops.size() || !(g.center[0] == h.center[0]) || !(g.center[1] == h.center[1]) || !(g.radial_size[0] == h.radial_size[0]) || !(g.radial_size[1] == h.radial_size[1])) {
				return false;
			}
			for (int k = 0; k < g.stops.size(); k++) {
				if (g.stops[k].color != h.stops[k].color || !(g.stops[k].position == h.stops[k].position) || g.stops[k].is_hint != h.stops[k].is_hint) {
					return false;
				}
			}
		}
		return true;
	};
	auto same_layers = [&same_layer](const Vector<BackgroundLayer> &x, const Vector<BackgroundLayer> &y) {
		if (x.size() != y.size()) {
			return false;
		}
		for (int i = 0; i < x.size(); i++) {
			if (!same_layer(x[i], y[i])) {
				return false;
			}
		}
		return true;
	};
	auto same = [](const auto &x, const auto &y) {
		if (x.size() != y.size()) {
			return false;
		}
		for (int i = 0; i < x.size(); i++) {
			if (!(x[i] == y[i])) {
				return false;
			}
		}
		return true;
	};
	return ((a.clip_box != b.clip_box || a.mask_box != b.mask_box) && (!(a.clip().clip_rect == b.clip().clip_rect) || !(a.clip().clip_path == b.clip().clip_path) || !(a.mask().box_reflect == b.mask().box_reflect))) || !same_layers(a.mask().mask_image, b.mask().mask_image) || !same(a.mask().mask_position, b.mask().mask_position) || !same(a.mask().mask_size, b.mask().mask_size) || !same(a.mask().mask_repeat, b.mask().mask_repeat) || !same(a.mask().mask_origin, b.mask().mask_origin) || !same(a.mask().mask_clip, b.mask().mask_clip) || !same(a.mask().mask_composite, b.mask().mask_composite) || !same(a.mask().mask_mode, b.mask().mask_mode) || a.mask().mask_type != b.mask().mask_type || (a.mask_box != b.mask_box && (a.mask().mask_border_mode != b.mask().mask_border_mode || !(a.mask().mask_border == b.mask().mask_border) || !same_layer(a.mask().mask_border_source, b.mask().mask_border_source))) || a.text_stroke_width != b.text_stroke_width || a.text_stroke_color != b.text_stroke_color || a.text_fill_color != b.text_fill_color || a.text_stroke_current != b.text_stroke_current || a.text_fill_current != b.text_fill_current || a.paint_order != b.paint_order;
}

// getComputedStyle for them. False when p is not one.
bool css_serialize_masking_property(CssProp p, const ComputedStyle &s, String &r_out, const String &p_reflect_image, const Vector<String> &p_mask_images, const String &p_mask_border_source) {
	static const char *boxes[] = { "border-box", "padding-box", "content-box", "margin-box", "no-clip" };
	auto join = [&](const Vector<String> &v, const char *p_default) {
		if (v.is_empty()) {
			return String(p_default);
		}
		String o;
		for (int i = 0; i < v.size(); i++) {
			o += (i ? ", " : "") + v[i];
		}
		return o;
	};
	Vector<String> parts;
	switch (p) {
		case CSS_PROP_CLIP_PATH:
			r_out = s.clip().clip_path_synthetic ? String("none") : css_serialize_clip_path(s.clip().clip_path);
			return true;
		case CSS_PROP_CLIP: {
			const ClipRect &c = s.clip().clip_rect;
			if (!c.set) {
				r_out = "auto";
				return true;
			}
			r_out = "rect(";
			for (int i = 0; i < 4; i++) {
				r_out += (i ? ", " : "") + (c.auto_edge[i] ? String("auto") : css_serialize_length(Length::make_px(c.px[i])));
			}
			r_out += ")";
			return true;
		}
		case CSS_PROP__WEBKIT_BOX_REFLECT:
			r_out = css_serialize_box_reflect(s.mask().box_reflect, p_reflect_image);
			return true;
		case CSS_PROP_MASK_IMAGE:
			r_out = join(p_mask_images, "none");
			return true;
		case CSS_PROP_MASK_POSITION:
			for (const MaskPosition &m : s.mask().mask_position) {
				// A zero is the initial 0%: the two spellings parse to the same Length.
				auto text = [](const Length &l) { return (l.kind == Length::FIXED && l.px == 0.0f && l.percent == 0.0f && l.calc.is_null()) ? String("0%") : css_serialize_length(l); };
				parts.push_back(text(m.v[0]) + " " + text(m.v[1]));
			}
			r_out = join(parts, "0% 0%");
			return true;
		case CSS_PROP_MASK_SIZE:
			for (const MaskSize &m : s.mask().mask_size) {
				parts.push_back(m.keyword == 1 ? String("cover") : (m.keyword == 2 ? String("contain") : css_serialize_length(m.v[0]) + (m.v[1].kind == Length::AUTO ? String() : " " + css_serialize_length(m.v[1]))));
			}
			r_out = join(parts, "auto");
			return true;
		case CSS_PROP_MASK_REPEAT:
			for (const MaskRepeat &m : s.mask().mask_repeat) {
				static const char *names[] = { "repeat", "no-repeat", "space", "round" };
				parts.push_back(m.x == m.y ? String(names[m.x & 3]) : String(names[m.x & 3]) + " " + names[m.y & 3]);
			}
			r_out = join(parts, "repeat");
			return true;
		case CSS_PROP_MASK_ORIGIN:
			for (uint8_t b : s.mask().mask_origin) {
				parts.push_back(boxes[b % 5]);
			}
			r_out = join(parts, "border-box");
			return true;
		case CSS_PROP_MASK_CLIP:
			for (uint8_t b : s.mask().mask_clip) {
				parts.push_back(boxes[b % 5]);
			}
			r_out = join(parts, "border-box");
			return true;
		case CSS_PROP_MASK_COMPOSITE:
			for (uint8_t b : s.mask().mask_composite) {
				static const char *names[] = { "add", "subtract", "intersect", "exclude" };
				parts.push_back(names[b & 3]);
			}
			r_out = join(parts, "add");
			return true;
		case CSS_PROP_MASK_MODE:
			for (uint8_t b : s.mask().mask_mode) {
				static const char *names[] = { "match-source", "alpha", "luminance" };
				parts.push_back(names[b % 3]);
			}
			r_out = join(parts, "match-source");
			return true;
		case CSS_PROP_MASK_BORDER_SOURCE:
			r_out = p_mask_border_source.is_empty() ? String("none") : p_mask_border_source;
			return true;
		case CSS_PROP_MASK_BORDER_SLICE:
			r_out = box_image_slice_text(s.mask().mask_border.slice);
			return true;
		case CSS_PROP_MASK_BORDER_WIDTH:
			r_out = box_image_edges_text(s.mask().mask_border.width);
			return true;
		case CSS_PROP_MASK_BORDER_OUTSET:
			r_out = box_image_edges_text(s.mask().mask_border.outset);
			return true;
		case CSS_PROP_MASK_BORDER_REPEAT:
			r_out = box_image_repeat_text(s.mask().mask_border);
			return true;
		case CSS_PROP_MASK_BORDER_MODE:
			r_out = s.mask().mask_border_mode == 1 ? "luminance" : "alpha";
			return true;
		case CSS_PROP_MASK_TYPE:
			r_out = s.mask().mask_type == 1 ? "alpha" : "luminance";
			return true;
		case CSS_PROP__WEBKIT_TEXT_STROKE_WIDTH:
			r_out = css_serialize_length(Length::make_px(s.text_stroke_width));
			return true;
		case CSS_PROP__WEBKIT_TEXT_STROKE_COLOR:
			r_out = css_serialize_color(s.stroke_color());
			return true;
		case CSS_PROP__WEBKIT_TEXT_FILL_COLOR:
			r_out = css_serialize_color(s.fill_color());
			return true;
		case CSS_PROP_PAINT_ORDER:
			r_out = paint_order_names[s.paint_order % 6];
			return true;
		default:
			return false;
	}
}

// mask-position between two styles with the same number of layers: each layer's position blends.
bool css_lerp_mask_position(const ComputedStyle &p_a, const ComputedStyle &p_b, double p_t, ComputedStyle &r_out) {
	Vector<MaskPosition> a = p_a.mask().mask_position, b = p_b.mask().mask_position;
	if (a.is_empty()) {
		a.push_back(MaskPosition()); // the initial value, 0% 0%
	}
	if (b.is_empty()) {
		b.push_back(MaskPosition());
	}
	if (a.size() != b.size()) {
		return false;
	}
	r_out.set_rare(&mask_record::mask_position, Vector<MaskPosition>());
	for (int i = 0; i < a.size(); i++) {
		MaskPosition m;
		m.v[0] = css_lerp_length(a[i].v[0], b[i].v[0], p_t);
		m.v[1] = css_lerp_length(a[i].v[1], b[i].v[1], p_t);
		r_out.mask_mut().mask_position.push_back(m);
	}
	return true;
}

} // namespace HtmlUI
