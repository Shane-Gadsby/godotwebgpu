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

#include "core/math/math_funcs.h"

// Interpolation of computed values (CSS Values 4 section 4, per animation type), transitions (CSS Transitions 1) and
// keyframe animations (CSS Animations 1).

namespace HtmlUI {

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

Length lerp_length(const Length &a, const Length &b, double t) {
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

bool lerp_shadows(const Vector<Shadow> &a, const Vector<Shadow> &b, double t, Vector<Shadow> &r_out) {
	int n = MAX(a.size(), b.size());
	r_out.clear();
	for (int i = 0; i < n; i++) {
		Shadow sa = i < a.size() ? a[i] : zero_shadow(b[i].inset, b[i].color);
		Shadow sb = i < b.size() ? b[i] : zero_shadow(a[i].inset, a[i].color);
		if (sa.inset != sb.inset) {
			return false;
		}
		Shadow s;
		s.inset = sa.inset;
		s.color = lerp_color(sa.color, sb.color, t);
		s.offset_x = lerp_value(sa.offset_x, sb.offset_x, t);
		s.offset_y = lerp_value(sa.offset_y, sb.offset_y, t);
		s.blur = MAX(0.0f, lerp_value(sa.blur, sb.blur, t));
		s.spread = lerp_value(sa.spread, sb.spread, t);
		r_out.push_back(s);
	}
	return true;
}

TransformFunction identity_like(const TransformFunction &f) {
	TransformFunction i;
	i.kind = f.kind;
	if (f.kind == TransformFunction::SCALE) {
		i.args[0].px = 1.0f;
		i.args[1].px = 1.0f;
	}
	return i;
}

bool lerp_transforms(const Vector<TransformFunction> &a, const Vector<TransformFunction> &b, double t, Vector<TransformFunction> &r_out) {
	int n = MAX(a.size(), b.size());
	r_out.clear();
	for (int i = 0; i < n; i++) {
		TransformFunction fa = i < a.size() ? a[i] : identity_like(b[i]);
		TransformFunction fb = i < b.size() ? b[i] : identity_like(a[i]);
		if (fa.kind != fb.kind) {
			return false;
		}
		TransformFunction f;
		f.kind = fa.kind;
		switch (f.kind) {
			case TransformFunction::TRANSLATE:
				f.args[0] = lerp_length(fa.args[0], fb.args[0], t);
				f.args[1] = lerp_length(fa.args[1], fb.args[1], t);
				break;
			case TransformFunction::SCALE:
			case TransformFunction::ROTATE:
			case TransformFunction::SKEW:
				f.args[0].px = lerp_value(fa.args[0].px, fb.args[0].px, t);
				f.args[1].px = lerp_value(fa.args[1].px, fb.args[1].px, t);
				break;
			case TransformFunction::MATRIX:
				for (int k = 0; k < 6; k++) {
					f.matrix[k] = lerp_value(fa.matrix[k], fb.matrix[k], t);
				}
				break;
		}
		r_out.push_back(f);
	}
	return true;
}

} // namespace

bool css_property_is_animatable(CssProp p, bool p_allow_discrete) {
	if (p >= CSS_PROP_LONGHAND_COUNT) {
		return false;
	}
	switch (css_property_table[p].anim) {
		case CSS_ANIM_NONE:
			return false;
		case CSS_ANIM_DISCRETE:
		case CSS_ANIM_LIST:
			return p_allow_discrete || p == CSS_PROP_BACKGROUND_POSITION_X || p == CSS_PROP_BACKGROUND_POSITION_Y;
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
					out.transform_origin[i] = lerp_length(from.transform_origin[i], to.transform_origin[i], t);
				}
				return true;
			}
			if (p == CSS_PROP_OBJECT_POSITION) {
				for (int i = 0; i < 2; i++) {
					out.object_position[i] = lerp_length(from.object_position[i], to.object_position[i], t);
				}
				return true;
			}
			if (p == CSS_PROP_TAB_SIZE) {
				out.tab_size = (uint8_t)CLAMP(Math::round(lerp_value((double)from.tab_size, (double)to.tab_size, t)), 0.0, 255.0);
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
				*css_length_field(p, out) = lerp_length(*lf, *css_length_field(p, o), t);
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
			const Vector<Shadow> &a = p == CSS_PROP_BOX_SHADOW ? from.box_shadow : from.text_shadow;
			const Vector<Shadow> &b = p == CSS_PROP_BOX_SHADOW ? to.box_shadow : to.text_shadow;
			Vector<Shadow> r;
			if (!lerp_shadows(a, b, t, r)) {
				return discrete();
			}
			(p == CSS_PROP_BOX_SHADOW ? out.box_shadow : out.text_shadow) = r;
			return true;
		}
		case CSS_ANIM_TRANSFORM: {
			Vector<TransformFunction> r;
			if (!lerp_transforms(from.transform, to.transform, t, r)) {
				return discrete();
			}
			out.transform = r;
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
		case CSS_ANIM_LIST: {
			if ((p == CSS_PROP_BACKGROUND_POSITION_X || p == CSS_PROP_BACKGROUND_POSITION_Y) && from.background_layers.size() == to.background_layers.size() && out.background_layers.size() == from.background_layers.size()) {
				int axis = p == CSS_PROP_BACKGROUND_POSITION_X ? 0 : 1;
				for (int i = 0; i < from.background_layers.size(); i++) {
					out.background_layers.write[i].position[axis] = lerp_length(from.background_layers[i].position[axis], to.background_layers[i].position[axis], t);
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
bool property_values_equal(CssProp p, const ComputedStyle &a, const ComputedStyle &b) {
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
	return css_styles_equal_property(p, a, b);
}

} // namespace

void StyleEngine::Impl::anim_apply_overlay(NodeId p_node, ElementAnim &ea, ComputedStyle &out) {
	out = ea.base;
	// Keyframe animations, in animation-name order (later ones win).
	for (RunningAnimation &ra : ea.animations) {
		const AnimationDef &def = ra.def;
		double elapsed = (ra.paused_at >= 0.0 ? ra.paused_at : now) - ra.start_time - ra.paused_total;
		double active = elapsed - def.delay;
		double duration = def.duration;
		double total = duration * (Math::is_inf(def.iteration_count) ? INFINITY : (double)def.iteration_count);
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
			ev.type = StringName("animationend");
			ev.name = ra.name;
			ev.elapsed_time = total;
			events.push_back(ev);
		}
		if (!apply) {
			continue;
		}
		for (uint16_t prop : ra.props) {
			// Keyframes that declare this property, with implicit ends from the base style.
			struct Seg {
				double offset;
				const ComputedStyle *style;
				const EasingFunction *easing;
			};
			LocalVector<Seg> segs;
			for (const KeyframeStyle &k : ra.keyframes) {
				bool has = false;
				for (uint16_t kp : k.props) {
					if (kp == prop) {
						has = true;
						break;
					}
				}
				if (has) {
					segs.push_back({ k.offset, &k.style, k.has_easing ? &k.easing : &def.easing });
				}
			}
			if (segs.is_empty()) {
				continue;
			}
			if (segs[0].offset > 0.0) {
				segs.insert(0, { 0.0, &ea.base, &def.easing });
			}
			if (segs[segs.size() - 1].offset < 1.0) {
				segs.push_back({ 1.0, &ea.base, &def.easing });
			}
			int seg = 0;
			for (uint32_t i = 0; i + 1 < segs.size(); i++) {
				if (progress >= segs[i].offset) {
					seg = i;
				}
			}
			double span = segs[seg + 1].offset - segs[seg].offset;
			double seg_t = span > 0.0 ? CLAMP((progress - segs[seg].offset) / span, 0.0, 1.0) : 1.0;
			double eased = css_easing_eval(*segs[seg].easing, (float)seg_t);
			css_interpolate_property((CssProp)prop, *segs[seg].style, *segs[seg + 1].style, eased, out);
		}
	}
	// Transitions override animations.
	for (RunningTransition &rt : ea.transitions) {
		if (rt.finished) {
			continue;
		}
		double elapsed = now - rt.start_time;
		if (elapsed < rt.delay) {
			css_copy_property(rt.prop, rt.from, out);
			continue;
		}
		double active = elapsed - rt.delay;
		if (rt.duration <= 0.0f || active >= rt.duration) {
			rt.finished = true;
			css_copy_property(rt.prop, rt.to, out);
			StyleEvent ev;
			ev.node = p_node;
			ev.type = StringName("transitionend");
			ev.name = StringName(css_property_table[rt.prop].name);
			ev.elapsed_time = rt.duration;
			events.push_back(ev);
			continue;
		}
		double eased = css_easing_eval(rt.easing, (float)(active / rt.duration));
		css_interpolate_property(rt.prop, rt.from, rt.to, eased, out);
	}
	for (int i = ea.transitions.size() - 1; i >= 0; i--) {
		if (ea.transitions[i].finished) {
			ea.transitions.remove_at(i);
		}
	}
}

void StyleEngine::Impl::anim_style_changed(Dom &p_dom, NodeId p_node, const ComputedStyle *p_parent, const ComputedStyle *p_old_displayed, ComputedStyle &ns, bool p_had_old) {
	ElementAnim *ea = anims.getptr(p_node);
	bool existed = ea != nullptr;
	if (!existed && ns.transitions.is_empty() && ns.animations.is_empty()) {
		return;
	}
	ComputedStyle old_base;
	bool have_old = false;
	if (existed) {
		old_base = ea->base;
		have_old = true;
	} else if (p_had_old && p_old_displayed) {
		old_base = *p_old_displayed;
		have_old = true;
	}
	if (!existed) {
		ea = &anims[p_node];
	}
	ea->base = ns;

	// Transitions: compare before-change and after-change styles. Nothing can start when nothing changed.
	const bool unchanged = have_old && ea->transitions.is_empty() && css_diff_styles(old_base, ns) == 0;
	if (have_old && !unchanged) {
		// The transition entry of every longhand, the way match_transition() finds it, in one pass over the entries.
		const TransitionDef *defs[CSS_PROP_LONGHAND_COUNT] = {};
		for (const TransitionDef &d : ns.transitions) {
			if (String(d.property) == "all") {
				for (int pi = 0; pi < CSS_PROP_LONGHAND_COUNT; pi++) {
					defs[pi] = &d;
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
					defs[css_shorthand_longhands[info.longhand_start + i]] = &d;
				}
			} else if (dp < CSS_PROP_LONGHAND_COUNT) {
				defs[dp] = &d;
			}
		}
		for (int pi = 0; pi < CSS_PROP_LONGHAND_COUNT; pi++) {
			CssProp p = (CssProp)pi;
			int running = -1;
			for (int i = 0; i < ea->transitions.size(); i++) {
				if (ea->transitions[i].prop == p && !ea->transitions[i].finished) {
					running = i;
				}
			}
			const TransitionDef *def = defs[p];
			if (running < 0 && (!def || property_values_equal(p, old_base, ns))) {
				continue; // Not transitioning, or not changing.
			}
			if (!def) {
				if (running >= 0) {
					ea->transitions.remove_at(running);
				}
				continue;
			}
			if (!css_property_is_animatable(p, def->allow_discrete)) {
				continue;
			}
			if (running >= 0) {
				if (property_values_equal(p, ea->transitions[running].to, ns)) {
					continue; // Still heading for the same value.
				}
			} else if (property_values_equal(p, old_base, ns)) {
				continue;
			}
			float combined = MAX(def->duration, 0.0f) + def->delay;
			if (combined <= 0.0f) {
				if (running >= 0) {
					ea->transitions.remove_at(running);
				}
				continue;
			}
			RunningTransition nt;
			nt.prop = p;
			nt.from = p_old_displayed ? *p_old_displayed : old_base;
			nt.to = ns;
			nt.start_time = now;
			nt.duration = MAX(def->duration, 0.0f);
			nt.delay = def->delay;
			nt.easing = def->easing;
			if (running >= 0) {
				const RunningTransition &rt = ea->transitions[running];
				if (property_values_equal(p, rt.from, ns) && rt.duration > 0.0f) {
					// Reversing: shorten by how far the old transition got (CSS Transitions 1 section 3).
					double active = MAX(0.0, now - rt.start_time - rt.delay);
					double progress = CLAMP(active / rt.duration, 0.0, 1.0);
					double eased = css_easing_eval(rt.easing, (float)progress);
					float factor = (float)CLAMP(eased * rt.reversing_factor + (1.0 - rt.reversing_factor), 0.0, 1.0);
					nt.duration = nt.duration * factor;
					nt.delay = nt.delay < 0.0f ? nt.delay * factor : nt.delay;
					nt.reversing_factor = factor;
				}
				ea->transitions.remove_at(running);
			}
			ea->transitions.push_back(nt);
		}
	}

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
			ra.start_time = now;
		}
		if (def.paused && ra.paused_at < 0.0) {
			ra.paused_at = now;
		} else if (!def.paused && ra.paused_at >= 0.0) {
			ra.paused_total += now - ra.paused_at;
			ra.paused_at = -1.0;
		}
		ra.def = def;
		ra.keyframes.clear();
		ra.props.clear();
		const String *base = &base_path;
		for (const CssKeyframe &kf : rule->keyframes) {
			LocalVector<uint16_t> props;
			for (const CssDeclaration &d : kf.declarations) {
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
			for (float offset : kf.offsets) {
				KeyframeStyle ks;
				ks.offset = offset;
				ks.style = ns;
				apply_plain_declarations(kf.declarations, base, ks.style, p_parent, &p_dom, p_node);
				for (const CssDeclaration &d : kf.declarations) {
					if (d.name == StringName("animation-timing-function") && !d.value.is_empty()) {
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
					for (uint16_t e : ra.props) {
						known = known || e == pr;
					}
					if (!known) {
						ra.props.push_back(pr);
					}
				}
				ra.keyframes.push_back(ks);
			}
		}
		// Sort by offset (stable).
		for (int i = 1; i < ra.keyframes.size(); i++) {
			for (int j = i; j > 0 && ra.keyframes[j - 1].offset > ra.keyframes[j].offset; j--) {
				SWAP(ra.keyframes.write[j - 1], ra.keyframes.write[j]);
			}
		}
		next.push_back(ra);
	}
	ea->animations = next;
	if (ea->transitions.is_empty() && ea->animations.is_empty()) {
		anims.erase(p_node);
		return;
	}
	ComputedStyle displayed;
	anim_apply_overlay(p_node, *ea, displayed);
	ns = displayed;
}

bool StyleEngine::Impl::anim_update_element(Dom &p_dom, StyleResult &r_result, NodeId p_node, ElementAnim &ea) {
	int32_t slot = p_dom.is_alive(p_node) ? p_dom.get(p_node).style_index : -1;
	if (slot < 0 || slot >= r_result.styles.size()) {
		return false;
	}
	ComputedStyle displayed;
	anim_apply_overlay(p_node, ea, displayed);
	uint8_t diff = css_diff_styles(r_result.styles[slot], displayed);
	if (diff) {
		r_result.styles.write[slot] = displayed;
		if (slot < style_class.size()) {
			style_class.write[slot] = next_style_class++; // No longer what its cascade alone gives.
		}
		if (diff & STYLE_DIFF_LAYOUT) {
			p_dom.mark_dirty(p_node, DIRTY_LAYOUT | DIRTY_PAINT);
		} else if (diff & STYLE_DIFF_PAINT) {
			p_dom.mark_dirty(p_node, DIRTY_PAINT);
		}
	}
	bool running = !ea.transitions.is_empty();
	for (const RunningAnimation &ra : ea.animations) {
		if (!ra.ended && ra.paused_at < 0.0) {
			running = true;
		}
	}
	return running;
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
			if (ra.ended || ra.paused_at >= 0.0) {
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

bool StyleEngine::animate(Dom &p_dom, StyleResult &r_result, double p_time) {
	Impl &I = *impl;
	I.now = p_time;
	bool running = false;
	LocalVector<NodeId> remove;
	for (KeyValue<NodeId, ElementAnim> &kv : I.anims) {
		if (!p_dom.is_alive(kv.key)) {
			remove.push_back(kv.key);
			continue;
		}
		if (I.anim_update_element(p_dom, r_result, kv.key, kv.value)) {
			running = true;
		}
	}
	for (NodeId n : remove) {
		I.anims.erase(n);
	}
	return running;
}

} // namespace HtmlUI
