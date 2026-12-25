/**************************************************************************/
/*  style_animation.cpp                                                   */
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

#include "style_engine_impl.h"
#include "transform_matrix.h"

#include "core/math/math_funcs.h"

// Interpolation of computed values (CSS Values 4 section 4, per animation type), transitions (CSS Transitions 1) and
// keyframe animations (CSS Animations 1).

namespace HtmlUI {

static bool animation_legacy = false;
void html_ui_set_animation_legacy_for_test(bool p_legacy) {
	animation_legacy = p_legacy;
}
bool html_ui_animation_legacy_for_test() {
	return animation_legacy;
}

// ---- Interpolation ----

namespace {

template <typename T>
T lerp_value(T a, T b, double t) {
	return (T)(a + (b - a) * t);
}

Color lerp_color(const Color &a, const Color &b, double t) {
	// Premultiplied sRGB, as Chrome interpolates legacy colours.
	double aa = a.a, ab = b.a;
	double ar = lerp_value(aa, ab, t);
	if (ar <= 0.0) {
		return Color(0, 0, 0, 0);
	}
	double r = (a.r * aa + (b.r * ab - a.r * aa) * t) / ar;
	double g = (a.g * aa + (b.g * ab - a.g * aa) * t) / ar;
	double bl = (a.b * aa + (b.b * ab - a.b * aa) * t) / ar;
	return Color((float)r, (float)g, (float)bl, (float)ar);
}

// interpolate-size: allow-keywords (CSS Values 5, 10.3): a size and a size keyword mix the way two calc-size() with the same basis do. Each side
// is a sum over `size` (a length is a sum that does not use it, a keyword is `size`, a calc-size() is its own sum), the result is the weighted
// sum of the two, of the keyword's kind, and the layout works out `size` for it. Two different keywords, and none, change at 50% as they do
// without it. False when the pair does not mix this way.
static bool lerp_size_keywords(const Length &a, const Length &b, double t, Length &r_out) {
	auto basis_of = [](const Length &l, Length::Kind &r_kind) {
		switch (l.kind) {
			case Length::FIXED:
				return true; // (no basis: a length)
			case Length::AUTO:
			case Length::MIN_CONTENT:
			case Length::MAX_CONTENT:
				r_kind = l.kind;
				return true;
			case Length::FIT_CONTENT:
				if (l.px != 0.0f || l.percent != 0.0f) {
					return false; // fit-content(<length>) is not a basis
				}
				r_kind = l.kind;
				return true;
			default:
				return false;
		}
	};
	Length::Kind ka = Length::FIXED;
	Length::Kind kb = Length::FIXED;
	if (!basis_of(a, ka) || !basis_of(b, kb) || (ka == Length::FIXED && kb == Length::FIXED) || (ka != Length::FIXED && kb != Length::FIXED && ka != kb)) {
		return false;
	}
	if (t <= 0.0) {
		r_out = a;
		return true;
	}
	if (t >= 1.0) {
		r_out = b;
		return true;
	}
	auto node = [](const Length &l) {
		if (l.calc.is_valid()) {
			return Ref<CalcNode>(Object::cast_to<CalcNode>(l.calc.ptr()));
		}
		if (l.kind != Length::FIXED) {
			Ref<CalcNode> size;
			size.instantiate();
			size->op = CalcNode::OP_SIZE;
			return size;
		}
		return CalcNode::make_leaf(l.px, l.percent);
	};
	Ref<CalcNode> sa, sb, sum;
	sa.instantiate();
	sa->op = CalcNode::OP_SCALE;
	sa->scale = (float)(1.0 - t);
	sa->args.push_back(node(a));
	sb.instantiate();
	sb->op = CalcNode::OP_SCALE;
	sb->scale = (float)t;
	sb->args.push_back(node(b));
	sum.instantiate();
	sum->op = CalcNode::OP_SUM;
	sum->args.push_back(sa);
	sum->args.push_back(sb);
	r_out = Length::make(ka != Length::FIXED ? ka : kb);
	r_out.calc = sum;
	return true;
}

Length lerp_length(const Length &a, const Length &b, double t, bool p_size_keywords = false) {
	if (p_size_keywords) {
		Length mixed;
		if (lerp_size_keywords(a, b, t, mixed)) {
			return mixed;
		}
	}
	if (a.kind != Length::FIXED || b.kind != Length::FIXED) {
		return t < 0.5 ? a : b;
	}
	if (a.calc.is_null() && b.calc.is_null()) {
		Length l;
		l.px = lerp_value(a.px, b.px, t);
		l.percent = lerp_value(a.percent, b.percent, t);
		return l;
	}
	auto node = [](const Length &l) {
		return l.calc.is_valid() ? Ref<CalcNode>(Object::cast_to<CalcNode>(l.calc.ptr())) : CalcNode::make_leaf(l.px, l.percent);
	};
	Ref<CalcNode> sa, sb, sum;
	sa.instantiate();
	sa->op = CalcNode::OP_SCALE;
	sa->scale = (float)(1.0 - t);
	sa->args.push_back(node(a));
	sb.instantiate();
	sb->op = CalcNode::OP_SCALE;
	sb->scale = (float)t;
	sb->args.push_back(node(b));
	sum.instantiate();
	sum->op = CalcNode::OP_SUM;
	sum->args.push_back(sa);
	sum->args.push_back(sb);
	Length l;
	l.calc = sum;
	return l;
}

Shadow zero_shadow(bool p_inset, const Color &p_like) {
	Shadow s;
	s.inset = p_inset;
	s.color = Color(p_like.r, p_like.g, p_like.b, 0.0f);
	return s;
}

// The lists below (shadows, filters, transforms) are made in one block of the size of the longer, each function where it stays, from references
// to the two they mix: before task 686 (VAL-9) the list grew by a function at a time, and both functions were copied by value first.
bool lerp_shadows(const Vector<Shadow> &a, const Vector<Shadow> &b, double t, Vector<Shadow> &r_out) {
	const int n = MAX(a.size(), b.size());
	r_out.resize(n);
	Shadow *out = r_out.ptrw();
	Shadow pad_a, pad_b; // the pair of a function the shorter list lacks
	for (int i = 0; i < n; i++) {
		if (i >= a.size()) {
			pad_a = zero_shadow(b[i].inset, b[i].color);
		}
		if (i >= b.size()) {
			pad_b = zero_shadow(a[i].inset, a[i].color);
		}
		const Shadow &sa = i < a.size() ? a[i] : pad_a;
		const Shadow &sb = i < b.size() ? b[i] : pad_b;
		if (sa.inset != sb.inset) {
			return false;
		}
		Shadow &s = out[i];
		s.inset = sa.inset;
		s.color = lerp_color(sa.color, sb.color, t);
		s.offset_x = lerp_value(sa.offset_x, sb.offset_x, t);
		s.offset_y = lerp_value(sa.offset_y, sb.offset_y, t);
		s.blur = MAX(0.0f, lerp_value(sa.blur, sb.blur, t));
		s.spread = lerp_value(sa.spread, sb.spread, t);
	}
	return true;
}

// The function that does nothing, of the same kind (a missing function in the shorter list of a filter animation).
FilterFunction neutral_filter_like(const FilterFunction &f) {
	FilterFunction n;
	n.kind = f.kind;
	n.amount = FilterFunction::identity_amount(f.kind);
	n.color = Color(f.color.r, f.color.g, f.color.b, 0.0f); // a drop-shadow that is not there: no offset, no blur, transparent
	return n;
}

bool lerp_filters(const Vector<FilterFunction> &a, const Vector<FilterFunction> &b, double t, Vector<FilterFunction> &r_out) {
	const int n = MAX(a.size(), b.size());
	r_out.resize(n);
	FilterFunction *out = r_out.ptrw();
	FilterFunction pad_a, pad_b;
	for (int i = 0; i < n; i++) {
		if (i >= a.size()) {
			pad_a = neutral_filter_like(b[i]);
		}
		if (i >= b.size()) {
			pad_b = neutral_filter_like(a[i]);
		}
		const FilterFunction &fa = i < a.size() ? a[i] : pad_a;
		const FilterFunction &fb = i < b.size() ? b[i] : pad_b;
		if (fa.kind != fb.kind || fa.kind == FilterFunction::URL || fa.kind == FilterFunction::SHADER) {
			return false;
		}
		FilterFunction &f = out[i];
		f.kind = fa.kind;
		f.amount = lerp_value(fa.amount, fb.amount, t);
		if (f.kind == FilterFunction::BLUR) {
			f.amount = MAX(0.0f, f.amount);
		} else if (f.kind == FilterFunction::DROP_SHADOW) {
			f.amount = MAX(0.0f, f.amount);
			f.offset_x = lerp_value(fa.offset_x, fb.offset_x, t);
			f.offset_y = lerp_value(fa.offset_y, fb.offset_y, t);
			f.color = lerp_color(fa.color, fb.color, t);
		}
	}
	return true;
}

// What a function of this kind does to nothing: the other list's function is paired with it when one list is shorter.
TransformFunction identity_like(const TransformFunction &f) {
	TransformFunction i;
	i.kind = f.kind;
	if (f.kind == TransformFunction::SCALE) {
		i.args[0].px = 1.0f;
		i.args[1].px = 1.0f;
		i.z = 1.0f;
	} else if (f.kind == TransformFunction::ROTATE3D) {
		for (int k = 0; k < 3; k++) {
			i.axis[k] = f.axis[k];
		}
	}
	return i;
}

// The functions that blend with each other (CSS Transforms 1/2, "interpolation of transform functions"): translate, translateX, ...
// are one family, rotate and rotate3d another, and matrix() and matrix3d() a third.
int family(TransformFunction::Kind k) {
	switch (k) {
		case TransformFunction::TRANSLATE:
			return 0;
		case TransformFunction::SCALE:
			return 1;
		case TransformFunction::ROTATE:
		case TransformFunction::ROTATE3D:
			return 2;
		case TransformFunction::SKEW:
			return 3;
		case TransformFunction::PERSPECTIVE:
			return 4;
		case TransformFunction::MATRIX:
		case TransformFunction::MATRIX3D:
			return 5;
		case TransformFunction::BLEND:
			return 6;
	}
	return 6;
}

// Two rotations of an angle about an axis each: the same axis (or one of them no rotation at all) mixes the angles, so a turn of more
// than a half still goes the long way round; different axes mix by quaternion (the shortest way).
void lerp_rotation(const float a_axis[3], float a_deg, const float b_axis[3], float b_deg, double t, float r_axis[3], float &r_deg) {
	double aa[3] = { a_axis[0], a_axis[1], a_axis[2] };
	double ba[3] = { b_axis[0], b_axis[1], b_axis[2] };
	auto len = [](const double *v) { return Math::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); };
	const double la = len(aa), lb = len(ba);
	// A zero axis is no rotation (rotate3d(0,0,0,a) is the identity in browsers).
	if (la < 1e-9 && lb < 1e-9) {
		r_axis[0] = 0;
		r_axis[1] = 0;
		r_axis[2] = 1;
		r_deg = 0;
		return;
	}
	const bool a_none = la < 1e-9 || a_deg == 0.0f;
	const bool b_none = lb < 1e-9 || b_deg == 0.0f;
	const double *pick = (a_none && lb >= 1e-9) ? ba : aa;
	const double pl = len(pick);
	bool same = a_none || b_none;
	if (!same && la >= 1e-9 && lb >= 1e-9) {
		same = Math::abs(aa[0] / la - ba[0] / lb) < 1e-6 && Math::abs(aa[1] / la - ba[1] / lb) < 1e-6 && Math::abs(aa[2] / la - ba[2] / lb) < 1e-6;
	}
	if (same) {
		r_axis[0] = (float)(pick[0] / pl);
		r_axis[1] = (float)(pick[1] / pl);
		r_axis[2] = (float)(pick[2] / pl);
		r_deg = lerp_value(a_deg, b_deg, t);
		return;
	}
	double axis[3] = {};
	double deg = 0.0;
	css_slerp_rotation(aa, a_deg, ba, b_deg, t, axis, deg);
	r_axis[0] = (float)axis[0];
	r_axis[1] = (float)axis[1];
	r_axis[2] = (float)axis[2];
	r_deg = (float)deg;
}

bool lerp_transforms(const Vector<TransformFunction> &a, const Vector<TransformFunction> &b, double t, Vector<TransformFunction> &r_out) {
	int n = MAX(a.size(), b.size());
	r_out.clear();
	bool pairs = true;
	for (int i = 0; i < n && pairs; i++) {
		if (i < a.size() && i < b.size()) {
			pairs = family(a[i].kind) == family(b[i].kind) && family(a[i].kind) != 6;
		} else {
			pairs = family((i < a.size() ? a[i] : b[i]).kind) != 6;
		}
	}
	if (!pairs) {
		// The lists cannot be paired function by function: the sample is the two lists and how far between them, and the matrices are
		// mixed when the border box is known (percentages in a translation need it).
		TransformFunction f;
		f.kind = TransformFunction::BLEND;
		Ref<TransformBlend> blend;
		blend.instantiate();
		blend->from = a;
		blend->to = b;
		blend->t = t;
		f.blend = blend;
		r_out.push_back(f);
		return true;
	}
	r_out.resize(n);
	TransformFunction *out = r_out.ptrw();
	TransformFunction pad_a, pad_b; // the pair of a function the shorter list lacks
	for (int i = 0; i < n; i++) {
		if (i >= a.size()) {
			pad_a = identity_like(b[i]);
		}
		if (i >= b.size()) {
			pad_b = identity_like(a[i]);
		}
		const TransformFunction &fa = i < a.size() ? a[i] : pad_a;
		const TransformFunction &fb = i < b.size() ? b[i] : pad_b;
		TransformFunction &f = out[i];
		switch (family(fa.kind)) {
			case 0:
				f.kind = TransformFunction::TRANSLATE;
				f.args[0] = lerp_length(fa.args[0], fb.args[0], t);
				f.args[1] = lerp_length(fa.args[1], fb.args[1], t);
				f.z = lerp_value(fa.z, fb.z, t);
				break;
			case 1:
				f.kind = TransformFunction::SCALE;
				f.args[0].px = lerp_value(fa.args[0].px, fb.args[0].px, t);
				f.args[1].px = lerp_value(fa.args[1].px, fb.args[1].px, t);
				f.z = lerp_value(fa.z, fb.z, t);
				break;
			case 2:
				if (fa.kind == TransformFunction::ROTATE && fb.kind == TransformFunction::ROTATE) {
					f.kind = TransformFunction::ROTATE;
					f.args[0].px = lerp_value(fa.args[0].px, fb.args[0].px, t);
				} else {
					const float za[3] = { 0, 0, 1 };
					f.kind = TransformFunction::ROTATE3D;
					lerp_rotation(fa.kind == TransformFunction::ROTATE ? za : fa.axis, fa.args[0].px, fb.kind == TransformFunction::ROTATE ? za : fb.axis, fb.args[0].px, t, f.axis, f.args[0].px);
				}
				break;
			case 3:
				f.kind = TransformFunction::SKEW;
				f.args[0].px = lerp_value(fa.args[0].px, fb.args[0].px, t);
				f.args[1].px = lerp_value(fa.args[1].px, fb.args[1].px, t);
				break;
			case 4: {
				// perspective(): the reciprocals mix (none is 0), CSS Transforms 2.
				const double ia = fa.args[0].px > 0.0f ? 1.0 / fa.args[0].px : 0.0;
				const double ib = fb.args[0].px > 0.0f ? 1.0 / fb.args[0].px : 0.0;
				const double m = ia + (ib - ia) * t;
				f.kind = TransformFunction::PERSPECTIVE;
				f.args[0].px = m > 1e-9 ? (float)(1.0 / m) : 0.0f;
				break;
			}
			default: {
				Matrix4 out_matrix;
				if (!css_interpolate_matrices(Matrix4::from_floats(fa.matrix), Matrix4::from_floats(fb.matrix), t, out_matrix)) {
					return false;
				}
				f.kind = TransformFunction::MATRIX3D;
				out_matrix.to_floats(f.matrix);
				break;
			}
		}
	}
	return true;
}

} // namespace

Color css_lerp_color(const Color &p_a, const Color &p_b, double p_t) {
	return lerp_color(p_a, p_b, p_t);
}

Length css_lerp_length(const Length &p_a, const Length &p_b, double p_t) {
	return lerp_length(p_a, p_b, p_t);
}

bool css_lerp_transforms(const Vector<TransformFunction> &p_a, const Vector<TransformFunction> &p_b, double p_t, Vector<TransformFunction> &r_out) {
	return lerp_transforms(p_a, p_b, p_t, r_out);
}

bool css_lerp_filters(const Vector<FilterFunction> &p_a, const Vector<FilterFunction> &p_b, double p_t, Vector<FilterFunction> &r_out) {
	return lerp_filters(p_a, p_b, p_t, r_out);
}

bool css_property_is_animatable(CssProp p, bool p_allow_discrete) {
	if (p >= CSS_PROP_LONGHAND_COUNT) {
		return false;
	}
	switch (css_property_table[p].anim) {
		case CSS_ANIM_NONE:
			return false;
		case CSS_ANIM_DISCRETE:
		case CSS_ANIM_LIST:
			return p_allow_discrete || p == CSS_PROP_BACKGROUND_POSITION_X || p == CSS_PROP_BACKGROUND_POSITION_Y || p == CSS_PROP_MASK_POSITION;
		default:
			return true;
	}
}

bool css_interpolate_property(CssProp p, const ComputedStyle &from, const ComputedStyle &to, double t, ComputedStyle &out) {
	if (p >= CSS_PROP_LONGHAND_COUNT) {
		return false;
	}
	ComputedStyle &f = const_cast<ComputedStyle &>(from);
	ComputedStyle &o = const_cast<ComputedStyle &>(to);
	auto discrete = [&]() {
		css_copy_property(p, t < 0.5 ? from : to, out);
		return true;
	};
	switch (css_property_table[p].anim) {
		case CSS_ANIM_NONE:
			return false;
		case CSS_ANIM_DISCRETE:
			if (p == CSS_PROP_DISPLAY) {
				// CSS Transitions 2: `display` between none and a box is visible from the start of the transition to its end (a box
				// that appears does so at once, one that goes away stays until the transition is over); between boxes it flips at 50%.
				if (from.display == DISPLAY_NONE && t > 0.0) {
					css_copy_property(p, to, out);
					return true;
				}
				if (to.display == DISPLAY_NONE && t < 1.0) {
					css_copy_property(p, from, out);
					return true;
				}
			}
			return discrete();
		case CSS_ANIM_LENGTH:
		case CSS_ANIM_NUMBER: {
			if (p == CSS_PROP_LINE_HEIGHT) {
				if (from.line_height.kind == to.line_height.kind && from.line_height.kind != LineHeight::NORMAL) {
					out.line_height.kind = from.line_height.kind;
					out.line_height.value = lerp_value(from.line_height.value, to.line_height.value, t);
					return true;
				}
				return discrete();
			}
			if (p == CSS_PROP_VERTICAL_ALIGN) {
				if (from.vertical_align.kind == VerticalAlign::LENGTH && to.vertical_align.kind == VerticalAlign::LENGTH) {
					out.vertical_align.kind = VerticalAlign::LENGTH;
					out.vertical_align.length = lerp_length(from.vertical_align.length, to.vertical_align.length, t);
					return true;
				}
				return discrete();
			}
			if (p == CSS_PROP_TRANSFORM_ORIGIN) {
				for (int i = 0; i < 2; i++) {
					out.set_rare_at(&transform3d_record::transform_origin, i, lerp_length(from.transform3d().transform_origin[i], to.transform3d().transform_origin[i], t));
				}
				out.set_rare(&transform3d_record::transform_origin_z, lerp_value(from.transform3d().transform_origin_z, to.transform3d().transform_origin_z, t));
				return true;
			}
			if (p == CSS_PROP_PERSPECTIVE_ORIGIN) {
				for (int i = 0; i < 2; i++) {
					out.set_rare_at(&transform3d_record::perspective_origin, i, lerp_length(from.transform3d().perspective_origin[i], to.transform3d().perspective_origin[i], t));
				}
				return true;
			}
			if (p == CSS_PROP_PERSPECTIVE) {
				if (from.transform3d().perspective <= 0.0f || to.transform3d().perspective <= 0.0f) {
					return discrete(); // none is no length to mix with
				}
				out.set_rare(&transform3d_record::perspective, MAX(lerp_value(from.transform3d().perspective, to.transform3d().perspective, t), 1.0f));
				return true;
			}
			if (p == CSS_PROP_OBJECT_POSITION) {
				for (int i = 0; i < 2; i++) {
					out.set_rare_at(&transform3d_record::object_position, i, lerp_length(from.transform3d().object_position[i], to.transform3d().object_position[i], t));
				}
				return true;
			}
			if (p == CSS_PROP_TAB_SIZE) {
				out.set_rare(&inherited_text_record::tab_size, (uint8_t)CLAMP(Math::round(lerp_value((double)from.inherited_text().tab_size, (double)to.inherited_text().tab_size, t)), 0.0, 255.0));
				return true;
			}
			if (p == CSS_PROP_ASPECT_RATIO) {
				if (from.aspect_ratio == 0.0f || to.aspect_ratio == 0.0f) {
					return discrete();
				}
				out.aspect_ratio = lerp_value(from.aspect_ratio, to.aspect_ratio, t);
				out.aspect_ratio_auto = false;
				return true;
			}
			Length *lf = css_length_field(p, f);
			if (lf) {
				bool size_keywords = false;
				switch (p) {
					case CSS_PROP_WIDTH:
					case CSS_PROP_HEIGHT:
					case CSS_PROP_MIN_WIDTH:
					case CSS_PROP_MIN_HEIGHT:
					case CSS_PROP_MAX_WIDTH:
					case CSS_PROP_MAX_HEIGHT:
					case CSS_PROP_FLEX_BASIS:
						size_keywords = out.interpolate_size_keywords; // (the element's own value: a keyframe style only has what it declares)
						break;
					default:
						break;
				}
				*css_length_field(p, out) = lerp_length(*lf, *css_length_field(p, o), t, size_keywords);
				return true;
			}
			float *ff = css_float_field(p, f);
			if (ff) {
				float v = lerp_value(*ff, *css_float_field(p, o), t);
				if (p == CSS_PROP_OPACITY) {
					v = CLAMP(v, 0.0f, 1.0f);
				} else if (p == CSS_PROP_FLEX_GROW || p == CSS_PROP_FLEX_SHRINK || p == CSS_PROP_FONT_SIZE || p == CSS_PROP_FONT_STRETCH || (p >= CSS_PROP_BORDER_TOP_WIDTH && p <= CSS_PROP_BORDER_LEFT_WIDTH) || p == CSS_PROP_OUTLINE_WIDTH) {
					v = MAX(v, 0.0f);
				}
				*css_float_field(p, out) = v;
				return true;
			}
			return discrete();
		}
		case CSS_ANIM_INTEGER:
			if (p == CSS_PROP_Z_INDEX) {
				if (from.z_index_auto || to.z_index_auto) {
					return discrete();
				}
				out.z_index = (int)Math::round(lerp_value((double)from.z_index, (double)to.z_index, t));
				out.z_index_auto = false;
				return true;
			}
			out.order = (int)Math::round(lerp_value((double)from.order, (double)to.order, t));
			return true;
		case CSS_ANIM_COLOR: {
			Color *cf = css_color_field(p, f);
			if (!cf) {
				return false;
			}
			*css_color_field(p, out) = lerp_color(*cf, *css_color_field(p, o), t);
			return true;
		}
		case CSS_ANIM_SHADOW: {
			const Vector<Shadow> &a = p == CSS_PROP_BOX_SHADOW ? from.box_shadow : from.inherited_text().text_shadow;
			const Vector<Shadow> &b = p == CSS_PROP_BOX_SHADOW ? to.box_shadow : to.inherited_text().text_shadow;
			Vector<Shadow> r;
			if (!lerp_shadows(a, b, t, r)) {
				return discrete();
			}
			if (p == CSS_PROP_BOX_SHADOW) {
				out.box_shadow = r;
			} else {
				out.set_rare(&inherited_text_record::text_shadow, r);
			}
			return true;
		}
		case CSS_ANIM_TRANSFORM: {
			if (p == CSS_PROP_TRANSLATE) {
				const TranslateProperty &a = from.transform3d().translate_property, &b = to.transform3d().translate_property;
				TranslateProperty r;
				r.set = a.set || b.set;
				r.x = lerp_length(a.x, b.x, t);
				r.y = lerp_length(a.y, b.y, t);
				r.z = lerp_value(a.z, b.z, t);
				out.set_rare(&transform3d_record::translate_property, r);
				return true;
			}
			if (p == CSS_PROP_SCALE) {
				const ScaleProperty &a = from.transform3d().scale_property, &b = to.transform3d().scale_property;
				ScaleProperty r;
				r.set = a.set || b.set;
				for (int i = 0; i < 3; i++) {
					r.s[i] = lerp_value(a.s[i], b.s[i], t);
				}
				out.set_rare(&transform3d_record::scale_property, r);
				return true;
			}
			if (p == CSS_PROP_ROTATE) {
				const RotateProperty &a = from.transform3d().rotate_property, &b = to.transform3d().rotate_property;
				RotateProperty r;
				r.set = a.set || b.set;
				lerp_rotation(a.axis, a.set ? a.angle : 0.0f, b.axis, b.set ? b.angle : 0.0f, t, r.axis, r.angle);
				out.set_rare(&transform3d_record::rotate_property, r);
				return true;
			}
			Vector<TransformFunction> r;
			if (!lerp_transforms(from.transform, to.transform, t, r)) {
				return discrete();
			}
			out.transform = r;
			return true;
		}
		case CSS_ANIM_FILTER: {
			const bool backdrop = p == CSS_PROP_BACKDROP_FILTER;
			Vector<FilterFunction> r;
			if (!lerp_filters(backdrop ? from.effects().backdrop_filter : from.effects().filter, backdrop ? to.effects().backdrop_filter : to.effects().filter, t, r)) {
				return discrete();
			}
			out.set_rare(backdrop ? &effects_record::backdrop_filter : &effects_record::filter, r);
			return true;
		}
		case CSS_ANIM_MOTION:
			return css_lerp_motion(p, from, to, t, out);
		case CSS_ANIM_GODOT_OUTLINE: {
			// Width and colour blend. Between none and a ring, none is a ring of no width in the other's colour (the way a
			// box-shadow grows from nothing), so a ring fades in as it widens.
			GodotOutline a = from.inherited_ui().godot_outline, b = to.inherited_ui().godot_outline;
			a.color = a.resolved(from.color); // (currentcolor is each style's own text colour; a ring in between is a colour)
			b.color = b.resolved(to.color);
			if (a.is_none()) {
				a.color = b.color;
				a.color.a = 0.0f;
			}
			if (b.is_none()) {
				b.color = a.color;
				b.color.a = 0.0f;
			}
			GodotOutline r;
			r.current = false;
			r.width = MAX(0.0f, (float)lerp_value((double)a.width, (double)b.width, t));
			r.color = lerp_color(a.color, b.color, t);
			out.set_rare(&InheritedUiStyle::godot_outline, r);
			return true;
		}
		case CSS_ANIM_CLIP_PATH: {
			ClipPath r;
			if (!css_lerp_clip_path(from.clip().clip_path, to.clip().clip_path, t, r)) {
				return discrete();
			}
			out.set_rare(&clip_record::clip_path, r);
			return true;
		}
		case CSS_ANIM_FONT_WEIGHT:
			out.font_weight = (int)CLAMP(Math::round(lerp_value((double)from.font_weight, (double)to.font_weight, t)), 1.0, 1000.0);
			return true;
		case CSS_ANIM_VISIBILITY:
			if (from.visibility == VISIBILITY_VISIBLE || to.visibility == VISIBILITY_VISIBLE) {
				if (t > 0.0 && t < 1.0) {
					out.visibility = VISIBILITY_VISIBLE;
					return true;
				}
			}
			return discrete();
		case CSS_ANIM_RADIUS: {
			int i = p - CSS_PROP_BORDER_TOP_LEFT_RADIUS;
			if (i < 0 || i > 3) {
				return false;
			}
			out.border_radius[i].horizontal = lerp_length(from.border_radius[i].horizontal, to.border_radius[i].horizontal, t);
			out.border_radius[i].vertical = lerp_length(from.border_radius[i].vertical, to.border_radius[i].vertical, t);
			return true;
		}
		case CSS_ANIM_SHADER_PARAMS: {
			// Per uniform: numbers, vectors and colours blend; anything else (or a uniform only one side sets) flips halfway.
			Vector<ShaderParam> result;
			auto find = [](const Vector<ShaderParam> &p_list, const StringName &p_name) -> const ShaderParam * {
				for (int i = 0; i < p_list.size(); i++) {
					if (p_list[i].name == p_name) {
						return &p_list[i];
					}
				}
				return nullptr;
			};
			auto add = [&](const ShaderParam &p_param) {
				result.push_back(p_param);
			};
			for (int i = 0; i < from.game().godot_shader_params.size(); i++) {
				const ShaderParam &a = from.game().godot_shader_params[i];
				const ShaderParam *b = find(to.game().godot_shader_params, a.name);
				ShaderParam r;
				r.name = a.name;
				if (b && a.value.get_type() == b->value.get_type() && (a.value.get_type() == Variant::FLOAT || a.value.get_type() == Variant::VECTOR2 || a.value.get_type() == Variant::VECTOR3 || a.value.get_type() == Variant::VECTOR4 || a.value.get_type() == Variant::COLOR)) {
					if (a.value.get_type() == Variant::COLOR) {
						r.value = lerp_color((Color)a.value, (Color)b->value, t);
					} else {
						const float ft = (float)t;
						switch (a.value.get_type()) {
							case Variant::FLOAT:
								r.value = (float)a.value + ((float)b->value - (float)a.value) * ft;
								break;
							case Variant::VECTOR2:
								r.value = ((Vector2)a.value).lerp((Vector2)b->value, ft);
								break;
							case Variant::VECTOR3:
								r.value = ((Vector3)a.value).lerp((Vector3)b->value, ft);
								break;
							default:
								r.value = ((Vector4)a.value).lerp((Vector4)b->value, ft);
								break;
						}
					}
					add(r);
				} else if (t < 0.5 || !b) {
					if (t < 0.5) {
						add(a);
					}
				} else {
					add(*b);
				}
			}
			for (int i = 0; i < to.game().godot_shader_params.size(); i++) {
				if (t >= 0.5 && !find(from.game().godot_shader_params, to.game().godot_shader_params[i].name)) {
					add(to.game().godot_shader_params[i]);
				}
			}
			out.set_rare(&game_record::godot_shader_params, result);
			return true;
		}
		case CSS_ANIM_LIST: {
			if (p == CSS_PROP_MASK_POSITION) {
				return css_lerp_mask_position(from, to, t, out) || discrete();
			}
			if ((p == CSS_PROP_BACKGROUND_POSITION_X || p == CSS_PROP_BACKGROUND_POSITION_Y) && from.background_layers.size() == to.background_layers.size() && out.background_layers.size() == from.background_layers.size()) {
				int axis = p == CSS_PROP_BACKGROUND_POSITION_X ? 0 : 1;
				for (int i = 0; i < from.background_layers.size(); i++) {
					out.background_layers.write[i].position[axis] = lerp_length(from.background_layers[i].position[axis], to.background_layers[i].position[axis], t);
				}
				// getComputedStyle reads the animated list, one value per image.
				const BackgroundWritten::Kind kind = axis == 0 ? BackgroundWritten::POSITION_X : BackgroundWritten::POSITION_Y;
				out.background_written.count[kind] = (uint16_t)out.background_layers.size();
				for (int i = 0; i < out.background_layers.size(); i++) {
					out.background_written.set(kind, i, out.background_layers[i]);
				}
				return true;
			}
			return discrete();
		}
		default:
			return false;
	}
}

// ---- Transitions and animations ----

namespace {

// Whether a longhand has the same value in both styles: a typed comparison where the field is easy to reach (colours,
// lengths, numbers), the serialised values otherwise.
bool property_values_equal(CssProp p, const ComputedStyle &a, const ComputedStyle &b, StyleEngine::AnimationTickStats *p_stats = nullptr) {
	if (p_stats) {
		p_stats->change_longhand_compares++;
	}
	ComputedStyle &ma = const_cast<ComputedStyle &>(a);
	ComputedStyle &mb = const_cast<ComputedStyle &>(b);
	if (const Color *ca = css_color_field(p, ma)) {
		return *ca == *css_color_field(p, mb);
	}
	if (const Length *la = css_length_field(p, ma)) {
		return *la == *css_length_field(p, mb);
	}
	if (const float *fa = css_float_field(p, ma)) {
		return *fa == *css_float_field(p, mb);
	}
	// The lists and the property-like fields that animate in place (transform, filter, shadows, radii) have a typed comparison: equal
	// there means the same text, so it settles the common answer, "unchanged". A difference still goes to the text, which is what said
	// "equal" for two values that print the same.
	if (!animation_legacy && css_property_animates_in_place(p) && css_diff_animated_property(p, a, b) == 0) {
		return true;
	}
	if (p_stats) {
		p_stats->change_text_compares++;
	}
	return css_styles_equal_property(p, a, b);
}

// ---- Custom properties ----

bool custom_values_equal(const CssTokenList *p_a, const CssTokenList *p_b) {
	if (!p_a || !p_b) {
		return !p_a && !p_b;
	}
	return css_serialize_tokens(*p_a) == css_serialize_tokens(*p_b);
}

static bool custom_tokens_identical(const CssTokenList &p_a, const CssTokenList &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (int i = 0; i < p_a.size(); i++) {
		if (p_a[i].type != p_b[i].type || p_a[i].number != p_b[i].number || p_a[i].value != p_b[i].value) {
			return false;
		}
	}
	return true;
}

// Whether what the animations give is what the element was styled with. A tick moves a value by tokens (it is made by mixing), so these are
// compared as tokens, not written out as text (task 686, VAL-4): values that read the same but are made of other tokens count as moved, which
// only costs the style pass it would have cost.
bool custom_maps_equal(const HashMap<StringName, CssTokenList> &p_a, const HashMap<StringName, CssTokenList> &p_b, StyleEngine::AnimationTickStats *p_stats) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (const KeyValue<StringName, CssTokenList> &kv : p_a) {
		const CssTokenList *other = p_b.getptr(kv.key);
		if (!other) {
			return false;
		}
		if (animation_legacy) {
			if (p_stats) {
				p_stats->custom_serialisations += 2;
			}
			if (!custom_values_equal(&kv.value, other)) {
				return false;
			}
		} else if (!custom_tokens_identical(kv.value, *other)) {
			return false;
		}
	}
	return true;
}

// var() inside a keyframe's custom property value reads the element's cascaded values.
struct MapLookup : VarLookup {
	const CustomPropertyMap *map = nullptr;
	const CssTokenList *lookup(const StringName &p_name) override {
		return map ? map->get(p_name) : nullptr;
	}
};

} // namespace

// The value of a custom property between two (computed) values: typed for a registered syntax, discrete (switching at 50%) for
// the rest. False when there is no value, which a keyframe's missing underlying value can cause.
// Shader uniforms in CSS (task 291): a `--shader-*` custom property that no @property registers still animates, as if registered with
// the first of these syntaxes both of its values match, so `transition: --shader-progress 1s` and keyframes of a uniform need no
// @property rule (a registered one wins). Anything else flips halfway, as an unregistered custom property does.
static const CssSyntax *implicit_shader_syntax(const StringName &p_name, const CssTokenList &p_from, const CssTokenList &p_to) {
	if (!String(p_name).begins_with("--shader-")) {
		return nullptr;
	}
	struct Syntaxes {
		CssSyntax list[4];
	};
	static const Syntaxes parsed = [] {
		Syntaxes s;
		css_parse_syntax("<number>+", s.list[0]);
		css_parse_syntax("<length>+", s.list[1]);
		css_parse_syntax("<percentage>+", s.list[2]);
		css_parse_syntax("<color>", s.list[3]);
		return s;
	}();
	ComputedStyle &scratch = style_scratch().shader_syntax_scratch; // only the context's style: nothing is written to it
	StyleContext ctx;
	ctx.style = &scratch;
	ctx.font_basis = &scratch;
	for (const CssSyntax &syntax : parsed.list) {
		CssTokenList a, b;
		if (css_syntax_compute(syntax, p_from, ctx, a) && css_syntax_compute(syntax, p_to, ctx, b)) {
			return &syntax;
		}
	}
	return nullptr;
}

bool StyleEngine::Impl::anim_interpolate_custom(const StringName &p_name, const CssTokenList *p_from, const CssTokenList *p_to, double p_t, const Color &p_current, CssTokenList &r_out, CustomLerpCache *p_cache) {
	if (!p_from || !p_to) {
		const CssTokenList *only = p_t < 0.5 ? p_from : p_to;
		if (!only) {
			return false;
		}
		r_out = *only;
		return true;
	}
	const RegisteredProperty *rp = registered.getptr(p_name);
	if (p_cache && !animation_legacy) {
		// How the pair mixes is worked out once (task 686, VAL-4): a tick mixes the numbers.
		if (!p_cache->ready || p_cache->epoch != registered_epoch) {
			p_cache->lerp.unref();
			p_cache->epoch = registered_epoch;
			p_cache->ready = true;
			if (rp && !rp->syntax.universal) {
				anim_stats.custom_lerp_builds++;
				p_cache->lerp.instantiate();
				p_cache->lerp->set(rp->syntax, *p_from, *p_to);
			} else if (const CssSyntax *implicit = rp ? nullptr : implicit_shader_syntax(p_name, *p_from, *p_to)) {
				anim_stats.custom_lerp_builds++;
				ComputedStyle &scratch = style_scratch().shader_syntax_scratch;
				StyleContext ctx;
				ctx.style = &scratch;
				ctx.font_basis = &scratch;
				CssTokenList a, b;
				css_syntax_compute(*implicit, *p_from, ctx, a);
				css_syntax_compute(*implicit, *p_to, ctx, b);
				p_cache->lerp.instantiate();
				p_cache->lerp->set(*implicit, a, b);
			}
		}
		if (p_cache->lerp.is_valid()) {
			anim_stats.custom_lerp_ticks++;
			p_cache->lerp->at(p_t, p_current, r_out);
		} else {
			r_out = p_t < 0.5 ? *p_from : *p_to;
		}
		return true;
	}
	if (rp && !rp->syntax.universal) {
		anim_stats.custom_lerp_builds++;
		css_syntax_interpolate(rp->syntax, *p_from, *p_to, p_t, p_current, r_out);
	} else if (const CssSyntax *implicit = rp ? nullptr : implicit_shader_syntax(p_name, *p_from, *p_to)) {
		anim_stats.custom_lerp_builds++;
		ComputedStyle &scratch = style_scratch().shader_syntax_scratch;
		StyleContext ctx;
		ctx.style = &scratch;
		ctx.font_basis = &scratch;
		CssTokenList a, b;
		css_syntax_compute(*implicit, *p_from, ctx, a);
		css_syntax_compute(*implicit, *p_to, ctx, b);
		css_syntax_interpolate(*implicit, a, b, p_t, p_current, r_out);
	} else {
		r_out = p_t < 0.5 ? *p_from : *p_to;
	}
	return true;
}

// Samples the keyframes of p_ra at p_progress (the progress of the iteration after its direction; for a script animation also after the
// effect's own easing) into r_out. p_script is a Web Animations effect: a keyframe carries its composite operation (p_composite is the
// effect's), an implicit end keyframe is the value underneath (r_out as the earlier effects left it), and a progress outside 0..1
// extrapolates the first or last interval.
void StyleEngine::Impl::anim_sample_keyframes(RunningAnimation &p_ra, ElementAnim &p_ea, ComputedStyle &r_out, double p_progress, bool p_script, int p_composite, bool p_in_place) {
	const AnimationDef &def = p_ra.def;
	const double progress = p_progress;
	if (animation_legacy) {
		p_ra.forget_tracks(); // (built again for every tick, as it was)
	}
	if (!p_ra.tracks_valid) {
		// Per animated longhand, the keyframes that declare it (they are sorted by offset) and, when the first starts after 0 or the last
		// ends before 1, an implicit end that stands for the underlying value. Built again only when the keyframes are.
		anim_stats.segment_builds += p_ra.props.size();
		p_ra.tracks.clear();
		for (uint16_t prop : p_ra.props) {
			RunningAnimation::PropertyTrack track;
			track.prop = prop;
			for (int ki = 0; ki < p_ra.keyframes.size(); ki++) {
				const KeyframeStyle &k = p_ra.keyframes[ki];
				bool has = false;
				for (uint16_t kp : k.props) {
					if (kp == prop) {
						has = true;
						break;
					}
				}
				if (has) {
					track.segments.push_back({ k.offset, ki });
				}
			}
			if (track.segments.is_empty()) {
				continue;
			}
			if (track.segments[0].offset > 0.0) {
				track.segments.insert(0, { 0.0, -1 });
			}
			if (track.segments[track.segments.size() - 1].offset < 1.0) {
				track.segments.push_back({ 1.0, -1 });
			}
			p_ra.tracks.push_back(track);
		}
		// The segments of each animated custom property, and the place for how each interval mixes (task 686, VAL-4).
		anim_stats.segment_builds += p_ra.custom_props.size();
		for (const StringName &cname : p_ra.custom_props) {
			RunningAnimation::CustomTrack ctrack;
			ctrack.name = cname;
			for (int ki = 0; ki < p_ra.keyframes.size(); ki++) {
				if (p_ra.keyframes[ki].customs.has(cname)) {
					ctrack.segments.push_back({ p_ra.keyframes[ki].offset, ki });
				}
			}
			if (ctrack.segments.is_empty()) {
				continue;
			}
			if (ctrack.segments[0].offset > 0.0) {
				ctrack.segments.insert(0, { 0.0, -1 });
			}
			if (ctrack.segments[ctrack.segments.size() - 1].offset < 1.0) {
				ctrack.segments.push_back({ 1.0, -1 });
			}
			ctrack.lerps.resize(ctrack.segments.size() - 1);
			p_ra.custom_tracks.push_back(ctrack);
		}
		p_ra.tracks_valid = true;
	}
	ComputedStyle *under = nullptr;
	ComputedStyle *tmp_from = nullptr;
	ComputedStyle *tmp_to = nullptr;
	for (const RunningAnimation::PropertyTrack &track : p_ra.tracks) {
		const uint16_t prop = track.prop;
		const LocalVector<RunningAnimation::TrackSegment> &segs = track.segments;
		const ComputedStyle *implicit = &p_ea.base;
		if (p_script) {
			if (p_in_place) {
				// Only this longhand is read from the underlying value, so a style that holds it is enough: no copy of the whole style.
				StyleScratch &sc = style_scratch();
				css_copy_property((CssProp)prop, r_out, sc.script_under);
				under = &sc.script_under;
			} else if (!under) {
				under = memnew(ComputedStyle(r_out));
			}
			implicit = under;
		}
		int seg = 0;
		for (uint32_t i = 0; i + 1 < segs.size(); i++) {
			if (progress >= segs[i].offset) {
				seg = i;
			}
		}
		const RunningAnimation::TrackSegment &s0 = segs[seg];
		const RunningAnimation::TrackSegment &s1 = segs[seg + 1];
		const KeyframeStyle *k0 = s0.keyframe >= 0 ? &p_ra.keyframes[s0.keyframe] : nullptr;
		const KeyframeStyle *k1 = s1.keyframe >= 0 ? &p_ra.keyframes[s1.keyframe] : nullptr;
		const EasingFunction *easing = k0 && k0->has_easing ? &k0->easing : &def.easing;
		const int composite0 = k0 ? (k0->composite >= 0 ? k0->composite : p_composite) : 0;
		const int composite1 = k1 ? (k1->composite >= 0 ? k1->composite : p_composite) : 0;
		double span = s1.offset - s0.offset;
		double seg_t = span > 0.0 ? (progress - s0.offset) / span : 1.0;
		if (!p_script || (seg_t >= 0.0 && seg_t <= 1.0)) {
			seg_t = CLAMP(seg_t, 0.0, 1.0);
		}
		double eased = css_easing_eval(*easing, (float)seg_t);
		const ComputedStyle *from = k0 ? &k0->style : implicit;
		const ComputedStyle *to = k1 ? &k1->style : implicit;
		if (p_script && composite0 > 0 && from != under) {
			if (p_in_place) {
				StyleScratch &sc = style_scratch();
				css_copy_property((CssProp)prop, *under, sc.script_from);
				css_composite_property((CssProp)prop, *under, *from, composite0 == 2, sc.script_from);
				from = &sc.script_from;
			} else {
				if (!tmp_from) {
					tmp_from = memnew(ComputedStyle(*under));
				}
				*tmp_from = *under;
				css_composite_property((CssProp)prop, *under, *from, composite0 == 2, *tmp_from);
				from = tmp_from;
			}
		}
		if (p_script && composite1 > 0 && to != under) {
			if (p_in_place) {
				StyleScratch &sc = style_scratch();
				css_copy_property((CssProp)prop, *under, sc.script_to);
				css_composite_property((CssProp)prop, *under, *to, composite1 == 2, sc.script_to);
				to = &sc.script_to;
			} else {
				if (!tmp_to) {
					tmp_to = memnew(ComputedStyle(*under));
				}
				*tmp_to = *under;
				css_composite_property((CssProp)prop, *under, *to, composite1 == 2, *tmp_to);
				to = tmp_to;
			}
		}
		css_interpolate_property((CssProp)prop, *from, *to, eased, r_out);
	}
	if (under && !p_in_place) {
		memdelete(under);
	}
	if (tmp_from) {
		memdelete(tmp_from);
	}
	if (tmp_to) {
		memdelete(tmp_to);
	}
	for (RunningAnimation::CustomTrack &ctrack : p_ra.custom_tracks) {
		const StringName &cname = ctrack.name;
		const CssTokenList *under_value = p_ea.base_custom.getptr(cname); // (what a segment without a keyframe is: it may not exist)
		const LocalVector<RunningAnimation::TrackSegment> &segs = ctrack.segments;
		int cseg = 0;
		for (uint32_t i = 0; i + 1 < segs.size(); i++) {
			if (progress >= segs[i].offset) {
				cseg = i;
			}
		}
		const int32_t k0 = segs[cseg].keyframe;
		const int32_t k1 = segs[cseg + 1].keyframe;
		const CssTokenList *v0 = k0 >= 0 ? p_ra.keyframes[k0].customs.getptr(cname) : under_value;
		const CssTokenList *v1 = k1 >= 0 ? p_ra.keyframes[k1].customs.getptr(cname) : under_value;
		const EasingFunction *easing = k0 >= 0 && p_ra.keyframes[k0].has_easing ? &p_ra.keyframes[k0].easing : &def.easing;
		const double cspan = segs[cseg + 1].offset - segs[cseg].offset;
		const double cseg_t = cspan > 0.0 ? CLAMP((progress - segs[cseg].offset) / cspan, 0.0, 1.0) : 1.0;
		const double ceased = css_easing_eval(*easing, (float)cseg_t);
		CssTokenList value;
		if (anim_interpolate_custom(cname, v0, v1, ceased, p_ea.base.color, value, k0 >= 0 && k1 >= 0 ? &ctrack.lerps[cseg] : nullptr)) {
			p_ea.custom_values[cname] = value;
		}
	}
}

bool StyleEngine::Impl::anim_collect_props(const ElementAnim &p_anim, LocalVector<uint16_t> &r_props) const {
	bool simple = !animation_legacy || p_anim.scripts.is_empty(); // (before task 686 a script animation was always the whole style's)
	auto add = [&](uint16_t p_prop) {
		if (p_prop >= CSS_PROP_LONGHAND_COUNT || !css_property_animates_in_place((CssProp)p_prop)) {
			simple = false;
			return;
		}
		if (!r_props.has(p_prop)) {
			r_props.push_back(p_prop);
		}
	};
	for (const RunningAnimation &ra : p_anim.animations) {
		if (ra.cancelled) {
			continue;
		}
		if (!ra.custom_props.is_empty() && animation_legacy) {
			simple = false; // (a custom property now ticks in place as well, task 686)
		}
		for (uint16_t prop : ra.props) {
			add(prop);
		}
	}
	// A script animation writes the longhands of its keyframes the same way (it is applied on top of the CSS ones). One that has
	// no keyframe styles yet writes nothing: they come with the style change that follows its creation.
	for (const ScriptAnimation &sa : p_anim.scripts) {
		if (sa.removed) {
			continue;
		}
		if (!sa.ra.custom_props.is_empty()) {
			simple = false;
		}
		for (uint16_t prop : sa.ra.props) {
			add(prop);
		}
	}
	for (const RunningTransition &rt : p_anim.transitions) {
		if (rt.finished) {
			continue;
		}
		if (rt.prop == CSS_PROP_CUSTOM && !animation_legacy) {
			continue; // a custom property is not a longhand: the tick sees what it gave in custom_values
		}
		add((uint16_t)rt.prop);
	}
	return simple;
}

void StyleEngine::Impl::anim_apply_overlay(NodeId p_node, ElementAnim &ea, ComputedStyle &out, bool p_in_place) {
	if (!p_in_place) {
		out = ea.base;
		anim_stats.style_copies++;
	}
	ea.applied_props.clear();
	ea.applied_in_place = anim_collect_props(ea, ea.applied_props);
	ea.custom_values.clear();
	// Keyframe animations, in animation-name order (later ones win).
	for (RunningAnimation &ra : ea.animations) {
		if (ra.cancelled) {
			continue;
		}
		const AnimationDef &def = ra.def;
		double duration = def.duration;
		double active = 0.0;
		double total = 0.0;
		if (def.timeline.kind != TimelineRef::AUTO) {
			// Scroll-driven: the position on the timeline's range replaces time. animation-duration: auto (0 here) is the whole range.
			double frac = 0.0;
			if (def.timeline.kind == TimelineRef::NONE || !timeline_provider || !timeline_provider->timeline_progress(p_node, def, frac)) {
				continue; // an inactive timeline: the animation does not apply
			}
			duration = duration > 0.0 ? duration : 1.0;
			total = duration * (Math::is_inf(def.iteration_count) ? 1.0 : (double)def.iteration_count);
			active = frac < 0.0 ? -1.0 : (frac >= 1.0 ? total + 1.0 : frac * total);
		} else {
			const double elapsed = ra.clock.elapsed(now);
			active = elapsed - def.delay;
			total = duration * (Math::is_inf(def.iteration_count) ? INFINITY : (double)def.iteration_count);
		}
		bool apply = false;
		double progress = 0.0;
		bool after = false;
		if (active < 0.0) {
			if (def.fill_mode == 2 || def.fill_mode == 3) {
				apply = true;
				progress = 0.0;
			}
		} else if (duration > 0.0 && (active < total || Math::is_inf(total))) {
			double iter_pos = active / duration;
			double iteration = Math::floor(iter_pos);
			progress = iter_pos - iteration;
			apply = true;
			bool reverse = false;
			switch (def.direction) {
				case 1:
					reverse = true;
					break;
				case 2:
					reverse = ((int64_t)iteration % 2) == 1;
					break;
				case 3:
					reverse = ((int64_t)iteration % 2) == 0;
					break;
				default:
					break;
			}
			if (reverse) {
				progress = 1.0 - progress;
			}
		} else {
			after = true;
			if (def.fill_mode == 1 || def.fill_mode == 3) {
				apply = true;
				double iterations = def.iteration_count;
				double frac = iterations - Math::floor(iterations);
				double last_iter = frac == 0.0 ? iterations - 1 : Math::floor(iterations);
				progress = frac == 0.0 ? 1.0 : frac;
				if (iterations == 0.0) {
					progress = 0.0;
					last_iter = 0;
				}
				bool reverse = false;
				switch (def.direction) {
					case 1:
						reverse = true;
						break;
					case 2:
						reverse = ((int64_t)last_iter % 2) == 1;
						break;
					case 3:
						reverse = ((int64_t)last_iter % 2) == 0;
						break;
					default:
						break;
				}
				if (reverse) {
					progress = 1.0 - progress;
				}
			}
		}
		if (after && !ra.ended) {
			ra.ended = true;
			StyleEvent ev;
			ev.node = p_node;
			ev.type = SNAME("animationend");
			ev.name = ra.name;
			ev.elapsed_time = total;
			events.push_back(ev);
		} else if (!after && ra.ended) {
			ra.ended = false; // script moved it back
		}
		{
			// Animation.finished: the play state became finished (running out the end of its effect, or back to the start when it plays backwards).
			const bool finished = ra.clock.rate < 0.0 ? (def.timeline.kind == TimelineRef::AUTO && ra.clock.elapsed(now) <= 0.0) : after;
			if (finished && !ra.finish_sent) {
				ra.finish_sent = true;
				StyleEvent ev;
				ev.node = p_node;
				ev.type = SNAME("finish");
				ev.uid = ra.uid;
				anim_events.push_back(ev);
			} else if (!finished) {
				ra.finish_sent = false;
			}
		}
		if (!apply) {
			continue;
		}
		anim_sample_keyframes(ra, ea, out, progress, false, 0);
	}
	script_apply(p_node, ea, out, p_in_place);
	// Transitions override animations.
	for (RunningTransition &rt : ea.transitions) {
		if (rt.finished) {
			continue;
		}
		double elapsed = rt.clock.elapsed(now);
		const bool custom = rt.prop == CSS_PROP_CUSTOM;
		if (elapsed < rt.delay) {
			if (custom) {
				if (rt.custom_has_from) {
					ea.custom_values[rt.custom] = rt.custom_from;
				}
			} else {
				css_copy_property(rt.prop, *rt.from, out);
			}
			continue;
		}
		double active = elapsed - rt.delay;
		if (rt.duration <= 0.0f || active >= rt.duration) {
			rt.finished = true;
			if (!custom) {
				css_copy_property(rt.prop, *rt.to, out);
			}
			{
				StyleEvent fe;
				fe.node = p_node;
				fe.type = SNAME("finish");
				fe.uid = rt.uid;
				fe.elapsed_time = rt.delay + rt.duration; // where the handle's current time stays
				anim_events.push_back(fe);
			}
			StyleEvent ev;
			ev.node = p_node;
			ev.type = SNAME("transitionend");
			ev.name = custom ? rt.custom : StringName(css_property_table[rt.prop].name);
			ev.elapsed_time = rt.duration;
			events.push_back(ev);
			continue;
		}
		double eased = css_easing_eval(rt.easing, (float)(active / rt.duration));
		if (custom) {
			CssTokenList value;
			if (anim_interpolate_custom(rt.custom, rt.custom_has_from ? &rt.custom_from : nullptr, rt.custom_has_to ? &rt.custom_to : nullptr, eased, ea.base.color, value, &rt.lerp)) {
				ea.custom_values[rt.custom] = value;
			}
		} else {
			css_interpolate_property(rt.prop, *rt.from, *rt.to, eased, out);
		}
	}
	for (int i = ea.transitions.size() - 1; i >= 0; i--) {
		if (ea.transitions[i].finished) {
			ea.transitions.remove_at(i);
		}
	}
}

// Whether declarations read nothing of the element they are computed for (task 686, VAL-6): numbers, lengths in px, angles and times,
// percentages, hex colours, and the few keywords and functions below. Anything else (em, rem, vw, calc(), var(), currentcolor, inherit,
// a custom property, a system colour) is read in the context of the element, so the keyframes made from it are made again when the
// element's style changes.
bool keyframe_declarations_context_free(const Vector<CssDeclaration> &p_decls) {
	static const char *const keywords[] = { "none", "auto", "normal", "hidden", "visible", "transparent", "initial", "ease", "ease-in", "ease-out", "ease-in-out", "linear", "step-start", "step-end", "black", "white", "red", "green", "blue", "yellow", "orange", "purple", "gray", "grey", "cyan", "magenta", "pink", "brown", "start", "end", "jump-start", "jump-end", "jump-none", "jump-both", "inset", nullptr };
	static const char *const functions[] = { "translate", "translatex", "translatey", "translatez", "translate3d", "scale", "scalex", "scaley", "scalez", "scale3d", "rotate", "rotatex", "rotatey", "rotatez", "rotate3d", "skew", "skewx", "skewy", "matrix", "matrix3d", "rgb", "rgba", "hsl", "hsla", "cubic-bezier", "steps", "blur", "brightness", "contrast", "grayscale", "hue-rotate", "invert", "opacity", "saturate", "sepia", nullptr };
	static const char *const units[] = { "px", "deg", "rad", "grad", "turn", "s", "ms", nullptr };
	auto listed = [](const char *const *p_list, const String &p_text) {
		for (int i = 0; p_list[i]; i++) {
			if (p_text == p_list[i]) {
				return true;
			}
		}
		return false;
	};
	for (const CssDeclaration &d : p_decls) {
		for (const CssToken &t : d.value) {
			switch (t.type) {
				case CSS_TOKEN_NUMBER:
				case CSS_TOKEN_PERCENTAGE:
				case CSS_TOKEN_WHITESPACE:
				case CSS_TOKEN_COMMA:
				case CSS_TOKEN_CLOSE_PAREN:
				case CSS_TOKEN_HASH:
					break;
				case CSS_TOKEN_DIMENSION:
					if (!listed(units, t.value.to_lower())) {
						return false;
					}
					break;
				case CSS_TOKEN_FUNCTION:
					if (!listed(functions, t.value.to_lower())) {
						return false;
					}
					break;
				case CSS_TOKEN_IDENT:
					if (!listed(keywords, t.value.to_lower())) {
						return false;
					}
					break;
				case CSS_TOKEN_DELIM:
					if (t.value != "/") {
						return false;
					}
					break;
				default:
					return false;
			}
		}
	}
	return true;
}

// Computes the style of one keyframe from its declarations (the cascade result p_base with the declarations on top), and adds the
// longhands and custom properties it animates to p_ra.
void StyleEngine::Impl::anim_build_keyframe(const Dom &p_dom, NodeId p_node, const ComputedStyle &p_base, const ComputedStyle *p_parent, const Vector<CssDeclaration> &p_decls, RunningAnimation &r_ra, KeyframeStyle &r_ks) {
	anim_stats.keyframe_builds++;
	const String *base = &base_path;
	LocalVector<uint16_t> props;
	for (const CssDeclaration &d : p_decls) {
		CssProp dp = css_property_from_name(d.name);
		if (dp == CSS_PROP_INVALID) {
			continue;
		}
		if (css_is_shorthand(dp)) {
			const CssPropertyInfo &info = css_property_table[dp];
			for (int i = 0; i < info.longhand_count; i++) {
				props.push_back(css_shorthand_longhands[info.longhand_start + i]);
			}
		} else {
			props.push_back(dp);
		}
	}
	KeyframeStyle &ks = r_ks;
	ComputedStyle &ns = const_cast<ComputedStyle &>(p_base);
	ks.style = ns;
	apply_plain_declarations(p_decls, base, ks.style, p_parent, &p_dom, p_node);
	for (const CssDeclaration &d : p_decls) {
		if (d.name == SNAME("animation-timing-function") && !d.value.is_empty()) {
			StyleContext ctx = make_context(ks.style, p_parent, &p_dom, p_node);
			TokenReader r(d.value);
			if (css_parse_easing(r, ctx, ks.easing)) {
				ks.has_easing = true;
			}
		}
	}
	for (uint16_t pr : props) {
		if (pr >= CSS_PROP_LONGHAND_COUNT) {
			continue;
		}
		if (css_property_table[pr].anim == CSS_ANIM_NONE) {
			continue;
		}
		ks.props.push_back(pr);
		bool known = false;
		for (uint16_t e : r_ra.props) {
			known = known || e == pr;
		}
		if (!known) {
			r_ra.props.push_back(pr);
		}
	}
	for (const CssDeclaration &d : p_decls) {
		if (!String(d.name).begins_with("--")) {
			continue;
		}
		CssTokenList value = d.value;
		if (css_has_var(value)) {
			MapLookup lk;
			lk.env_vars = &env.env_vars;
			lk.map = ns.custom_properties.ptr();
			CssTokenList substituted;
			if (!css_substitute_var(value.ptr(), value.size(), lk, substituted)) {
				continue;
			}
			value = substituted;
		}
		const RegisteredProperty *rp = registered.getptr(d.name);
		if (rp && !rp->syntax.universal) {
			StyleContext cctx = make_context(ks.style, p_parent, &p_dom, p_node);
			CssTokenList computed;
			if (!css_syntax_compute(rp->syntax, value, cctx, computed)) {
				continue;
			}
			value = computed;
		}
		ks.customs[d.name] = value;
		if (!r_ra.custom_props.has(d.name)) {
			r_ra.custom_props.push_back(d.name);
		}
	}
}

// A running transition that is replaced or removed before it ran out: its Animation handle is cancelled (Chrome: oncancel, playState idle).
void StyleEngine::Impl::anim_drop_transition(ElementAnim &r_ea, int p_index, NodeId p_node) {
	StyleEvent ev;
	ev.node = p_node;
	ev.type = SNAME("cancel");
	ev.uid = r_ea.transitions[p_index].uid;
	anim_events.push_back(ev);
	r_ea.transitions.remove_at(p_index);
}

void StyleEngine::Impl::cancel_css_animations(NodeId p_node, ElementAnim &r_ea, bool p_erase_if_empty, LocalVector<NodeId> *r_deferred_erase) {
	while (!r_ea.transitions.is_empty()) {
		const int idx = r_ea.transitions.size() - 1;
		if (!r_ea.transitions[idx].finished) {
			anim_drop_transition(r_ea, idx, p_node);
		} else {
			r_ea.transitions.remove_at(idx);
		}
	}
	for (const RunningAnimation &ra : r_ea.animations) {
		if (!ra.cancelled) {
			StyleEvent ev;
			ev.node = p_node;
			ev.type = SNAME("cancel");
			ev.uid = ra.uid;
			anim_events.push_back(ev);
		}
	}
	r_ea.animations.clear();
	r_ea.base_custom.clear();
	r_ea.custom_values.clear();
	r_ea.custom_applied.clear();
	r_ea.custom_restyle = false;
	if (p_erase_if_empty && r_ea.scripts.is_empty()) {
		if (r_deferred_erase) {
			r_deferred_erase->push_back(p_node);
		} else {
			anims.erase(p_node);
		}
	}
}

// The transition entry of every longhand, the way match_transition() finds it (the last entry that names it wins), in one pass over the
// entries. A longhand with none stays null.
static void fill_transition_defs(const ComputedStyle &p_style, const TransitionDef *(&r_defs)[CSS_PROP_LONGHAND_COUNT]) {
	static const StringName all_name("all");
	for (const TransitionDef &d : p_style.transitions) {
		if (d.property == all_name) {
			for (int pi = 0; pi < CSS_PROP_LONGHAND_COUNT; pi++) {
				r_defs[pi] = &d;
			}
			continue;
		}
		const CssProp dp = css_property_from_name(d.property);
		if (dp == CSS_PROP_INVALID) {
			continue;
		}
		if (css_is_shorthand(dp)) {
			const CssPropertyInfo &info = css_property_table[dp];
			for (int i = 0; i < info.longhand_count; i++) {
				r_defs[css_shorthand_longhands[info.longhand_start + i]] = &d;
			}
		} else if (dp < CSS_PROP_LONGHAND_COUNT) {
			r_defs[dp] = &d;
		}
	}
}

bool StyleEngine::Impl::anim_change_may_start(const ComputedStyle *p_old, const ComputedStyle &p_new) {
	for (const AnimationDef &def : p_new.animations) {
		if (def.name != StringName() && keyframes.has(def.name)) {
			return true;
		}
	}
	if (p_new.transitions.is_empty() || !p_old || suppress_transitions) {
		return false;
	}
	// Transitions of custom properties: the ones named, or `all` with registered properties to take it up.
	static const StringName all_name("all");
	bool all = false;
	for (const TransitionDef &d : p_new.transitions) {
		if (d.property == all_name) {
			all = true;
		} else if (String(d.property).begins_with("--")) {
			return true;
		}
	}
	if (all && !registered.is_empty()) {
		return true;
	}
	if (css_diff_styles(*p_old, p_new) == 0) {
		return false; // nothing changed that a style shows
	}
	const TransitionDef *defs[CSS_PROP_LONGHAND_COUNT] = {};
	fill_transition_defs(p_new, defs);
	for (int pi = 0; pi < CSS_PROP_LONGHAND_COUNT; pi++) {
		const TransitionDef *def = defs[pi];
		if (!def || MAX(def->duration, 0.0f) + def->delay <= 0.0f || !css_property_is_animatable((CssProp)pi, def->allow_discrete)) {
			continue;
		}
		if (!property_values_equal((CssProp)pi, *p_old, p_new, &anim_stats)) {
			return true;
		}
	}
	return false;
}

void StyleEngine::Impl::anim_style_changed(Dom &p_dom, NodeId p_node, const ComputedStyle *p_parent, const ComputedStyle *p_old_displayed, ComputedStyle &ns, bool p_had_old) {
	ElementAnim *ea = anims.getptr(p_node);
	bool existed = ea != nullptr && ea->has_base; // an entry script made before the first style has no base to compare with
	if (!ea && ns.transitions.is_empty() && ns.animations.is_empty()) {
		return;
	}
	// An element with no entry (and none made by script, which always has one) whose change starts nothing: no entry is made to be
	// taken away again, no style copied to compare with.
	if (!ea && !animation_legacy && !anim_change_may_start(p_had_old ? p_old_displayed : nullptr, ns)) {
		return;
	}
	// (An element with a script animation always has an entry: HtmlElement.animate() makes it.)
	ComputedStyle old_base;
	anim_stats.change_style_copies++;
	bool have_old = false;
	if (existed) {
		old_base = ea->base;
		anim_stats.change_style_copies++;
		have_old = true;
	} else if (p_had_old && p_old_displayed) {
		old_base = *p_old_displayed;
		anim_stats.change_style_copies++;
		have_old = true;
	}
	if (suppress_transitions) {
		have_old = false;
	}
	if (!ea) {
		if (max_animations > 0 && anims.size() >= (uint32_t)max_animations) {
			if (!warned_animations) {
				warned_animations = true;
				WARN_PRINT(vformat("HtmlView: more than %d elements animate at once (html_ui/limits/max_animations); the rest jump to their end state.", max_animations));
			}
			return;
		}
		ea = &anims[p_node];
		anim_stats.change_entries_made++;
		anim_stats.change_style_copies++; // (the entry's own base, constructed)
	}
	ea->base = ns;
	anim_stats.change_style_copies++;
	ea->has_base = true;
	ea->settled = false;

	// Transitions: compare before-change and after-change styles. Nothing can start when nothing changed.
	const bool unchanged = have_old && ea->transitions.is_empty() && css_diff_styles(old_base, ns) == 0;
	// A restyle that only follows the animated custom properties is what the animations already show, not a change to transition.
	const bool animation_driven = existed && ea->custom_restyle;
	ea->custom_restyle = false;
	if (have_old && !unchanged && !animation_driven) {
		// The transition entry of every longhand, the way match_transition() finds it, in one pass over the entries.
		const TransitionDef *defs[CSS_PROP_LONGHAND_COUNT] = {};
		fill_transition_defs(ns, defs);
		TransitionStyle shared_from, shared_to; // made for the first transition this change starts, held by all of them
		for (int pi = 0; pi < CSS_PROP_LONGHAND_COUNT; pi++) {
			CssProp p = (CssProp)pi;
			int running = -1;
			for (int i = 0; i < ea->transitions.size(); i++) {
				if (ea->transitions[i].prop == p && !ea->transitions[i].finished) {
					running = i;
				}
			}
			const TransitionDef *def = defs[p];
			if (running < 0 && (!def || (!animation_legacy && !css_property_is_animatable(p, def->allow_discrete)) || property_values_equal(p, old_base, ns, &anim_stats))) {
				continue; // Not transitioning, cannot, or not changing (the table test first: it is a lookup, the other is a comparison).
			}
			if (!def) {
				if (running >= 0) {
					anim_drop_transition(*ea, running, p_node);
				}
				continue;
			}
			if (!css_property_is_animatable(p, def->allow_discrete)) {
				continue;
			}
			if (running >= 0) {
				if (property_values_equal(p, *ea->transitions[running].to, ns, &anim_stats)) {
					continue; // Still heading for the same value.
				}
			} else if (property_values_equal(p, old_base, ns, &anim_stats)) {
				continue;
			}
			float combined = MAX(def->duration, 0.0f) + def->delay;
			if (combined <= 0.0f) {
				if (running >= 0) {
					anim_drop_transition(*ea, running, p_node);
				}
				continue;
			}
			RunningTransition nt;
			nt.prop = p;
			if (!shared_to.is_valid()) {
				shared_from = TransitionStyle(p_old_displayed ? *p_old_displayed : old_base);
				shared_to = TransitionStyle(ns);
			}
			nt.from = shared_from;
			nt.to = shared_to;
			nt.clock.anchor = now;
			nt.uid = next_uid++;
			nt.duration = MAX(def->duration, 0.0f);
			nt.delay = def->delay;
			nt.easing = def->easing;
			if (running >= 0) {
				const RunningTransition &rt = ea->transitions[running];
				if (property_values_equal(p, *rt.from, ns, &anim_stats) && rt.duration > 0.0f) {
					// Reversing: shorten by how far the old transition got (CSS Transitions 1 section 3).
					double active = MAX(0.0, rt.clock.elapsed(now) - rt.delay);
					double progress = CLAMP(active / rt.duration, 0.0, 1.0);
					double eased = css_easing_eval(rt.easing, (float)progress);
					float factor = (float)CLAMP(eased * rt.reversing_factor + (1.0 - rt.reversing_factor), 0.0, 1.0);
					nt.duration = nt.duration * factor;
					nt.delay = nt.delay < 0.0f ? nt.delay * factor : nt.delay;
					nt.reversing_factor = factor;
				}
				anim_drop_transition(*ea, running, p_node);
			}
			ea->transitions.push_back(nt);
		}
	}

	// Transitions of custom properties.
	if (have_old && !animation_driven) {
		anim_custom_transitions(*ea, existed, ns, p_old_displayed);
	}

	// CSS Animations 1 / Transitions 1-2: display: none terminates running CSS animations and cancels CSS transitions
	// unless an active allow-discrete transition on display keeps the element rendered while leaving.
	bool display_hidden = false;
	if (skip_hidden_subtrees && ns.display == DISPLAY_NONE) {
		bool display_staying_visible = false;
		for (const RunningTransition &rt : ea->transitions) {
			if (!rt.finished && rt.prop == CSS_PROP_DISPLAY && rt.from->display != DISPLAY_NONE) {
				display_staying_visible = true;
				break;
			}
		}
		display_hidden = !display_staying_visible;
	}
	if (display_hidden) {
		cancel_css_animations(p_node, *ea, false);
		script_rebuild_keyframes(p_dom, p_node, ns, p_parent, *ea);
		if (ea->scripts.is_empty()) {
			anims.erase(p_node);
			return;
		}
	} else {
		// Keyframe animations.
		Vector<RunningAnimation> next;
		for (const AnimationDef &def : ns.animations) {
			if (def.name == StringName()) {
				continue;
			}
			const CssRule *rule = nullptr;
			const CssRule *const *rp = keyframes.getptr(def.name);
			if (rp) {
				rule = *rp;
			}
			if (!rule) {
				continue;
			}
			RunningAnimation ra;
			bool found = false;
			for (const RunningAnimation &old : ea->animations) {
				if (old.name == def.name) {
					ra = old;
					found = true;
					break;
				}
			}
			if (!found) {
				ra.name = def.name;
				ra.clock.anchor = now;
				ra.uid = next_uid++;
				ra.css_paused = false;
			}
			if (def.paused != ra.css_paused) {
				// Only a change of animation-play-state moves it: script that paused or resumed the animation is not undone by a restyle.
				ra.css_paused = def.paused;
				if (def.paused) {
					ra.clock.pause(now);
				} else {
					ra.clock.resume(now);
				}
			}
			ra.def = def;
			if (found && !animation_legacy && ra.context_free && ra.rule == rule && ra.epoch == keyframes_epoch && !ra.keyframes.is_empty()) {
				// Made from declarations that read nothing of the element, from this very rule: what the style change was cannot
				// have changed them (task 686, VAL-6).
				next.push_back(ra);
				continue;
			}
			ra.keyframes.clear();
			ra.props.clear();
			ra.forget_tracks();
			bool context_free = true;
			for (const CssKeyframe &kf : rule->at().keyframes) {
				context_free = context_free && keyframe_declarations_context_free(kf.declarations);
				for (float offset : kf.offsets) {
					KeyframeStyle ks;
					ks.offset = offset;
					anim_build_keyframe(p_dom, p_node, ns, p_parent, kf.declarations, ra, ks);
					ra.keyframes.push_back(ks);
				}
			}
			// Sort by offset (stable).
			for (int i = 1; i < ra.keyframes.size(); i++) {
				for (int j = i; j > 0 && ra.keyframes[j - 1].offset > ra.keyframes[j].offset; j--) {
					SWAP(ra.keyframes.write[j - 1], ra.keyframes.write[j]);
				}
			}
			for (uint16_t prop : ra.props) {
				context_free = context_free && prop < CSS_PROP_LONGHAND_COUNT && css_property_animates_in_place((CssProp)prop);
			}
			ra.context_free = context_free;
			ra.rule = rule;
			ra.epoch = keyframes_epoch;
			next.push_back(ra);
		}
		ea->animations = next;
		script_rebuild_keyframes(p_dom, p_node, ns, p_parent, *ea);
		if (ea->transitions.is_empty() && ea->animations.is_empty() && ea->scripts.is_empty()) {
			anims.erase(p_node);
			return;
		}
	}
	// What the custom properties that can animate cascade to now (the next style change compares with it, and a keyframe
	// without a declaration at an end animates from or to it).
	ea->base_custom.clear();
	{
		auto snapshot = [&](const StringName &p_name) {
			const CssTokenList *v = ea->custom_applied.has(p_name) ? inject_base.getptr(p_name) : (ns.custom_properties.is_valid() ? ns.custom_properties->get(p_name) : nullptr);
			if (v) {
				ea->base_custom[p_name] = *v;
			}
		};
		for (const KeyValue<StringName, RegisteredProperty> &kv : registered) {
			snapshot(kv.key);
		}
		for (const TransitionDef &d : ns.transitions) {
			if (String(d.property).begins_with("--")) {
				snapshot(d.property);
			}
		}
		for (const RunningAnimation &ra : ea->animations) {
			for (const StringName &n : ra.custom_props) {
				snapshot(n);
			}
		}
	}
	ComputedStyle displayed;
	anim_apply_overlay(p_node, *ea, displayed);
	ns = displayed;
}

void StyleEngine::Impl::anim_custom_transitions(ElementAnim &ea, bool p_existed, const ComputedStyle &ns, const ComputedStyle *p_old_displayed) {
	LocalVector<StringName> names;
	for (const KeyValue<StringName, RegisteredProperty> &kv : registered) {
		names.push_back(kv.key);
	}
	for (const TransitionDef &d : ns.transitions) {
		if (String(d.property).begins_with("--") && !names.has(d.property)) {
			names.push_back(d.property);
		}
	}
	for (const StringName &name : names) {
		const TransitionDef *def = nullptr;
		for (const TransitionDef &d : ns.transitions) {
			if (d.property == SNAME("all") || d.property == name) {
				def = &d;
			}
		}
		const CssTokenList *nv = ea.custom_applied.has(name) ? inject_base.getptr(name) : (ns.custom_properties.is_valid() ? ns.custom_properties->get(name) : nullptr);
		const CssTokenList *ov = p_existed ? ea.base_custom.getptr(name) : (p_old_displayed && p_old_displayed->custom_properties.is_valid() ? p_old_displayed->custom_properties->get(name) : nullptr);
		int running = -1;
		for (int i = 0; i < ea.transitions.size(); i++) {
			if (ea.transitions[i].prop == CSS_PROP_CUSTOM && ea.transitions[i].custom == name && !ea.transitions[i].finished) {
				running = i;
			}
		}
		const bool changed = !custom_values_equal(ov, nv);
		if (running < 0 && (!def || !changed)) {
			continue;
		}
		if (!def) {
			anim_drop_transition(ea, running);
			continue;
		}
		const RegisteredProperty *rp = registered.getptr(name);
		const bool typed = (rp && !rp->syntax.universal) || (!rp && ov && nv && implicit_shader_syntax(name, *ov, *nv));
		if (!def->allow_discrete && !(typed && ov && nv)) {
			continue; // Only a typed property transitions smoothly; the others are discrete and need transition-behavior: allow-discrete.
		}
		if (running >= 0) {
			const RunningTransition &rt = ea.transitions[running];
			if (rt.custom_has_to == (nv != nullptr) && (!nv || custom_values_equal(&rt.custom_to, nv))) {
				continue; // Still heading for the same value.
			}
		} else if (!changed) {
			continue;
		}
		const float combined = MAX(def->duration, 0.0f) + def->delay;
		if (combined <= 0.0f) {
			if (running >= 0) {
				anim_drop_transition(ea, running);
			}
			continue;
		}
		const CssTokenList *shown = p_existed ? ea.custom_applied.getptr(name) : nullptr;
		const CssTokenList *from = shown ? shown : ov;
		RunningTransition nt;
		nt.prop = CSS_PROP_CUSTOM;
		nt.custom = name;
		nt.custom_has_from = from != nullptr;
		if (from) {
			nt.custom_from = *from;
		}
		nt.custom_has_to = nv != nullptr;
		if (nv) {
			nt.custom_to = *nv;
		}
		nt.clock.anchor = now;
		nt.uid = next_uid++;
		nt.duration = MAX(def->duration, 0.0f);
		nt.delay = def->delay;
		nt.easing = def->easing;
		if (running >= 0) {
			const RunningTransition &rt = ea.transitions[running];
			if (rt.custom_has_from && nv && custom_values_equal(&rt.custom_from, nv) && rt.duration > 0.0f) {
				// Reversing: shorten by how far the old transition got (CSS Transitions 1 section 3).
				double active = MAX(0.0, rt.clock.elapsed(now) - rt.delay);
				double progress = CLAMP(active / rt.duration, 0.0, 1.0);
				double eased = css_easing_eval(rt.easing, (float)progress);
				float factor = (float)CLAMP(eased * rt.reversing_factor + (1.0 - rt.reversing_factor), 0.0, 1.0);
				nt.duration = nt.duration * factor;
				nt.delay = nt.delay < 0.0f ? nt.delay * factor : nt.delay;
				nt.reversing_factor = factor;
			}
			anim_drop_transition(ea, running);
		}
		ea.transitions.push_back(nt);
	}
}

void StyleEngine::Impl::anim_refresh_custom(Dom &p_dom, NodeId p_node, const ComputedStyle *p_parent, int p_parent_kw, CascadeResult &p_cascade, ComputedStyle &r_style, int &r_kw) {
	ElementAnim *ea = anims.getptr(p_node);
	if (!ea || custom_maps_equal(ea->custom_values, ea->custom_applied, &anim_stats)) {
		return;
	}
	ea->custom_applied = ea->custom_values;
	compute_style(p_dom, p_node, p_parent, p_parent_kw, PSEUDO_ELEMENT_NONE, p_cascade, r_style, r_kw);
	ea->base = r_style;
	ComputedStyle displayed;
	anim_apply_overlay(p_node, *ea, displayed);
	r_style = displayed;
}

bool StyleEngine::Impl::anim_update_in_place(Dom &p_dom, StyleResult &r_result, NodeId p_node, ElementAnim &ea, int32_t p_slot) {
	// What the whole-style tick does with an element (overlay the base, compare with the style, store it) costs two copies and a diff of
	// the whole style per element per frame. Here the element's style already is the base with the last tick's animated longhands on it, so
	// those longhands (the last tick's, which may have stopped applying, and this tick's) are put back to the base's values, the overlay
	// writes this tick's, and only those longhands are compared. Nothing outside them can have changed: display, which the whole-style
	// path also watches, is not one of them.
	if (!ea.applied_in_place || (animation_legacy && (!ea.custom_applied.is_empty() || !ea.custom_values.is_empty()))) {
		return false;
	}
	anim_props.clear();
	for (uint16_t prop : ea.applied_props) {
		anim_props.push_back(prop);
	}
	if (!anim_collect_props(ea, anim_props)) {
		return false;
	}
	ComputedStyle *writing = r_result.writable(p_dom, p_node); // its own slot (a shared one is copied first: the others do not animate)
	if (!writing) {
		return false;
	}
	ComputedStyle &style = *writing;
	ComputedStyle &anim_old_values = style_scratch().anim_old_values;
	bool containing_block = false;
	for (uint16_t prop : anim_props) {
		if (css_property_may_make_containing_block((CssProp)prop)) {
			containing_block = true;
			break;
		}
	}
	const bool was_containing_block = containing_block && style.makes_containing_block();
	for (uint16_t prop : anim_props) {
		css_copy_property((CssProp)prop, style, anim_old_values);
		css_copy_property((CssProp)prop, ea.base, style);
	}
	anim_stats.ticks_in_place++;
	anim_stats.property_writes += anim_props.size();
	anim_apply_overlay(p_node, ea, style, true);
	uint8_t diff = 0;
	bool moved_only = true; // every property that changed is one the transform is worked out from
	for (uint16_t prop : anim_props) {
		const uint8_t prop_diff = css_diff_animated_property((CssProp)prop, anim_old_values, style);
		moved_only = moved_only && (prop_diff == 0 || prop_diff == (STYLE_DIFF_PAINT | STYLE_DIFF_MOVED));
		diff |= prop_diff;
	}
	anim_stats.property_diffs += anim_props.size();
	if (containing_block && was_containing_block != style.makes_containing_block()) {
		diff |= STYLE_DIFF_CONTAINING;
	}
	bool custom_changed = false; // an animated custom property moved: the style pass, or (for a uniform alone) the painter, takes it from here
	if (!custom_maps_equal(ea.custom_values, ea.custom_applied, &anim_stats)) {
		if (anim_custom_paint_only(p_dom, r_result, p_node, ea, style)) {
			anim_stats.custom_paint_only++;
			p_dom.mark_dirty(p_node, DIRTY_PAINT);
		} else {
			// The element (and what inherits it) computes its style again.
			anim_stats.custom_restyles++;
			ea.custom_applied = ea.custom_values;
			ea.custom_restyle = true;
			p_dom.mark_dirty(p_node, DIRTY_STYLE);
		}
		custom_changed = true;
	}
	ea.moved = ea.moved || (diff & STYLE_DIFF_MOVED);
	ea.tick_changed = diff != 0 || custom_changed;
	if (diff) {
		// (No note_style(): it looks at fields none of these longhands is.)
		r_result.styles.klass(p_dom.get(p_node).style_index) = next_style_class++; // No longer what its cascade alone gives.
		if (diff & STYLE_DIFF_LAYOUT) {
			p_dom.mark_layout_dirty(p_node, !(diff & STYLE_DIFF_LAYOUT_SHAPE));
		} else if (diff & STYLE_DIFF_CONTAINING) {
			p_dom.mark_containing_dirty(p_node);
		} else if (diff & STYLE_DIFF_PAINT) {
			if (moved_only && diff == (STYLE_DIFF_PAINT | STYLE_DIFF_MOVED)) {
				p_dom.mark_paint_moved(p_node); // only the transform: the display list moves the recorded layer
			} else {
				p_dom.mark_dirty(p_node, DIRTY_PAINT);
			}
		}
	}
	return true;
}

// A tick moved animated custom properties, and the painter alone reads them (task 686, VAL-4): the shader uniforms of the element itself, which
// its own declarations do not read through var(), with no element below it and no pseudo-element to inherit them. The values go into the
// element's style and the element repaints; no cascade, no style pass, and the properties it animates stay the same ones (nothing appeared or
// went), so what inherits and what reads them stays as the style pass last saw it. False when anything else could read them.
bool StyleEngine::Impl::anim_custom_paint_only(Dom &p_dom, StyleResult &r_result, NodeId p_node, ElementAnim &r_anim, ComputedStyle &r_style) {
	if (animation_legacy || !r_anim.custom_var_reads_valid || r_style.custom_properties.is_null() || r_anim.custom_values.size() != r_anim.custom_applied.size() || (r_anim.custom_var_reads & CUSTOMS_ANY)) {
		return false;
	}
	for (const KeyValue<StringName, CssTokenList> &kv : r_anim.custom_values) {
		if (!r_anim.custom_applied.has(kv.key) || !String(kv.key).begins_with("--shader-") || (r_anim.custom_var_reads & custom_name_bit(String(kv.key)))) {
			return false;
		}
	}
	for (NodeId c = p_dom.get(p_node).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		if (p_dom.get(c).type == NODE_ELEMENT) {
			return false;
		}
	}
	if (!r_result.pseudo_index.is_empty()) {
		for (int pe = PSEUDO_ELEMENT_BEFORE; pe <= PSEUDO_ELEMENT_BACKDROP; pe++) {
			if (const int32_t *existing = r_result.pseudo_index.getptr((uint64_t(p_node) << 8) | uint64_t(pe))) {
				if (r_result.pseudo_styles[*existing].style_index >= 0) {
					return false;
				}
			}
		}
	}
	// The element's map with the moved values over its own entries (a map a style holds is not written: the style that held the old one
	// goes on holding it until this one replaces it).
	const Ref<CustomPropertyMap> old = r_style.custom_properties;
	Ref<CustomPropertyMap> next;
	next.instantiate();
	next->parent = old->parent;
	next->depth = old->depth;
	next->values = old->values;
	next->hidden = old->hidden;
	for (const KeyValue<StringName, CssTokenList> &kv : r_anim.custom_values) {
		next->set(kv.key, kv.value);
		r_anim.custom_applied[kv.key] = kv.value;
	}
	next->set_canonical();
	r_style.custom_properties = next;
	if (r_anim.base.custom_properties == old) {
		r_anim.base.custom_properties = next;
	}
	r_result.styles.klass(p_dom.get(p_node).style_index) = next_style_class++; // No longer what its cascade alone gives.
	return true;
}

// While a transform animates, the scroll range around its element stays what it was: working it out again reads every box beside the
// element and beside its ancestors, every frame, for every element that moves. It follows when the animation comes to rest.
void StyleEngine::Impl::anim_settle_moved(Dom &p_dom, NodeId p_node, ElementAnim &ea, bool p_running) {
	if (ea.moved && !p_running) {
		ea.moved = false;
		p_dom.mark_transform_moved(p_node);
	}
}

// After a tick: whether the element can be left alone until something reaches it (task 686, VAL-12). Only when the tick found nothing
// running and changed nothing, and the element has nothing that moves without time passing (a script animation, which Animation objects
// reach, an animated custom property, a scroll or view timeline).
void StyleEngine::Impl::anim_note_settled(ElementAnim &r_ea, bool p_running) {
	bool settle = !animation_legacy && !p_running && !r_ea.tick_changed && r_ea.has_base && r_ea.scripts.is_empty() && r_ea.custom_values.is_empty() && r_ea.custom_applied.is_empty();
	if (settle) {
		for (const RunningAnimation &ra : r_ea.animations) {
			if (ra.def.timeline.kind != TimelineRef::AUTO) {
				settle = false;
				break;
			}
		}
	}
	r_ea.settled = settle;
}

bool StyleEngine::Impl::anim_update_element(Dom &p_dom, StyleResult &r_result, NodeId p_node, ElementAnim &ea, LocalVector<NodeId> *r_deferred_anim_erase) {
	anim_stats.entries_ticked++;
	ea.tick_changed = false;
	int32_t slot = p_dom.is_alive(p_node) ? p_dom.get(p_node).style_index : -1;
	if (!r_result.styles.has_slot(slot)) {
		// Hidden descendants hold no style slot, but script Web Animations still advance and finish (Web Animations 1).
		if (!ea.scripts.is_empty()) {
			script_tick(ea);
			script_update_finished(p_node, ea);
			script_cleanup(p_node, ea);
			return script_running(ea);
		}
		return false;
	}
	script_tick(ea);
	if (!ea.has_base) {
		return script_running(ea); // its first style comes with the next update()
	}
	if (animate_in_place && anim_update_in_place(p_dom, r_result, p_node, ea, slot)) {
		bool running = !ea.transitions.is_empty();
		for (const RunningAnimation &ra : ea.animations) {
			if (!ra.ended && !ra.clock.paused && !ra.cancelled && ra.def.timeline.kind == TimelineRef::AUTO) {
				running = true;
			}
		}
		script_cleanup(p_node, ea);
		running = running || script_running(ea);
		anim_settle_moved(p_dom, p_node, ea, running);
		anim_note_settled(ea, running);
		return running;
	}
	anim_stats.ticks_whole_style++;
	bool other_change = false; // something besides the style that a next tick must follow up: display flips, a custom property
	const Display old_display = r_result.styles[slot].display;
	anim_stats.style_constructions++;
	ComputedStyle displayed;
	anim_apply_overlay(p_node, ea, displayed);
	if (skip_hidden_subtrees && old_display != DISPLAY_NONE && displayed.display == DISPLAY_NONE) {
		// An allow-discrete exit transition just finished: clear pseudos, descendants and any remaining CSS animations.
		if (ea.base.display == DISPLAY_NONE) {
			cancel_css_animations(p_node, ea, false);
			if (!ea.scripts.is_empty()) {
				anim_apply_overlay(p_node, ea, displayed);
			} else {
				displayed = ea.base;
			}
		}
		note_container(p_node, displayed);
		clear_pseudo_styles(r_result, p_node);
		clear_hidden_subtree(p_dom, r_result, p_node, false, r_deferred_anim_erase);
		other_change = true;
		if (ea.transitions.is_empty() && ea.animations.is_empty() && ea.scripts.is_empty() && r_deferred_anim_erase) {
			r_deferred_anim_erase->push_back(p_node);
		}
	} else if (skip_hidden_subtrees && old_display == DISPLAY_NONE && displayed.display != DISPLAY_NONE) {
		// A delayed allow-discrete enter transition just became visible: the next update() must style pseudos and descendants.
		note_container(p_node, displayed);
		p_dom.mark_dirty(p_node, DIRTY_STYLE | DIRTY_CHILD_STYLE | DIRTY_LAYOUT | DIRTY_PAINT);
		other_change = true;
	}
	if (!custom_maps_equal(ea.custom_values, ea.custom_applied, &anim_stats)) {
		// An animated custom property moved: the element (and what inherits it) computes its style again.
		anim_stats.custom_restyles++;
		ea.custom_applied = ea.custom_values;
		ea.custom_restyle = true;
		p_dom.mark_dirty(p_node, DIRTY_STYLE);
		other_change = true;
	}
	anim_stats.style_diffs++;
	bool paint_other = false;
	uint8_t diff = css_diff_styles(r_result.styles[slot], displayed, &paint_other);
	ea.moved = ea.moved || (diff & STYLE_DIFF_MOVED);
	if (diff) {
		r_result.note_style(displayed);
		anim_stats.style_copies++;
		*r_result.writable(p_dom, p_node) = displayed;
		slot = p_dom.get(p_node).style_index; // a shared style was copied first
		r_result.styles.klass(slot) = next_style_class++; // No longer what its cascade alone gives.
		if (diff & STYLE_DIFF_LAYOUT) {
			p_dom.mark_layout_dirty(p_node, !(diff & STYLE_DIFF_LAYOUT_SHAPE));
		} else if (diff & STYLE_DIFF_CONTAINING) {
			p_dom.mark_containing_dirty(p_node);
		} else if (diff & STYLE_DIFF_PAINT) {
			if (!paint_other && diff == (STYLE_DIFF_PAINT | STYLE_DIFF_MOVED)) {
				p_dom.mark_paint_moved(p_node); // only the transform: the display list moves the recorded layer
			} else {
				p_dom.mark_dirty(p_node, DIRTY_PAINT);
			}
		}
	}
	bool running = !ea.transitions.is_empty();
	for (const RunningAnimation &ra : ea.animations) {
		if (!ra.ended && !ra.clock.paused && !ra.cancelled && ra.def.timeline.kind == TimelineRef::AUTO) {
			running = true;
		}
	}
	script_cleanup(p_node, ea);
	running = running || script_running(ea);
	anim_settle_moved(p_dom, p_node, ea, running);
	ea.tick_changed = diff != 0 || other_change;
	anim_note_settled(ea, running);
	return running;
}

uint32_t StyleEngine::get_transition_style_copies() const {
	HashSet<const void *> held;
	for (const KeyValue<NodeId, ElementAnim> &kv : impl->anims) {
		for (const RunningTransition &rt : kv.value.transitions) {
			if (rt.from.is_valid()) {
				held.insert(rt.from.identity());
			}
			if (rt.to.is_valid()) {
				held.insert(rt.to.identity());
			}
		}
	}
	return held.size();
}

void StyleEngine::get_font_size_animating(HashSet<NodeId> &r_nodes) const {
	r_nodes.clear();
	for (const KeyValue<NodeId, ElementAnim> &kv : impl->anims) {
		bool animating = false;
		for (const RunningTransition &rt : kv.value.transitions) {
			if (!rt.finished && rt.prop == CSS_PROP_FONT_SIZE) {
				animating = true;
				break;
			}
		}
		for (const RunningAnimation &ra : kv.value.animations) {
			if (animating) {
				break;
			}
			if (ra.ended || ra.clock.paused || ra.cancelled) {
				continue;
			}
			for (uint16_t prop : ra.props) {
				if (prop == CSS_PROP_FONT_SIZE) {
					animating = true;
					break;
				}
			}
		}
		if (animating) {
			r_nodes.insert(kv.key);
		}
	}
}

void StyleEngine::set_timeline_provider(TimelineProvider *p_provider) {
	impl->timeline_provider = p_provider;
}

bool StyleEngine::has_timeline_animations() const {
	for (const KeyValue<NodeId, ElementAnim> &kv : impl->anims) {
		for (const RunningAnimation &ra : kv.value.animations) {
			if (ra.def.timeline.kind != TimelineRef::AUTO && ra.def.timeline.kind != TimelineRef::NONE) {
				return true;
			}
		}
	}
	return false;
}

bool StyleEngine::node_has_running_animation(NodeId p_node) const {
	const ElementAnim *ea = impl->anims.getptr(p_node);
	if (!ea) {
		return false;
	}
	for (const RunningTransition &t : ea->transitions) {
		if (!t.finished) {
			return true;
		}
	}
	for (const RunningAnimation &a : ea->animations) {
		if (!a.ended && !a.cancelled) {
			return true;
		}
	}
	return impl->script_running(*ea);
}

bool StyleEngine::has_active_animations() const {
	for (const KeyValue<NodeId, ElementAnim> &kv : impl->anims) {
		if (!kv.value.transitions.is_empty()) {
			return true;
		}
		// An animation that ended and only holds its last frame (`animation-fill-mode: forwards`) has nothing left to run. A scroll-driven one
		// moves with the scroll position, not with time.
		for (const RunningAnimation &a : kv.value.animations) {
			if (!a.ended && !a.cancelled && !a.clock.paused && a.def.timeline.kind == TimelineRef::AUTO) {
				return true;
			}
		}
		if (impl->script_running(kv.value)) {
			return true;
		}
	}
	return false;
}

StyleEngine::AnimationTickStats StyleEngine::get_animation_tick_stats() const {
	return impl->anim_stats;
}

void StyleEngine::reset_animation_tick_stats() {
	impl->anim_stats = AnimationTickStats();
}

void StyleEngine::set_animate_in_place(bool p_enabled) {
	impl->animate_in_place = p_enabled;
}

void StyleEngine::Impl::forget_destroyed(Dom &p_dom) {
	if (!p_dom.has_destroyed_elements()) {
		return;
	}
	LocalVector<NodeId> gone;
	p_dom.take_destroyed_elements(gone);
	for (const NodeId n : gone) {
		anims.erase(n);
	}
}

bool StyleEngine::animate(Dom &p_dom, StyleResult &r_result, double p_time) {
	Impl &I = *impl;
	I.forget_destroyed(p_dom);
	I.now = p_time;
	bool stamped = false;
	bool running = false;
	LocalVector<NodeId> remove;
	for (KeyValue<NodeId, ElementAnim> &kv : I.anims) {
		if (!p_dom.is_alive(kv.key)) {
			remove.push_back(kv.key);
			continue;
		}
		if (kv.value.settled) {
			continue; // it showed what it shows when it last ticked, and nothing has touched it since
		}
		if (!stamped) {
			stamped = true;
			I.computed_stamp++; // an animation may change anything that is read from a computed style
		}
		// An animation moves a transform's value every frame; it is only when the element gains or loses one that hit testing's pruning changes.
		const int32_t slot_before = p_dom.is_alive(kv.key) ? p_dom.get(kv.key).style_index : -1;
		const bool special_before = r_result.styles.has_slot(slot_before) && r_result.styles[slot_before].hit_special();
		if (I.anim_update_element(p_dom, r_result, kv.key, kv.value, &remove)) {
			running = true;
		}
		const int32_t slot_after = p_dom.is_alive(kv.key) ? p_dom.get(kv.key).style_index : -1;
		if (special_before != (r_result.styles.has_slot(slot_after) && r_result.styles[slot_after].hit_special())) {
			I.hit_stamp++;
		}
		if (kv.value.had_scripts && kv.value.transitions.is_empty() && kv.value.animations.is_empty() && kv.value.scripts.is_empty() && kv.value.custom_values.is_empty() && kv.value.custom_applied.is_empty()) {
			remove.push_back(kv.key);
		}
	}
	for (NodeId n : remove) {
		I.anims.erase(n);
	}
	return running;
}

} // namespace HtmlUI
