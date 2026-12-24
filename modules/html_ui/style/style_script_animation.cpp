/**************************************************************************/
/*  style_script_animation.cpp                                            */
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

// Web Animations (https://www.w3.org/TR/web-animations-1/): element.animate() keyframe effects, the playback state of every kind
// of animation (script, CSS animation, CSS transition) and the commands that move it. One clock (the view's animation time), the
// interpolation of style_animation.cpp, and the same overlay: a script animation is applied after the CSS animations of its element
// and under its transitions.

namespace HtmlUI {

// ---- Effect timing (Web Animations 1 section 3) ----

double EffectTiming::active_duration() const {
	if (duration == 0.0 || iterations == 0.0) {
		return 0.0;
	}
	return duration * iterations;
}

double EffectTiming::end_time() const {
	return MAX(delay + active_duration() + end_delay, 0.0);
}

EffectResult css_effect_compute(const EffectTiming &p_timing, bool p_has_local, double p_local, bool p_backwards) {
	EffectResult r;
	if (!p_has_local) {
		return r;
	}
	const double active_duration = p_timing.active_duration();
	const double end_time = p_timing.end_time();
	const double before_boundary = MAX(MIN(p_timing.delay, end_time), 0.0);
	const double after_boundary = MAX(MIN(p_timing.delay + active_duration, end_time), 0.0);
	if (p_local < before_boundary || (p_local == before_boundary && p_backwards)) {
		r.phase = EffectResult::BEFORE;
	} else if (p_local > after_boundary || (p_local == after_boundary && !p_backwards)) {
		r.phase = EffectResult::AFTER;
	} else {
		r.phase = EffectResult::ACTIVE;
	}
	switch (r.phase) {
		case EffectResult::BEFORE:
			if (p_timing.fill == 2 || p_timing.fill == 3) {
				r.active_time = MAX(p_local - p_timing.delay, 0.0);
				r.has_progress = true;
			}
			break;
		case EffectResult::ACTIVE:
			r.active_time = p_local - p_timing.delay;
			r.has_progress = true;
			break;
		case EffectResult::AFTER:
			if (p_timing.fill == 1 || p_timing.fill == 3) {
				r.active_time = MAX(MIN(p_local - p_timing.delay, active_duration), 0.0);
				r.has_progress = true;
			}
			break;
		default:
			break;
	}
	if (!r.has_progress) {
		return r;
	}
	if (p_timing.duration == 0.0) {
		r.overall_progress = r.phase == EffectResult::BEFORE ? 0.0 : p_timing.iterations;
	} else {
		r.overall_progress = r.active_time / p_timing.duration;
	}
	r.overall_progress += p_timing.iteration_start;
	double simple = 0.0;
	if (Math::is_inf(r.overall_progress)) {
		simple = Math::fmod(p_timing.iteration_start, 1.0);
	} else {
		simple = Math::fmod(r.overall_progress, 1.0);
	}
	if (simple < 0.0) {
		simple += 1.0;
	}
	if (simple == 0.0 && (r.phase == EffectResult::ACTIVE || r.phase == EffectResult::AFTER) && r.active_time == active_duration && p_timing.iterations != 0.0) {
		simple = 1.0;
	}
	if (r.phase == EffectResult::AFTER && Math::is_inf(p_timing.iterations)) {
		r.current_iteration = INFINITY;
	} else if (simple == 1.0) {
		r.current_iteration = Math::floor(r.overall_progress) - 1.0;
	} else {
		r.current_iteration = Math::floor(r.overall_progress);
	}
	bool reverse = false;
	switch (p_timing.direction) {
		case 1:
			reverse = true;
			break;
		case 2:
		case 3: {
			double d = Math::is_inf(r.current_iteration) ? 0.0 : r.current_iteration;
			if (p_timing.direction == 3) {
				d += 1.0;
			}
			reverse = Math::fmod(d, 2.0) == 1.0;
		} break;
		default:
			break;
	}
	r.directed_progress = reverse ? 1.0 - simple : simple;
	r.progress = css_easing_eval(p_timing.easing, (float)r.directed_progress);
	return r;
}

// ---- Compositing (Web Animations 1 section 5.4.4) ----

namespace {

Length script_add_lengths(const Length &p_a, const Length &p_b) {
	if (p_a.kind != Length::FIXED || p_b.kind != Length::FIXED) {
		return p_b;
	}
	Length l;
	if (p_a.calc.is_null() && p_b.calc.is_null()) {
		l.px = p_a.px + p_b.px;
		l.percent = p_a.percent + p_b.percent;
		return l;
	}
	auto node = [](const Length &p_l) {
		return p_l.calc.is_valid() ? Ref<CalcNode>(Object::cast_to<CalcNode>(p_l.calc.ptr())) : CalcNode::make_leaf(p_l.px, p_l.percent);
	};
	Ref<CalcNode> sum;
	sum.instantiate();
	sum->op = CalcNode::OP_SUM;
	sum->args.push_back(node(p_a));
	sum->args.push_back(node(p_b));
	l.calc = sum;
	return l;
}

} // namespace

bool css_composite_property(CssProp p_prop, const ComputedStyle &p_under, const ComputedStyle &p_value, bool p_accumulate, ComputedStyle &r_out) {
	if (p_prop >= CSS_PROP_LONGHAND_COUNT) {
		return false;
	}
	ComputedStyle &under = const_cast<ComputedStyle &>(p_under);
	ComputedStyle &value = const_cast<ComputedStyle &>(p_value);
	switch (css_property_table[p_prop].anim) {
		case CSS_ANIM_LENGTH:
		case CSS_ANIM_NUMBER: {
			if (Length *lu = css_length_field(p_prop, under)) {
				if (Length *lv = css_length_field(p_prop, value)) {
					*css_length_field(p_prop, r_out) = script_add_lengths(*lu, *lv);
					return true;
				}
			}
			if (float *fu = css_float_field(p_prop, under)) {
				float v = *fu + *css_float_field(p_prop, value);
				if (p_prop == CSS_PROP_OPACITY) {
					v = CLAMP(v, 0.0f, 1.0f);
				}
				*css_float_field(p_prop, r_out) = v;
				return true;
			}
			break;
		}
		case CSS_ANIM_COLOR: {
			if (Color *cu = css_color_field(p_prop, under)) {
				const Color &cv = *css_color_field(p_prop, value);
				const float a = CLAMP(cu->a + cv.a, 0.0f, 1.0f);
				if (a <= 0.0f) {
					*css_color_field(p_prop, r_out) = Color(0, 0, 0, 0);
				} else {
					*css_color_field(p_prop, r_out) = Color(
							CLAMP((cu->r * cu->a + cv.r * cv.a) / a, 0.0f, 1.0f),
							CLAMP((cu->g * cu->a + cv.g * cv.a) / a, 0.0f, 1.0f),
							CLAMP((cu->b * cu->a + cv.b * cv.a) / a, 0.0f, 1.0f), a);
				}
				return true;
			}
			break;
		}
		case CSS_ANIM_TRANSFORM: {
			// Both lists apply one after the other; accumulate matches the functions up when the lists line up.
			Vector<TransformFunction> list = p_under.transform;
			if (p_accumulate && p_under.transform.size() == p_value.transform.size()) {
				bool same = true;
				for (int i = 0; i < list.size(); i++) {
					same = same && list[i].kind == p_value.transform[i].kind && list[i].kind != TransformFunction::MATRIX;
				}
				if (same) {
					for (int i = 0; i < list.size(); i++) {
						TransformFunction &f = list.write[i];
						const TransformFunction &g = p_value.transform[i];
						if (f.kind == TransformFunction::TRANSLATE) {
							f.args[0] = script_add_lengths(f.args[0], g.args[0]);
							f.args[1] = script_add_lengths(f.args[1], g.args[1]);
						} else if (f.kind == TransformFunction::SCALE) {
							f.args[0].px = f.args[0].px + g.args[0].px - 1.0f;
							f.args[1].px = f.args[1].px + g.args[1].px - 1.0f;
						} else {
							f.args[0].px += g.args[0].px;
							f.args[1].px += g.args[1].px;
						}
					}
					r_out.transform = list;
					return true;
				}
			}
			for (const TransformFunction &f : p_value.transform) {
				list.push_back(f);
			}
			r_out.transform = list;
			return true;
		}
		case CSS_ANIM_FILTER: {
			const bool backdrop = p_prop == CSS_PROP_BACKDROP_FILTER;
			Vector<FilterFunction> list = backdrop ? p_under.effects().backdrop_filter : p_under.effects().filter;
			for (const FilterFunction &f : (backdrop ? p_value.effects().backdrop_filter : p_value.effects().filter)) {
				list.push_back(f);
			}
			r_out.set_rare(backdrop ? &effects_record::backdrop_filter : &effects_record::filter, list);
			return true;
		}
		case CSS_ANIM_SHADOW: {
			const bool box = p_prop == CSS_PROP_BOX_SHADOW;
			Vector<Shadow> list = box ? p_under.box_shadow : p_under.inherited_text().text_shadow;
			for (const Shadow &s : (box ? p_value.box_shadow : p_value.inherited_text().text_shadow)) {
				list.push_back(s);
			}
			if (box) {
				r_out.box_shadow = list;
			} else {
				r_out.set_rare(&inherited_text_record::text_shadow, list);
			}
			return true;
		}
		case CSS_ANIM_FONT_WEIGHT:
			r_out.font_weight = CLAMP(p_under.font_weight + p_value.font_weight, 1, 1000);
			return true;
		case CSS_ANIM_INTEGER:
			if (p_prop == CSS_PROP_Z_INDEX) {
				if (p_under.z_index_auto || p_value.z_index_auto) {
					break;
				}
				r_out.z_index = p_under.z_index + p_value.z_index;
				return true;
			}
			r_out.order = p_under.order + p_value.order;
			return true;
		case CSS_ANIM_RADIUS: {
			const int i = p_prop - CSS_PROP_BORDER_TOP_LEFT_RADIUS;
			if (i < 0 || i > 3) {
				break;
			}
			r_out.border_radius[i].horizontal = script_add_lengths(p_under.border_radius[i].horizontal, p_value.border_radius[i].horizontal);
			r_out.border_radius[i].vertical = script_add_lengths(p_under.border_radius[i].vertical, p_value.border_radius[i].vertical);
			return true;
		}
		default:
			break;
	}
	css_copy_property(p_prop, p_value, r_out); // anything that does not add: the value replaces
	return false;
}

// ---- Parsing what script gave ----

namespace {

bool script_parse_direction(const String &p_text, uint8_t &r_out) {
	if (p_text == "normal") {
		r_out = 0;
	} else if (p_text == "reverse") {
		r_out = 1;
	} else if (p_text == "alternate") {
		r_out = 2;
	} else if (p_text == "alternate-reverse") {
		r_out = 3;
	} else {
		return false;
	}
	return true;
}

String script_direction_name(uint8_t p_value) {
	static const char *names[4] = { "normal", "reverse", "alternate", "alternate-reverse" };
	return names[p_value & 3];
}

bool script_parse_fill(const String &p_text, uint8_t &r_out) {
	if (p_text == "none" || p_text == "auto") {
		r_out = 0;
	} else if (p_text == "forwards") {
		r_out = 1;
	} else if (p_text == "backwards") {
		r_out = 2;
	} else if (p_text == "both") {
		r_out = 3;
	} else {
		return false;
	}
	return true;
}

String script_fill_name(uint8_t p_value) {
	static const char *names[4] = { "none", "forwards", "backwards", "both" };
	return names[p_value & 3];
}

int8_t script_parse_composite(const String &p_text) {
	if (p_text.is_empty() || p_text == "auto") {
		return -1;
	}
	if (p_text == "replace") {
		return 0;
	}
	if (p_text == "add") {
		return 1;
	}
	if (p_text == "accumulate") {
		return 2;
	}
	return -2;
}

String script_composite_name(int8_t p_value) {
	static const char *names[3] = { "replace", "add", "accumulate" };
	return p_value < 0 ? String("auto") : String(names[p_value % 3]);
}

void script_trim_tokens(CssTokenList &r_tokens) {
	while (!r_tokens.is_empty() && (r_tokens[r_tokens.size() - 1].type == CSS_TOKEN_EOF || r_tokens[r_tokens.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
		r_tokens.remove_at(r_tokens.size() - 1);
	}
	while (!r_tokens.is_empty() && r_tokens[0].type == CSS_TOKEN_WHITESPACE) {
		r_tokens.remove_at(0);
	}
}

bool parse_easing_text(const String &p_text, EasingFunction &r_out) {
	r_out = EasingFunction();
	r_out.kind = EasingFunction::LINEAR;
	if (p_text.strip_edges().is_empty()) {
		return true;
	}
	CssTokenList toks;
	css_tokenize(p_text, toks);
	script_trim_tokens(toks);
	ComputedStyle dummy;
	StyleContext ctx;
	ctx.style = &dummy;
	TokenReader reader(toks);
	if (!css_parse_easing(reader, ctx, r_out)) {
		return false;
	}
	return reader.at_end();
}

// The timing script gave, as an effect timing. Returns the error text, "" when it is fine.
String timing_from_spec(const AnimationTimingSpec &p_spec, EffectTiming &r_timing, int8_t &r_composite) {
	r_timing.delay = p_spec.delay / 1000.0;
	r_timing.end_delay = p_spec.end_delay / 1000.0;
	if (!Math::is_finite(p_spec.delay) || !Math::is_finite(p_spec.end_delay)) {
		return "TypeError: delay and endDelay must be finite numbers.";
	}
	if (Math::is_nan(p_spec.iteration_start) || p_spec.iteration_start < 0.0 || Math::is_inf(p_spec.iteration_start)) {
		return "TypeError: iterationStart must be a non-negative finite number.";
	}
	r_timing.iteration_start = p_spec.iteration_start;
	if (Math::is_nan(p_spec.iterations) || p_spec.iterations < 0.0) {
		return "TypeError: iterations must be non-negative.";
	}
	r_timing.iterations = p_spec.iterations;
	if (Math::is_nan(p_spec.duration)) {
		return "TypeError: duration must be a non-negative number or auto.";
	}
	r_timing.duration = p_spec.duration < 0.0 ? 0.0 : p_spec.duration / 1000.0;
	if (!script_parse_direction(p_spec.direction, r_timing.direction)) {
		return "TypeError: direction must be normal, reverse, alternate or alternate-reverse.";
	}
	if (!script_parse_fill(p_spec.fill, r_timing.fill)) {
		return "TypeError: fill must be none, forwards, backwards, both or auto.";
	}
	if (!parse_easing_text(p_spec.easing, r_timing.easing)) {
		return "TypeError: easing is not a valid CSS easing function.";
	}
	r_composite = script_parse_composite(p_spec.composite);
	if (r_composite < -1) {
		return "TypeError: composite must be replace, add or accumulate.";
	}
	if (r_composite < 0) {
		r_composite = 0;
	}
	return String();
}

// Keyframes: offsets checked and filled in (Web Animations 1 "compute missing offsets"), values tokenised, invalid ones dropped.
String keyframes_from_spec(const Vector<AnimationKeyframeSpec> &p_specs, Vector<ScriptKeyframe> &r_out) {
	r_out.clear();
	double last = 0.0;
	for (const AnimationKeyframeSpec &spec : p_specs) {
		ScriptKeyframe k;
		if (spec.offset >= 0.0 || Math::is_nan(spec.offset)) {
			if (Math::is_nan(spec.offset) || spec.offset > 1.0) {
				return "TypeError: A keyframe offset must be between 0 and 1.";
			}
			if (spec.offset < last) {
				return "TypeError: Keyframe offsets must be in ascending order.";
			}
			k.offset = spec.offset;
			k.offset_given = true;
			k.offset_user = true;
			last = spec.offset;
		}
		if (!parse_easing_text(spec.easing, k.easing)) {
			return "TypeError: A keyframe easing is not a valid CSS easing function.";
		}
		k.easing_text = spec.easing;
		k.composite = script_parse_composite(spec.composite);
		if (k.composite < -1) {
			return "TypeError: A keyframe composite must be replace, add, accumulate or auto.";
		}
		for (const Pair<StringName, String> &prop : spec.properties) {
			CssTokenList toks;
			css_tokenize(prop.second, toks);
			script_trim_tokens(toks);
			if (toks.is_empty() || !css_declaration_is_valid(prop.first, toks)) {
				continue; // a value the property does not take is left out, as the browsers do
			}
			CssDeclaration d;
			d.name = prop.first;
			d.value = toks;
			k.decls.push_back(d);
		}
		r_out.push_back(k);
	}
	const int n = r_out.size();
	if (n == 0) {
		return String();
	}
	if (n == 1 && !r_out[0].offset_given) {
		r_out.write[0].offset = 1.0; // a lone keyframe is the end of the animation
		return String();
	}
	if (!r_out[0].offset_given) {
		r_out.write[0].offset = 0.0;
		r_out.write[0].offset_given = true;
	}
	if (!r_out[n - 1].offset_given) {
		r_out.write[n - 1].offset = 1.0;
		r_out.write[n - 1].offset_given = true;
	}
	int i = 0;
	while (i < n) {
		if (r_out[i].offset_given) {
			i++;
			continue;
		}
		const int start = i - 1;
		int end = i;
		while (!r_out[end].offset_given) {
			end++;
		}
		const double a = r_out[start].offset;
		const double b = r_out[end].offset;
		for (int j = start + 1; j < end; j++) {
			r_out.write[j].offset = a + (b - a) * (j - start) / (double)(end - start);
		}
		i = end + 1;
	}
	return String();
}

Vector<AnimationKeyframeSpec> keyframes_to_spec(const Vector<ScriptKeyframe> &p_keyframes) {
	Vector<AnimationKeyframeSpec> out;
	for (const ScriptKeyframe &k : p_keyframes) {
		AnimationKeyframeSpec spec;
		spec.offset = k.offset_user ? k.offset : -1.0;
		spec.computed_offset = k.offset;
		spec.easing = k.easing_text.is_empty() ? String("linear") : css_serialize_easing(k.easing);
		spec.composite = script_composite_name(k.composite);
		for (const CssDeclaration &d : k.decls) {
			spec.properties.push_back(Pair<StringName, String>(d.name, css_serialize_tokens(d.value)));
		}
		out.push_back(spec);
	}
	return out;
}

// What an animation of any kind looks like to the commands: its clock, its effect timing and its idle state.
struct AnimTarget {
	AnimationHandle::Kind kind = AnimationHandle::SCRIPT;
	bool found = false;
	ElementAnim *ea = nullptr;
	ScriptAnimation *sa = nullptr;
	RunningAnimation *ra = nullptr;
	RunningTransition *rt = nullptr;
	AnimClock *clock = nullptr;
	EffectTiming timing;
};

AnimTarget script_find_target(HashMap<NodeId, ElementAnim> &p_anims, NodeId p_node, uint32_t p_uid) {
	AnimTarget t;
	ElementAnim *ea = p_anims.getptr(p_node);
	if (!ea) {
		return t;
	}
	ea->settled = false; // whatever the caller does to the animation, the next tick looks at it
	t.ea = ea;
	for (RunningTransition &rt : ea->transitions) {
		if (rt.uid == p_uid && !rt.finished) {
			t.found = true;
			t.kind = AnimationHandle::CSS_TRANSITION;
			t.rt = &rt;
			t.clock = &rt.clock;
			t.timing.delay = rt.delay;
			t.timing.duration = rt.duration;
			t.timing.fill = 3;
			t.timing.easing = rt.easing;
			return t;
		}
	}
	for (RunningAnimation &ra : ea->animations) {
		if (ra.uid == p_uid) {
			t.found = true;
			t.kind = AnimationHandle::CSS_ANIMATION;
			t.ra = &ra;
			t.clock = &ra.clock;
			t.timing.delay = ra.def.delay;
			t.timing.duration = ra.def.duration;
			t.timing.iterations = ra.def.iteration_count;
			t.timing.direction = ra.def.direction;
			t.timing.fill = ra.def.fill_mode;
			t.timing.easing = EasingFunction();
			t.timing.easing.kind = EasingFunction::LINEAR;
			return t;
		}
	}
	for (ScriptAnimation &sa : ea->scripts) {
		if (sa.uid == p_uid) {
			t.found = true;
			t.kind = AnimationHandle::SCRIPT;
			t.sa = &sa;
			t.clock = &sa.clock;
			t.timing = sa.timing;
			return t;
		}
	}
	return t;
}

bool target_idle(const AnimTarget &p_t) {
	return p_t.sa ? p_t.sa->idle : (p_t.ra ? p_t.ra->cancelled : false);
}

bool target_pending(const AnimTarget &p_t) {
	return p_t.sa ? (p_t.sa->pending || p_t.sa->pending_pause) : false;
}

// The current time (seconds), held at the end of the effect once it has played out.
double target_current(const AnimTarget &p_t, double p_now) {
	double local = p_t.clock->elapsed(p_now);
	if (!p_t.clock->paused) {
		const double end = p_t.timing.end_time();
		if (p_t.clock->rate > 0.0 && !Math::is_inf(end) && local > end) {
			local = end;
		} else if (p_t.clock->rate < 0.0 && local < 0.0) {
			local = 0.0;
		}
	}
	return local;
}

bool target_finished(const AnimTarget &p_t, double p_now) {
	if (target_idle(p_t)) {
		return false;
	}
	const double local = p_t.clock->elapsed(p_now);
	if (p_t.clock->rate > 0.0) {
		const double end = p_t.timing.end_time();
		return !Math::is_inf(end) && local >= end;
	}
	if (p_t.clock->rate < 0.0) {
		return local <= 0.0;
	}
	return false;
}

} // namespace

// ---- Creating ----

uint32_t StyleEngine::create_script_animation(Dom &p_dom, NodeId p_node, const Vector<AnimationKeyframeSpec> &p_keyframes, const AnimationTimingSpec &p_timing, const String &p_id, String &r_error) {
	Impl &I = *impl;
	r_error = String();
	if (!p_dom.is_alive(p_node) || p_dom.get(p_node).type != NODE_ELEMENT) {
		r_error = "InvalidStateError: the element is gone.";
		return 0;
	}
	ScriptAnimation sa;
	r_error = timing_from_spec(p_timing, sa.timing, sa.composite);
	if (!r_error.is_empty()) {
		return 0;
	}
	r_error = keyframes_from_spec(p_keyframes, sa.source);
	if (!r_error.is_empty()) {
		return 0;
	}
	sa.uid = I.next_uid++;
	sa.order = I.next_script_order++;
	sa.id = p_id;
	sa.idle = false;
	sa.pending = true; // the start time comes with the next frame
	sa.clock.paused = true;
	sa.clock.anchor = I.now;
	sa.ra.def.easing = EasingFunction();
	sa.ra.def.easing.kind = EasingFunction::LINEAR;
	I.forget_destroyed(p_dom);
	ElementAnim &ea = I.anims[p_node];
	ea.settled = false;
	ea.had_scripts = true;
	ea.scripts.push_back(sa);
	p_dom.mark_dirty(p_node, DIRTY_STYLE);
	return sa.uid;
}

// ---- Applying ----

void StyleEngine::Impl::script_rebuild_keyframes(const Dom &p_dom, NodeId p_node, const ComputedStyle &p_base, const ComputedStyle *p_parent, ElementAnim &r_anim) {
	for (ScriptAnimation &sa : r_anim.scripts) {
		if (!sa.keyframes_dirty && !html_ui_animation_legacy_for_test() && sa.ra.context_free && !sa.ra.keyframes.is_empty()) {
			continue; // made from declarations that read nothing of the element: its style changing leaves them as they are (task 686)
		}
		sa.ra.keyframes.clear();
		sa.ra.props.clear();
		sa.ra.custom_props.clear();
		sa.ra.forget_tracks();
		bool context_free = true;
		for (const ScriptKeyframe &k : sa.source) {
			KeyframeStyle ks;
			ks.offset = (float)k.offset;
			anim_build_keyframe(p_dom, p_node, p_base, p_parent, k.decls, sa.ra, ks);
			ks.easing = k.easing;
			ks.has_easing = true;
			ks.composite = k.composite;
			sa.ra.keyframes.push_back(ks);
			context_free = context_free && keyframe_declarations_context_free(k.decls);
		}
		for (uint16_t prop : sa.ra.props) {
			context_free = context_free && prop < CSS_PROP_LONGHAND_COUNT && css_property_animates_in_place((CssProp)prop);
		}
		sa.ra.context_free = context_free;
		sa.keyframes_dirty = false;
	}
}

void StyleEngine::Impl::script_update_finished(NodeId p_node, ElementAnim &r_anim) {
	for (ScriptAnimation &sa : r_anim.scripts) {
		if (sa.idle || sa.removed) {
			continue;
		}
		const double local = sa.clock.elapsed(now);
		bool finished = false;
		if (!sa.pending) {
			if (sa.clock.rate > 0.0) {
				const double end = sa.timing.end_time();
				finished = !Math::is_inf(end) && local >= end;
			} else if (sa.clock.rate < 0.0) {
				finished = local <= 0.0;
			}
		}
		if (finished && !sa.finish_sent) {
			sa.finish_sent = true;
			StyleEvent ev;
			ev.node = p_node;
			ev.type = SNAME("finish");
			ev.uid = sa.uid;
			anim_events.push_back(ev);
		} else if (!finished) {
			sa.finish_sent = false;
		}
	}
}

void StyleEngine::Impl::script_apply(NodeId p_node, ElementAnim &r_anim, ComputedStyle &r_out, bool p_in_place) {
	script_update_finished(p_node, r_anim);
	for (ScriptAnimation &sa : r_anim.scripts) {
		if (sa.idle || sa.removed) {
			continue;
		}
		const double local = sa.clock.elapsed(now);
		const EffectResult er = css_effect_compute(sa.timing, true, local, sa.clock.rate < 0.0);
		if (!er.has_progress || sa.ra.keyframes.is_empty()) {
			continue;
		}
		anim_sample_keyframes(sa.ra, r_anim, r_out, er.progress, true, sa.composite, p_in_place);
	}
}

void StyleEngine::Impl::script_tick(ElementAnim &r_anim) {
	for (ScriptAnimation &sa : r_anim.scripts) {
		sa.pending_pause = false;
		if (sa.pending) {
			sa.pending = false;
			sa.clock.resume(now);
		}
	}
}

bool StyleEngine::Impl::script_running(const ElementAnim &p_anim) const {
	for (const ScriptAnimation &sa : p_anim.scripts) {
		if (sa.idle || sa.removed) {
			continue;
		}
		if (sa.pending || sa.pending_pause) {
			return true;
		}
		if (!sa.clock.paused && sa.clock.rate != 0.0 && !sa.finish_sent) {
			return true;
		}
	}
	return false;
}

void StyleEngine::Impl::script_cleanup(NodeId p_node, ElementAnim &r_anim) {
	// Replacing (Web Animations 1 section 5.5): a finished animation whose effect later finished animations cover completely
	// is dropped from the effect stack, so a script that keeps animating with fill: forwards does not pile them up.
	for (int i = 0; i < r_anim.scripts.size(); i++) {
		ScriptAnimation &sa = r_anim.scripts.write[i];
		if (sa.removed || sa.idle || sa.persisted || !sa.finish_sent || sa.pending) {
			continue;
		}
		const EffectResult er = css_effect_compute(sa.timing, true, sa.clock.elapsed(now), sa.clock.rate < 0.0);
		if (!er.has_progress) {
			continue; // not filling: nothing holds the property, nothing to replace
		}
		for (int j = i + 1; j < r_anim.scripts.size() && !sa.removed; j++) {
			const ScriptAnimation &sb = r_anim.scripts[j];
			if (sb.idle || sb.removed || !sb.finish_sent || sb.pending || sb.composite != 0) {
				continue;
			}
			const EffectResult eb = css_effect_compute(sb.timing, true, sb.clock.elapsed(now), sb.clock.rate < 0.0);
			if (!eb.has_progress) {
				continue;
			}
			bool replaces = true;
			for (const ScriptKeyframe &k : sb.source) {
				if (k.composite > 0) {
					replaces = false;
				}
			}
			for (uint16_t prop : sa.ra.props) {
				replaces = replaces && sb.ra.props.has(prop);
			}
			for (const StringName &c : sa.ra.custom_props) {
				replaces = replaces && sb.ra.custom_props.has(c);
			}
			if (replaces && !sa.ra.props.is_empty()) {
				sa.removed = true;
				StyleEvent ev;
				ev.node = p_node;
				ev.type = SNAME("remove");
				ev.uid = sa.uid;
				anim_events.push_back(ev);
			}
		}
	}
	for (int i = r_anim.scripts.size() - 1; i >= 0; i--) {
		const ScriptAnimation &sa = r_anim.scripts[i];
		if (sa.handles > 0) {
			continue;
		}
		bool drop = sa.removed || sa.idle;
		if (!drop && sa.finish_sent && !sa.persisted) {
			const EffectResult er = css_effect_compute(sa.timing, true, sa.clock.elapsed(now), sa.clock.rate < 0.0);
			drop = !er.has_progress;
		}
		if (drop) {
			r_anim.scripts.remove_at(i);
		}
	}
}

// ---- Reading ----

uint32_t StyleEngine::get_script_animation_count() const {
	uint32_t n = 0;
	for (const KeyValue<NodeId, ElementAnim> &kv : impl->anims) {
		n += kv.value.scripts.size();
	}
	return n;
}

Vector<StyleEvent> StyleEngine::take_animation_events() {
	Vector<StyleEvent> e = impl->anim_events;
	impl->anim_events.clear();
	return e;
}

double StyleEngine::get_timeline_time() const {
	return impl->now * 1000.0;
}

bool StyleEngine::get_animation_info(NodeId p_node, uint32_t p_uid, AnimationInfo &r_info) const {
	Impl &I = *impl;
	AnimTarget t = script_find_target(I.anims, p_node, p_uid);
	if (!t.found) {
		return false;
	}
	r_info = AnimationInfo();
	r_info.kind = t.kind;
	const bool idle = target_idle(t);
	r_info.pending = target_pending(t);
	if (t.sa) {
		r_info.id = t.sa->id;
		r_info.replace_state = t.sa->removed ? "removed" : (t.sa->persisted ? "persisted" : "active");
	} else if (t.ra) {
		r_info.name = t.ra->name;
	} else if (t.rt) {
		r_info.name = t.rt->prop == CSS_PROP_CUSTOM ? t.rt->custom : StringName(css_property_table[t.rt->prop].name);
	}
	if (idle) {
		r_info.play_state = "idle";
	} else if (t.clock->paused && !(t.sa && t.sa->pending)) {
		r_info.play_state = "paused";
	} else if (target_finished(t, I.now)) {
		r_info.play_state = "finished";
	} else {
		r_info.play_state = "running";
	}
	r_info.playback_rate = t.clock->rate;
	if (!idle) {
		r_info.has_current_time = true;
		r_info.current_time = target_current(t, I.now) * 1000.0;
		if ((!t.clock->paused || (t.sa && t.sa->pending_pause)) && t.clock->rate != 0.0) {
			r_info.has_start_time = true;
			r_info.start_time = (t.clock->anchor - t.clock->local / t.clock->rate) * 1000.0;
		}
	}
	AnimationTimingSpec &ts = r_info.timing;
	ts.delay = t.timing.delay * 1000.0;
	ts.end_delay = t.timing.end_delay * 1000.0;
	ts.iteration_start = t.timing.iteration_start;
	ts.iterations = t.timing.iterations;
	ts.duration = t.timing.duration * 1000.0;
	ts.direction = script_direction_name(t.timing.direction);
	ts.fill = t.rt ? String("backwards") : script_fill_name(t.timing.fill);
	if (t.sa && t.sa->timing.fill == 0) {
		ts.fill = "auto";
	}
	ts.easing = css_serialize_easing(t.timing.easing);
	ts.composite = t.sa ? script_composite_name(t.sa->composite) : String("replace");
	r_info.end_time = t.timing.end_time() * 1000.0;
	r_info.active_duration = t.timing.active_duration() * 1000.0;
	if (!idle) {
		const EffectResult er = css_effect_compute(t.timing, true, t.clock->elapsed(I.now), t.clock->rate < 0.0);
		r_info.has_progress = er.has_progress;
		r_info.progress = er.progress;
		r_info.current_iteration = er.current_iteration;
		r_info.in_effect = er.has_progress;
	}
	return true;
}

Vector<AnimationHandle> StyleEngine::get_animations(const Dom &p_dom, NodeId p_node, bool p_subtree) const {
	Impl &I = *impl;
	Vector<AnimationHandle> out;
	LocalVector<NodeId> nodes;
	if (p_node == INVALID_NODE) {
		// Document order: the animations of the earlier elements come first.
		LocalVector<NodeId> stack;
		stack.push_back(p_dom.get_document());
		while (!stack.is_empty()) {
			const NodeId n = stack[stack.size() - 1];
			stack.remove_at(stack.size() - 1);
			if (!p_dom.is_alive(n)) {
				continue;
			}
			if (I.anims.has(n)) {
				nodes.push_back(n);
			}
			LocalVector<NodeId> kids;
			for (NodeId c = p_dom.get(n).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
				kids.push_back(c);
			}
			for (int i = kids.size() - 1; i >= 0; i--) {
				stack.push_back(kids[i]);
			}
		}
	} else if (p_dom.is_alive(p_node)) {
		LocalVector<NodeId> stack;
		stack.push_back(p_node);
		while (!stack.is_empty()) {
			const NodeId n = stack[stack.size() - 1];
			stack.remove_at(stack.size() - 1);
			if (I.anims.has(n)) {
				nodes.push_back(n);
			}
			if (!p_subtree) {
				break;
			}
			LocalVector<NodeId> kids;
			for (NodeId c = p_dom.get(n).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
				kids.push_back(c);
			}
			for (int i = kids.size() - 1; i >= 0; i--) {
				stack.push_back(kids[i]);
			}
		}
	}
	for (NodeId n : nodes) {
		ElementAnim *ea = I.anims.getptr(n);
		if (!ea) {
			continue;
		}
		ea->settled = false;
		auto relevant = [&](const AnimTarget &t) {
			if (target_idle(t)) {
				return false;
			}
			if (t.sa && t.sa->removed) {
				return false;
			}
			if (!target_finished(t, I.now)) {
				return true;
			}
			return css_effect_compute(t.timing, true, t.clock->elapsed(I.now), t.clock->rate < 0.0).has_progress;
		};
		for (const RunningTransition &rt : ea->transitions) {
			if (!rt.finished) {
				AnimationHandle h;
				h.node = n;
				h.uid = rt.uid;
				h.kind = AnimationHandle::CSS_TRANSITION;
				out.push_back(h);
			}
		}
		for (const RunningAnimation &ra : ea->animations) {
			AnimTarget t = script_find_target(I.anims, n, ra.uid);
			if (t.found && relevant(t)) {
				AnimationHandle h;
				h.node = n;
				h.uid = ra.uid;
				h.kind = AnimationHandle::CSS_ANIMATION;
				out.push_back(h);
			}
		}
		for (const ScriptAnimation &sa : ea->scripts) {
			AnimTarget t = script_find_target(I.anims, n, sa.uid);
			if (t.found && relevant(t)) {
				AnimationHandle h;
				h.node = n;
				h.uid = sa.uid;
				h.kind = AnimationHandle::SCRIPT;
				out.push_back(h);
			}
		}
	}
	return out;
}

Vector<AnimationKeyframeSpec> StyleEngine::get_animation_keyframes(NodeId p_node, uint32_t p_uid) const {
	AnimTarget t = script_find_target(impl->anims, p_node, p_uid);
	if (!t.found || !t.sa) {
		return Vector<AnimationKeyframeSpec>();
	}
	return keyframes_to_spec(t.sa->source);
}

Vector<StringName> StyleEngine::get_animation_properties(NodeId p_node, uint32_t p_uid) const {
	Vector<StringName> out;
	AnimTarget t = script_find_target(impl->anims, p_node, p_uid);
	if (!t.found) {
		return out;
	}
	if (t.sa && t.sa->keyframes_dirty) {
		// Hidden descendants may never have had keyframes rebuilt by update(): read the animated properties from the source keyframes.
		for (const ScriptKeyframe &k : t.sa->source) {
			for (const CssDeclaration &d : k.decls) {
				if (String(d.name).begins_with("--")) {
					if (!out.has(d.name)) {
						out.push_back(d.name);
					}
					continue;
				}
				const CssProp dp = css_property_from_name(d.name);
				if (dp == CSS_PROP_INVALID) {
					continue;
				}
				if (css_is_shorthand(dp)) {
					const CssPropertyInfo &info = css_property_table[dp];
					for (int i = 0; i < info.longhand_count; i++) {
						const uint16_t pr = css_shorthand_longhands[info.longhand_start + i];
						if (pr < CSS_PROP_LONGHAND_COUNT && css_property_table[pr].anim != CSS_ANIM_NONE) {
							const StringName pname(css_property_table[pr].name);
							if (!out.has(pname)) {
								out.push_back(pname);
							}
						}
					}
				} else if (dp < CSS_PROP_LONGHAND_COUNT && css_property_table[dp].anim != CSS_ANIM_NONE) {
					const StringName pname(css_property_table[dp].name);
					if (!out.has(pname)) {
						out.push_back(pname);
					}
				}
			}
		}
		return out;
	}
	const RunningAnimation *ra = t.sa ? &t.sa->ra : t.ra;
	if (ra) {
		for (uint16_t p : ra->props) {
			out.push_back(StringName(css_property_table[p].name));
		}
		for (const StringName &c : ra->custom_props) {
			out.push_back(c);
		}
	} else if (t.rt) {
		out.push_back(t.rt->prop == CSS_PROP_CUSTOM ? t.rt->custom : StringName(css_property_table[t.rt->prop].name));
	}
	return out;
}

// ---- Changing ----

String StyleEngine::set_animation_timing(NodeId p_node, uint32_t p_uid, const AnimationTimingSpec &p_timing) {
	AnimTarget t = script_find_target(impl->anims, p_node, p_uid);
	if (!t.found) {
		return "InvalidStateError: the animation is gone.";
	}
	if (!t.sa) {
		return "NotSupportedError: the timing of a CSS animation or transition follows its style.";
	}
	EffectTiming timing;
	int8_t composite = 0;
	const String err = timing_from_spec(p_timing, timing, composite);
	if (!err.is_empty()) {
		return err;
	}
	t.sa->timing = timing;
	t.sa->composite = composite;
	t.sa->finish_sent = false;
	return String();
}

String StyleEngine::set_animation_id(NodeId p_node, uint32_t p_uid, const String &p_id) {
	AnimTarget t = script_find_target(impl->anims, p_node, p_uid);
	if (!t.found || !t.sa) {
		return "InvalidStateError: only an animation made from script has an id of its own.";
	}
	t.sa->id = p_id;
	return String();
}

String StyleEngine::set_animation_keyframes(Dom &p_dom, NodeId p_node, uint32_t p_uid, const Vector<AnimationKeyframeSpec> &p_keyframes) {
	AnimTarget t = script_find_target(impl->anims, p_node, p_uid);
	if (!t.found || !t.sa) {
		return "InvalidStateError: only the keyframes of an animation made from script can change.";
	}
	Vector<ScriptKeyframe> kfs;
	const String err = keyframes_from_spec(p_keyframes, kfs);
	if (!err.is_empty()) {
		return err;
	}
	t.sa->source = kfs;
	t.sa->keyframes_dirty = true;
	p_dom.mark_dirty(p_node, DIRTY_STYLE);
	return String();
}

String StyleEngine::animation_command(Dom &p_dom, NodeId p_node, uint32_t p_uid, AnimationCommand p_command, double p_value) {
	Impl &I = *impl;
	AnimTarget t = script_find_target(I.anims, p_node, p_uid);
	if (!t.found) {
		return (p_command == ANIM_RETAIN || p_command == ANIM_RELEASE) ? String() : String("InvalidStateError: the animation is not running any more.");
	}
	const double now = I.now;
	AnimClock &clock = *t.clock;
	const double end = t.timing.end_time();
	auto set_idle = [&](bool p_idle) {
		if (t.sa) {
			t.sa->idle = p_idle;
		} else if (t.ra) {
			t.ra->cancelled = p_idle;
			if (!p_idle) {
				t.ra->ended = false;
			}
		}
	};
	auto reset_finish = [&]() {
		if (t.sa) {
			t.sa->finish_sent = false;
		} else if (t.ra) {
			t.ra->finish_sent = false;
			t.ra->ended = false;
		}
	};
	auto play = [&](bool p_rewind) -> String {
		const bool idle = target_idle(t);
		double cur = idle ? 0.0 : target_current(t, now);
		bool seek = false;
		if (clock.rate > 0.0 && p_rewind && (idle || cur < 0.0 || cur >= end)) {
			cur = 0.0;
			seek = true;
		} else if (clock.rate < 0.0 && p_rewind && (idle || cur <= 0.0 || cur > end)) {
			if (Math::is_inf(end)) {
				return "InvalidStateError: cannot play in reverse an animation with an infinite duration.";
			}
			cur = end;
			seek = true;
		} else if (clock.rate == 0.0 && idle) {
			cur = 0.0;
			seek = true;
		}
		if (t.rt && t.rt->finished) {
			return "InvalidStateError: the transition is over.";
		}
		if (seek || clock.paused || idle) {
			clock.seek(now, cur);
			clock.paused = true;
			if (t.sa) {
				t.sa->pending = true;
			} else {
				clock.resume(now); // CSS animations have no frame to wait for
			}
			reset_finish();
		}
		set_idle(false);
		return String();
	};
	switch (p_command) {
		case ANIM_PLAY: {
			const String err = play(true);
			if (!err.is_empty()) {
				return err;
			}
		} break;
		case ANIM_PAUSE: {
			if (target_idle(t)) {
				double cur = 0.0;
				if (clock.rate < 0.0) {
					if (Math::is_inf(end)) {
						return "InvalidStateError: cannot pause in reverse an animation with an infinite duration.";
					}
					cur = end;
				}
				clock.seek(now, cur);
				set_idle(false);
				reset_finish();
			} else {
				clock.seek(now, target_current(t, now));
			}
			if (t.sa) {
				t.sa->pending_pause = !clock.paused;
				t.sa->pending = false;
			}
			clock.paused = true;
		} break;
		case ANIM_REVERSE: {
			if (target_idle(t) && Math::is_inf(end) && clock.rate > 0.0) {
				return "InvalidStateError: cannot reverse an animation with an infinite duration.";
			}
			const double old_rate = clock.rate;
			clock.seek(now, target_current(t, now));
			clock.rate = -old_rate;
			const String err = play(true);
			if (!err.is_empty()) {
				clock.rate = old_rate;
				return err;
			}
		} break;
		case ANIM_FINISH: {
			if (clock.rate == 0.0) {
				return "InvalidStateError: cannot finish an animation with a playback rate of 0.";
			}
			if (clock.rate > 0.0 && Math::is_inf(end)) {
				return "InvalidStateError: cannot finish an animation with an infinite duration.";
			}
			clock.seek(now, clock.rate > 0.0 ? end : 0.0);
			clock.paused = false;
			if (t.sa) {
				t.sa->pending = false;
			}
			set_idle(false);
			if (t.ra) {
				t.ra->ended = false; // the next frame ends it and sends animationend
			}
		} break;
		case ANIM_CANCEL: {
			if (t.rt) {
				t.rt->finished = true;
				StyleEvent ev;
				ev.node = p_node;
				ev.type = SNAME("cancel");
				ev.uid = p_uid;
				I.anim_events.push_back(ev);
				break;
			}
			if (!target_idle(t)) {
				set_idle(true);
				clock.seek(now, 0.0);
				clock.paused = true;
				if (t.sa) {
					t.sa->pending = false;
				}
				reset_finish();
				StyleEvent ev;
				ev.node = p_node;
				ev.type = SNAME("cancel");
				ev.uid = p_uid;
				I.anim_events.push_back(ev);
			}
		} break;
		case ANIM_SET_CURRENT_TIME: {
			if (!Math::is_finite(p_value)) {
				return "TypeError: the current time must be a finite number.";
			}
			const bool was_idle = target_idle(t);
			clock.seek(now, p_value / 1000.0);
			if (was_idle) {
				clock.paused = true; // held at that time
				set_idle(false);
			}
			reset_finish();
		} break;
		case ANIM_CLEAR_CURRENT_TIME:
			if (!target_idle(t)) {
				return "TypeError: the current time of an animation that is not idle cannot be set to null.";
			}
			break;
		case ANIM_SET_START_TIME: {
			if (!Math::is_finite(p_value)) {
				return "TypeError: the start time must be a finite number.";
			}
			if (clock.rate == 0.0) {
				break;
			}
			clock.local = (now - p_value / 1000.0) * clock.rate;
			clock.anchor = now;
			clock.paused = false;
			if (t.sa) {
				t.sa->pending = false;
			}
			set_idle(false);
			reset_finish();
		} break;
		case ANIM_CLEAR_START_TIME:
			clock.seek(now, target_current(t, now));
			clock.paused = true;
			break;
		case ANIM_SET_PLAYBACK_RATE: {
			if (!Math::is_finite(p_value)) {
				return "TypeError: the playback rate must be a finite number.";
			}
			if (!target_idle(t)) {
				clock.seek(now, target_current(t, now));
			}
			clock.rate = p_value;
			reset_finish();
		} break;
		case ANIM_PERSIST:
			if (t.sa) {
				t.sa->persisted = true;
				t.sa->removed = false;
			}
			break;
		case ANIM_RETAIN:
			if (t.sa) {
				t.sa->handles++;
			}
			break;
		case ANIM_RELEASE:
			if (t.sa && t.sa->handles > 0) {
				t.sa->handles--;
			}
			break;
	}
	return String();
}

} // namespace HtmlUI
