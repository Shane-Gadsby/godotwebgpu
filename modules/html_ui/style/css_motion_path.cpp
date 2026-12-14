/**************************************************************************/
/*  css_motion_path.cpp                                                   */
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
#include "motion_path.h"

// offset-path, offset-distance, offset-rotate, offset-anchor, offset-position and the offset shorthand (CSS Motion Path 1): parsing,
// serialising, copying and mixing. What they do to the element (style/motion_path.cpp) is a matrix in its transform.

namespace HtmlUI {

namespace {

const char *RAY_SIZES[5] = { "closest-side", "closest-corner", "farthest-side", "farthest-corner", "sides" };
const char *BOX_NAMES[6] = { "border-box", "padding-box", "content-box", "fill-box", "stroke-box", "view-box" };

bool motion_read_box(TokenReader &r, uint8_t &r_box) {
	const CssToken *k = r.peek();
	if (!k || k->type != CSS_TOKEN_IDENT) {
		return false;
	}
	for (int i = 0; i < 6; i++) {
		if (css_ascii_eq(k->value, BOX_NAMES[i])) {
			r.next();
			r_box = (uint8_t)i;
			return true;
		}
	}
	return false;
}

String angle_text(double p_degrees) {
	return css_format_number(p_degrees) + "deg";
}

// A motion length as Chrome writes it: a value that carries a percentage (written, or mixed in by an animation between a percentage and a
// length) stays "0%" at zero and is "calc(0% + 25px)" with a length part, where a plain length is "25px".
String motion_length_text(const Length &p_l) {
	if (p_l.kind == Length::FIXED && p_l.calc.is_null() && (p_l.percent_unit || p_l.percent != 0.0f)) {
		if (p_l.px == 0.0f) {
			return css_format_number(p_l.percent) + "%";
		}
		return "calc(" + css_format_number(p_l.percent) + "% " + (p_l.px < 0 ? "- " + css_format_number(-p_l.px) : "+ " + css_format_number(p_l.px)) + "px)";
	}
	return css_serialize_length(p_l);
}

// The result of mixing two motion lengths: it carries a percentage when either of them did.
Length motion_lerp_length(const Length &p_a, const Length &p_b, double p_t) {
	Length l = css_lerp_length(p_a, p_b, p_t);
	if (l.kind == Length::FIXED && l.calc.is_null() && (p_a.percent_unit || p_b.percent_unit || p_a.percent != 0.0f || p_b.percent != 0.0f)) {
		l.percent_unit = true;
	}
	return l;
}

String position_text(const Length p_v[2]) {
	return motion_length_text(p_v[0]) + " " + motion_length_text(p_v[1]);
}

// ray( <angle> && <ray-size>? && contain? && [at <position>]? )
bool parse_ray(TokenReader &r, const StyleContext &p_ctx, MotionStyle &r_out) {
	const CssToken *k = r.peek();
	if (!k || k->type != CSS_TOKEN_FUNCTION || !css_ascii_eq(k->value, "ray")) {
		return false;
	}
	TokenReader inner;
	if (!r.enter_block(inner)) {
		return false;
	}
	bool have_angle = false, have_size = false, have_contain = false, have_at = false;
	double angle = 0.0;
	uint8_t size = 0;
	Length at[2] = { Length::make_percent(50), Length::make_percent(50) };
	while (!inner.at_end()) {
		const CssToken *t = inner.peek();
		if (t->type == CSS_TOKEN_IDENT) {
			bool matched = false;
			for (int i = 0; i < 5 && !have_size; i++) {
				if (css_ascii_eq(t->value, RAY_SIZES[i])) {
					inner.next();
					size = (uint8_t)i;
					have_size = matched = true;
				}
			}
			if (matched) {
				continue;
			}
			if (!have_contain && css_ascii_eq(t->value, "contain")) {
				inner.next();
				have_contain = true;
				continue;
			}
			if (!have_at && css_ascii_eq(t->value, "at")) {
				inner.next();
				if (!css_parse_position(inner, p_ctx, at)) {
					return false;
				}
				have_at = true;
				continue;
			}
			return false;
		}
		if (!have_angle && css_parse_angle(inner, p_ctx, angle, true)) {
			have_angle = true;
			continue;
		}
		return false;
	}
	if (!have_angle) {
		return false;
	}
	r_out.path = MotionStyle::PATH_RAY;
	r_out.ray_angle = (float)angle;
	r_out.ray_size = size;
	r_out.ray_contain = have_contain;
	r_out.ray_has_at = have_at;
	r_out.ray_at[0] = at[0];
	r_out.ray_at[1] = at[1];
	return true;
}

} // namespace

// none | [ ray() | url() | <basic-shape> | path() ] || <coord-box>
bool css_parse_offset_path(TokenReader &r_reader, const StyleContext &p_ctx, MotionStyle &r_out) {
	const CssToken *k = r_reader.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_IDENT && css_ascii_eq(k->value, "none")) {
		r_reader.next();
		r_out.path = MotionStyle::PATH_NONE;
		return true;
	}
	MotionStyle m = r_out;
	m.path = MotionStyle::PATH_NONE;
	m.box = 0;
	m.box_written = false;
	uint8_t box = 0;
	bool have_box = false;
	if (motion_read_box(r_reader, box)) {
		have_box = true;
	}
	const CssToken *p = r_reader.peek();
	if (p && p->type == CSS_TOKEN_FUNCTION && css_ascii_eq(p->value, "ray")) {
		if (!parse_ray(r_reader, p_ctx, m)) {
			return false;
		}
	} else if (p && (p->type == CSS_TOKEN_FUNCTION || p->type == CSS_TOKEN_URL)) {
		// The shape alone goes to the clip-path parser, which wants to read to the end of what it is given.
		const TokenReader start = r_reader;
		if (p->type == CSS_TOKEN_FUNCTION) {
			TokenReader inner;
			if (!r_reader.enter_block(inner)) {
				return false;
			}
		} else {
			r_reader.next();
		}
		TokenReader slice(start.t + start.i, r_reader.i - start.i);
		ClipPath clip;
		if (!css_parse_clip_path(slice, p_ctx, clip) || clip.kind == ClipPath::NONE || clip.kind == ClipPath::BOX) {
			return false;
		}
		if (clip.kind == ClipPath::URL) {
			m.path = MotionStyle::PATH_URL;
			m.url = clip.url;
		} else {
			m.path = MotionStyle::PATH_SHAPE;
			m.shape = clip.shape;
		}
	} else if (!have_box) {
		return false;
	} else {
		m.path = MotionStyle::PATH_BOX;
	}
	if (!have_box && motion_read_box(r_reader, box)) {
		have_box = true;
	}
	if (have_box) {
		m.box = box;
		m.box_written = true;
	}
	r_out = m;
	return true;
}

bool css_parse_offset_rotate(TokenReader &r_reader, const StyleContext &p_ctx, bool &r_auto, float &r_angle) {
	bool have_kind = false, have_angle = false, is_auto = false, reverse = false;
	double angle = 0.0;
	for (int i = 0; i < 2 && !r_reader.at_end(); i++) {
		if (!have_kind && r_reader.accept_ident("auto")) {
			have_kind = is_auto = true;
		} else if (!have_kind && r_reader.accept_ident("reverse")) {
			have_kind = is_auto = reverse = true;
		} else if (!have_angle && css_parse_angle(r_reader, p_ctx, angle, true)) {
			have_angle = true;
		} else {
			return false;
		}
	}
	if (!have_kind && !have_angle) {
		return false;
	}
	r_auto = is_auto;
	r_angle = (float)(angle + (reverse ? 180.0 : 0.0));
	return true;
}

// offset-position: normal | auto | <position>
bool css_parse_offset_position(TokenReader &r_reader, const StyleContext &p_ctx, MotionStyle &r_out) {
	if (r_reader.accept_ident("normal")) {
		r_out.position_kind = MotionStyle::POSITION_NORMAL;
		return true;
	}
	if (r_reader.accept_ident("auto")) {
		r_out.position_kind = MotionStyle::POSITION_AUTO;
		return true;
	}
	Length pos[2];
	if (!css_parse_position(r_reader, p_ctx, pos)) {
		return false;
	}
	r_out.position_kind = MotionStyle::POSITION_VALUE;
	r_out.position[0] = pos[0];
	r_out.position[1] = pos[1];
	return true;
}

// offset-anchor: auto | <position>
bool css_parse_offset_anchor(TokenReader &r_reader, const StyleContext &p_ctx, MotionStyle &r_out) {
	if (r_reader.accept_ident("auto")) {
		r_out.anchor_auto = true;
		return true;
	}
	Length pos[2];
	if (!css_parse_position(r_reader, p_ctx, pos)) {
		return false;
	}
	r_out.anchor_auto = false;
	r_out.anchor[0] = pos[0];
	r_out.anchor[1] = pos[1];
	return true;
}

namespace {

// A shape as getComputedStyle() writes it for offset-path: path data in its absolute form, and the defaults (the radius closest-side, the
// centre in the middle) left out.
String shape_text(const BasicShape &p_s) {
	switch (p_s.kind) {
		case BasicShape::PATH: {
			const String c = css_svg_path_canonical(p_s.path);
			return "path(\"" + (c.is_empty() ? p_s.path : c) + "\")";
		}
		case BasicShape::CIRCLE:
		case BasicShape::ELLIPSE: {
			const bool circle = p_s.kind == BasicShape::CIRCLE;
			String radii;
			bool all_default = p_s.radius_keyword[0] == BasicShape::RADIUS_CLOSEST_SIDE && (circle || p_s.radius_keyword[1] == BasicShape::RADIUS_CLOSEST_SIDE);
			if (!all_default) {
				for (int i = 0; i < (circle ? 1 : 2); i++) {
					const String one = p_s.radius_keyword[i] == BasicShape::RADIUS_LENGTH ? css_serialize_length(p_s.radius[i]) : String(p_s.radius_keyword[i] == BasicShape::RADIUS_CLOSEST_SIDE ? "closest-side" : "farthest-side");
					radii += (i ? " " : "") + one;
				}
			}
			String s = String(circle ? "circle(" : "ellipse(") + radii;
			if (!(p_s.center[0] == Length::make_percent(50) && p_s.center[1] == Length::make_percent(50))) {
				s += (radii.is_empty() ? "" : " ") + String("at ") + css_serialize_length(p_s.center[0]) + " " + css_serialize_length(p_s.center[1]);
			}
			return s + ")";
		}
		default:
			return css_serialize_basic_shape(p_s);
	}
}

} // namespace

String css_serialize_offset_path(const MotionStyle &p_m) {
	// A coord-box written after a shape, a ray or a url() serialises unless it is border-box, which is the default (Chrome); a box alone
	// always does.
	String box = p_m.box_written && (p_m.box != 0 || p_m.path == MotionStyle::PATH_BOX) ? String(BOX_NAMES[CLAMP((int)p_m.box, 0, 5)]) : String();
	switch (p_m.path) {
		case MotionStyle::PATH_RAY: {
			String s = "ray(" + angle_text(p_m.ray_angle);
			if (p_m.ray_size != 0) {
				s += String(" ") + RAY_SIZES[CLAMP((int)p_m.ray_size, 0, 4)];
			}
			if (p_m.ray_contain) {
				s += " contain";
			}
			if (p_m.ray_has_at) {
				s += " at " + position_text(p_m.ray_at);
			}
			s += ")";
			return box.is_empty() ? s : s + " " + box;
		}
		case MotionStyle::PATH_SHAPE: {
			const String s = shape_text(p_m.shape);
			return box.is_empty() ? s : s + " " + box;
		}
		case MotionStyle::PATH_BOX:
			return box;
		case MotionStyle::PATH_URL: {
			const String s = "url(\"" + p_m.url + "\")";
			return box.is_empty() ? s : s + " " + box;
		}
		default:
			return "none";
	}
}

String css_serialize_offset_rotate(const MotionStyle &p_m) {
	return p_m.rotate_auto ? "auto " + angle_text(p_m.rotate_angle) : angle_text(p_m.rotate_angle);
}

String css_serialize_offset_anchor(const MotionStyle &p_m) {
	return p_m.anchor_auto ? String("auto") : position_text(p_m.anchor);
}

String css_serialize_offset_position(const MotionStyle &p_m) {
	switch (p_m.position_kind) {
		case MotionStyle::POSITION_AUTO:
			return "auto";
		case MotionStyle::POSITION_VALUE:
			return position_text(p_m.position);
		default:
			return "normal";
	}
}

// The shorthand: [position] path distance rotate [/ anchor], the position only when it is not normal.
String css_serialize_offset(const MotionStyle &p_m) {
	String s;
	if (p_m.position_kind != MotionStyle::POSITION_NORMAL) {
		s = css_serialize_offset_position(p_m) + " ";
	}
	s += css_serialize_offset_path(p_m) + " " + motion_length_text(p_m.distance) + " " + css_serialize_offset_rotate(p_m);
	if (!p_m.anchor_auto) {
		s += " / " + css_serialize_offset_anchor(p_m);
	}
	return s;
}

// The longhands. -1: p is not one of them; 0: the value is invalid; 1: stored.
int css_apply_motion_longhand(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	// Parsed into a copy, stored only when it parses; a style whose five longhands are all initial keeps no MotionStyle at all.
	MotionStyle m = s.motion();
	switch (p) {
		case CSS_PROP_OFFSET_PATH:
			if (!css_parse_offset_path(r, ctx, m) || !r.at_end()) {
				return 0;
			}
			break;
		case CSS_PROP_OFFSET_DISTANCE:
			if (!css_parse_length_percentage(r, ctx, m.distance, 0) || !r.at_end()) {
				return 0;
			}
			break;
		case CSS_PROP_OFFSET_ROTATE: {
			bool a = true;
			float angle = 0.0f;
			if (!css_parse_offset_rotate(r, ctx, a, angle) || !r.at_end()) {
				return 0;
			}
			m.rotate_auto = a;
			m.rotate_angle = angle;
			break;
		}
		case CSS_PROP_OFFSET_ANCHOR:
			if (!css_parse_offset_anchor(r, ctx, m) || !r.at_end()) {
				return 0;
			}
			break;
		case CSS_PROP_OFFSET_POSITION:
			if (!css_parse_offset_position(r, ctx, m) || !r.at_end()) {
				return 0;
			}
			break;
		default:
			return -1;
	}
	if (m.is_default()) {
		s.motion_box.unref();
	} else {
		s.motion_mut() = m;
	}
	return 1;
}

bool css_copy_motion_property(CssProp p, const ComputedStyle &from, ComputedStyle &to) {
	if (p < CSS_PROP_OFFSET_PATH || p > CSS_PROP_OFFSET_POSITION) {
		return false;
	}
	if (from.motion_box.is_null() && to.motion_box.is_null()) {
		return true; // both initial
	}
	if (from.motion_box == to.motion_box) {
		return true; // the same box
	}
	const MotionStyle &f = from.motion();
	MotionStyle t = to.motion();
	switch (p) {
		case CSS_PROP_OFFSET_PATH:
			t.path = f.path;
			t.ray_angle = f.ray_angle;
			t.ray_size = f.ray_size;
			t.ray_contain = f.ray_contain;
			t.ray_has_at = f.ray_has_at;
			t.ray_at[0] = f.ray_at[0];
			t.ray_at[1] = f.ray_at[1];
			t.shape = f.shape;
			t.url = f.url;
			t.box = f.box;
			t.box_written = f.box_written;
			break;
		case CSS_PROP_OFFSET_DISTANCE:
			t.distance = f.distance;
			break;
		case CSS_PROP_OFFSET_ROTATE:
			t.rotate_auto = f.rotate_auto;
			t.rotate_angle = f.rotate_angle;
			break;
		case CSS_PROP_OFFSET_ANCHOR:
			t.anchor_auto = f.anchor_auto;
			t.anchor[0] = f.anchor[0];
			t.anchor[1] = f.anchor[1];
			break;
		default:
			t.position_kind = f.position_kind;
			t.position[0] = f.position[0];
			t.position[1] = f.position[1];
			break;
	}
	if (t.is_default()) {
		to.motion_box.unref();
	} else {
		to.motion_mut() = t;
	}
	return true;
}

// Whether two motion lengths serialise differently: `percent_unit` is not part of Length's == but it is what tells "0%" from "0px".
static bool motion_length_differs(const Length &p_a, const Length &p_b) {
	return !(p_a == p_b) || p_a.percent_unit != p_b.percent_unit;
}

static bool motion_position_differs(const Length p_a[2], const Length p_b[2]) {
	return motion_length_differs(p_a[0], p_b[0]) || motion_length_differs(p_a[1], p_b[1]);
}

// The coord-box that css_serialize_offset_path() writes, or -1 for none: the values compared are the ones that serialise.
static int motion_written_box(const MotionStyle &p_m) {
	return p_m.box_written && (p_m.box != 0 || p_m.path == MotionStyle::PATH_BOX) ? CLAMP((int)p_m.box, 0, 5) : -1;
}

static bool motion_path_differs(const MotionStyle &p_a, const MotionStyle &p_b) {
	if (p_a.path != p_b.path) {
		return true;
	}
	switch (p_a.path) {
		case MotionStyle::PATH_RAY:
			if (p_a.ray_angle != p_b.ray_angle || p_a.ray_size != p_b.ray_size || p_a.ray_contain != p_b.ray_contain || p_a.ray_has_at != p_b.ray_has_at) {
				return true;
			}
			if (p_a.ray_has_at && motion_position_differs(p_a.ray_at, p_b.ray_at)) {
				return true;
			}
			break;
		case MotionStyle::PATH_SHAPE:
			if (!(p_a.shape == p_b.shape)) {
				return true;
			}
			break;
		case MotionStyle::PATH_URL:
			if (p_a.url != p_b.url) {
				return true;
			}
			break;
		default:
			break;
	}
	return p_a.path != MotionStyle::PATH_NONE && motion_written_box(p_a) != motion_written_box(p_b);
}

// The values are compared as they are: the five longhands used to be serialised to Strings and those compared (10% of the transitions
// frame, which diffs every element's style each frame). What compares here is what serialises, so the answer is the same.
bool css_motion_styles_differ(const ComputedStyle &p_a, const ComputedStyle &p_b) {
	if (p_a.motion_box == p_b.motion_box) {
		return false; // both initial (the usual case), or the same box
	}
	const MotionStyle &a = p_a.motion();
	const MotionStyle &b = p_b.motion();
	return motion_path_differs(a, b) || motion_length_differs(a.distance, b.distance) || a.rotate_auto != b.rotate_auto || a.rotate_angle != b.rotate_angle || a.anchor_auto != b.anchor_auto || (!a.anchor_auto && motion_position_differs(a.anchor, b.anchor)) || a.position_kind != b.position_kind || (a.position_kind == MotionStyle::POSITION_VALUE && motion_position_differs(a.position, b.position));
}

String css_serialize_motion_property(CssProp p, const ComputedStyle &s) {
	switch (p) {
		case CSS_PROP_OFFSET_PATH:
			return css_serialize_offset_path(s.motion());
		case CSS_PROP_OFFSET_DISTANCE:
			return motion_length_text(s.motion().distance);
		case CSS_PROP_OFFSET_ROTATE:
			return css_serialize_offset_rotate(s.motion());
		case CSS_PROP_OFFSET_ANCHOR:
			return css_serialize_offset_anchor(s.motion());
		case CSS_PROP_OFFSET_POSITION:
			return css_serialize_offset_position(s.motion());
		case CSS_PROP_OFFSET:
			return css_serialize_offset(s.motion());
		default:
			return String();
	}
}

// Mixing (CSS Motion Path 1 section 4, CSS Values 4): lengths, angles and positions blend; a path blends with one of the same kind and
// structure; anything else flips halfway.
bool css_lerp_motion(CssProp p, const ComputedStyle &p_a, const ComputedStyle &p_b, double p_t, ComputedStyle &r_out) {
	const MotionStyle &a = p_a.motion();
	const MotionStyle &b = p_b.motion();
	auto O = [&]() -> MotionStyle & { return r_out.motion_mut(); }; // the style the result goes in, boxed on the first write
	auto flip = [&]() {
		css_copy_motion_property(p, p_t < 0.5 ? p_a : p_b, r_out);
		return true;
	};
	switch (p) {
		case CSS_PROP_OFFSET_DISTANCE:
			O().distance = motion_lerp_length(a.distance, b.distance, p_t);
			return true;
		case CSS_PROP_OFFSET_ROTATE:
			if (a.rotate_auto != b.rotate_auto) {
				return flip();
			}
			O().rotate_auto = a.rotate_auto;
			O().rotate_angle = (float)(a.rotate_angle + (b.rotate_angle - a.rotate_angle) * p_t);
			return true;
		case CSS_PROP_OFFSET_ANCHOR:
			if (a.anchor_auto || b.anchor_auto) {
				return flip();
			}
			O().anchor_auto = false;
			O().anchor[0] = motion_lerp_length(a.anchor[0], b.anchor[0], p_t);
			O().anchor[1] = motion_lerp_length(a.anchor[1], b.anchor[1], p_t);
			return true;
		case CSS_PROP_OFFSET_POSITION:
			if (a.position_kind != MotionStyle::POSITION_VALUE || b.position_kind != MotionStyle::POSITION_VALUE) {
				return flip();
			}
			O().position_kind = MotionStyle::POSITION_VALUE;
			O().position[0] = motion_lerp_length(a.position[0], b.position[0], p_t);
			O().position[1] = motion_lerp_length(a.position[1], b.position[1], p_t);
			return true;
		case CSS_PROP_OFFSET_PATH: {
			if (a.path != b.path || a.box != b.box || a.box_written != b.box_written) {
				return flip();
			}
			if (a.path == MotionStyle::PATH_RAY) {
				if (a.ray_size != b.ray_size || a.ray_contain != b.ray_contain || a.ray_has_at != b.ray_has_at) {
					return flip();
				}
				css_copy_motion_property(p, p_a, r_out);
				O().ray_angle = (float)(a.ray_angle + (b.ray_angle - a.ray_angle) * p_t);
				if (a.ray_has_at) {
					O().ray_at[0] = motion_lerp_length(a.ray_at[0], b.ray_at[0], p_t);
					O().ray_at[1] = motion_lerp_length(a.ray_at[1], b.ray_at[1], p_t);
				}
				return true;
			}
			if (a.path == MotionStyle::PATH_SHAPE) {
				if (a.shape.kind == BasicShape::PATH && b.shape.kind == BasicShape::PATH) {
					String blended;
					if (!css_svg_path_lerp(a.shape.path, b.shape.path, p_t, blended)) {
						return flip();
					}
					css_copy_motion_property(p, p_a, r_out);
					O().shape.path = blended;
					return true;
				}
				ClipPath ca, cb, co;
				ca.kind = cb.kind = ClipPath::SHAPE;
				ca.shape = a.shape;
				cb.shape = b.shape;
				if (!css_lerp_clip_path(ca, cb, p_t, co) || co.kind != ClipPath::SHAPE) {
					return flip();
				}
				css_copy_motion_property(p, p_a, r_out);
				O().shape = co.shape;
				return true;
			}
			return flip();
		}
		default:
			return false;
	}
}

} // namespace HtmlUI
