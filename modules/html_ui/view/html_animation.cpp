/**************************************************************************/
/*  html_animation.cpp                                                    */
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

#include "html_animation.h"

#include "../css/css_stats.h"
#include "../css/css_types.h"
#include "../style/css_values.h"
#include "html_deprecation.h"
#include "html_element.h"
#include "html_view.h"

#include "core/object/class_db.h"

using namespace HtmlUI;

#define ELEMENT_VIEW(m_ret) \
	HtmlView *view = _view(); \
	ERR_FAIL_NULL_V_MSG(view, m_ret, "HtmlElement is no longer valid (its element was removed or its view freed).");

// ---- Script values and CSS text ----

namespace HtmlUI {

namespace {

bool animation_value_is_valid(const StringName &p_property, const String &p_text) {
	CssTokenList toks;
	css_tokenize(p_text, toks);
	while (!toks.is_empty() && (toks[toks.size() - 1].type == CSS_TOKEN_EOF || toks[toks.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
		toks.remove_at(toks.size() - 1);
	}
	return !toks.is_empty() && css_declaration_is_valid(p_property, toks);
}

// The first of the candidates the property accepts (a bare number for opacity, px for a width, deg for a rotation).
String animation_number_text(const StringName &p_property, double p_value) {
	const String n = css_format_number(p_value);
	static const char *units[3] = { "", "px", "deg" };
	for (int i = 0; i < 3; i++) {
		if (animation_value_is_valid(p_property, n + units[i])) {
			return n + units[i];
		}
	}
	return n; // the property takes none of them: the value is dropped as invalid
}

} // namespace

StringName html_css_property_name(const String &p_name) {
	if (p_name.begins_with("--") || p_name.contains("-")) {
		return StringName(p_name.begins_with("--") ? p_name : p_name.to_lower());
	}
	if (p_name == "cssFloat" || p_name == "css_float") {
		return SNAME("float");
	}
	if (p_name == "cssOffset" || p_name == "css_offset") {
		return SNAME("offset");
	}
	String out;
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		if (c == '_') {
			out += "-";
		} else if (c >= 'A' && c <= 'Z') {
			if (i == 0 && p_name.to_lower().begins_with("webkit")) {
				out += "-";
			}
			out += "-" + String::chr(c + 32);
			if (i == 0) {
				out = out.substr(1);
			}
		} else {
			out += String::chr(c);
		}
	}
	if (p_name.begins_with("webkit") && p_name.length() > 6 && p_name[6] >= 'A' && p_name[6] <= 'Z') {
		out = "-" + out;
	}
	return StringName(out);
}

String html_css_value_text(const StringName &p_property, const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return String();
		case Variant::STRING:
		case Variant::STRING_NAME:
			return String(p_value);
		case Variant::INT:
		case Variant::FLOAT:
			css_work_add(g_css_work.value_texts);
			return animation_number_text(p_property, (double)p_value);
		case Variant::BOOL:
			return (bool)p_value ? "1" : "0";
		case Variant::COLOR: {
			css_work_add(g_css_work.value_texts);
			const Color c = p_value;
			return vformat("rgba(%d, %d, %d, %s)", (int)Math::round(c.r * 255.0f), (int)Math::round(c.g * 255.0f), (int)Math::round(c.b * 255.0f), css_format_number(c.a));
		}
		case Variant::VECTOR2: {
			css_work_add(g_css_work.value_texts);
			const Vector2 v = p_value;
			const String px = css_format_number(v.x) + "px " + css_format_number(v.y) + "px";
			if (animation_value_is_valid(p_property, px)) {
				return px;
			}
			return css_format_number(v.x) + " " + css_format_number(v.y);
		}
		case Variant::ARRAY: {
			const Array a = p_value;
			String s;
			for (int i = 0; i < a.size(); i++) {
				s += (i ? " " : "") + html_css_value_text(p_property, a[i]);
			}
			return s;
		}
		default:
			return String(p_value);
	}
}

namespace {

// Properties whose value a script writes as a plain number of a length, a bare number or an angle, and that take any number of that sign
// and kind the same way (the ones with a range of their own, such as font-weight, are not here and go through the text).
bool typed_property_listed(const StringName &p_property) {
	static const char *names[] = {
		"opacity", "flex-grow", "flex-shrink", "order", "z-index", "scale", "rotate", "translate",
		"width", "height", "min-width", "min-height", "max-width", "max-height", "top", "right", "bottom", "left",
		"margin-top", "margin-right", "margin-bottom", "margin-left", "padding-top", "padding-right", "padding-bottom", "padding-left",
		"font-size", "row-gap", "column-gap", "flex-basis", "text-indent", "inline-size", "block-size",
		"border-top-left-radius", "border-top-right-radius", "border-bottom-left-radius", "border-bottom-right-radius",
		"border-top-width", "border-right-width", "border-bottom-width", "border-left-width", "letter-spacing", "word-spacing"
	};
	static HashSet<StringName> listed;
	if (listed.is_empty()) {
		for (const char *n : names) {
			listed.insert(StringName(n));
		}
	}
	return listed.has(p_property);
}

// What a number of each kind is written with for a property, asked once per property and kind: -1 none of them is valid, 0 a bare number,
// 1 px, 2 deg. The kinds: zero (a length may be a bare 0), and positive, negative, whole and fractional.
int typed_number_unit(const StringName &p_property, int p_class) {
	struct Units {
		int8_t unit[5] = { -2, -2, -2, -2, -2 };
	};
	static HashMap<StringName, Units> cache;
	Units &u = cache[p_property];
	if (u.unit[p_class] == -2) {
		static const char *probes[5] = { "0", "1", "1.5", "-1", "-1.5" };
		static const char *units[3] = { "", "px", "deg" };
		u.unit[p_class] = -1;
		for (int i = 0; i < 3; i++) {
			if (animation_value_is_valid(p_property, String(probes[p_class]) + units[i])) {
				u.unit[p_class] = (int8_t)i;
				break;
			}
		}
	}
	return u.unit[p_class];
}

// 0 not asked yet, 1 a pair of lengths, 2 a pair of numbers, 3 neither
int typed_pair_kind(const StringName &p_property) {
	static HashMap<StringName, int> cache;
	int &k = cache[p_property];
	if (k == 0) {
		k = animation_value_is_valid(p_property, "1px 1px") ? 1 : (animation_value_is_valid(p_property, "1 1") ? 2 : 3);
	}
	return k;
}

} // namespace

bool html_css_typed_value(const StringName &p_property, const Variant &p_value, StyleEngine::InlineTypedValue &r_out) {
	typedef StyleEngine::InlineTypedValue V;
	const bool custom = String(p_property).begins_with("--");
	switch (p_value.get_type()) {
		case Variant::INT:
		case Variant::FLOAT: {
			if (!custom && !typed_property_listed(p_property)) {
				return false;
			}
			const double d = p_value;
			double rounded = 0.0;
			bool whole = false;
			if (!css_round_number(d, rounded, whole)) {
				return false;
			}
			int unit = 0; // a custom property takes the number as it is
			if (!custom) {
				const int cls = rounded == 0.0 ? 0 : (rounded > 0.0 ? (whole ? 1 : 2) : (whole ? 3 : 4));
				unit = typed_number_unit(p_property, cls);
				if (unit < 0) {
					return false;
				}
			}
			r_out.kind = unit == 0 ? V::NUMBER : (unit == 1 ? V::LENGTH_PX : V::ANGLE_DEG);
			r_out.v[0] = d;
			return true;
		}
		case Variant::COLOR: {
			const Color c = p_value;
			r_out.kind = V::COLOR;
			r_out.v[0] = (int)Math::round(c.r * 255.0f);
			r_out.v[1] = (int)Math::round(c.g * 255.0f);
			r_out.v[2] = (int)Math::round(c.b * 255.0f);
			r_out.v[3] = c.a;
			return true;
		}
		case Variant::VECTOR2: {
			if (!custom && !typed_property_listed(p_property)) {
				return false;
			}
			const int pair = custom ? 1 : typed_pair_kind(p_property);
			if (pair > 2) {
				return false;
			}
			const Vector2 v = p_value;
			r_out.kind = pair == 1 ? V::PAIR_PX : V::PAIR_NUMBER;
			r_out.v[0] = v.x;
			r_out.v[1] = v.y;
			return true;
		}
		default:
			return false;
	}
}

Variant html_css_value_variant(const String &p_text) {
	const String text = p_text.strip_edges();
	if (text.is_empty()) {
		return text;
	}
	auto number = [](const String &p_s, double &r_value, const char *p_unit) {
		const String unit(p_unit);
		String s = p_s;
		if (!unit.is_empty()) {
			if (!s.ends_with(unit)) {
				return false;
			}
			s = s.substr(0, s.length() - unit.length());
		}
		if (s.is_empty() || !s.is_valid_float()) {
			return false;
		}
		r_value = s.to_float();
		return true;
	};
	double v = 0.0;
	if (number(text, v, "") || number(text, v, "px") || number(text, v, "deg")) {
		return v;
	}
	if (text.begins_with("rgb(") || text.begins_with("rgba(")) {
		const int open = text.find("(");
		const int close = text.rfind(")");
		if (close > open) {
			const Vector<String> parts = text.substr(open + 1, close - open - 1).split(",");
			if (parts.size() == 3 || parts.size() == 4) {
				return Color(parts[0].strip_edges().to_float() / 255.0f, parts[1].strip_edges().to_float() / 255.0f, parts[2].strip_edges().to_float() / 255.0f, parts.size() == 4 ? parts[3].strip_edges().to_float() : 1.0f);
			}
		}
	}
	const Vector<String> pair = text.split(" ", false);
	if (pair.size() == 2) {
		double x = 0.0, y = 0.0;
		if ((number(pair[0], x, "px") && number(pair[1], y, "px")) || (number(pair[0], x, "") && number(pair[1], y, ""))) {
			return Vector2((float)x, (float)y);
		}
	}
	return text;
}

namespace {

// A key of an options dictionary under either spelling.
bool dictionary_option(const Dictionary &p_dict, const char *p_camel, const char *p_snake, Variant &r_value) {
	if (p_dict.has(String(p_camel))) {
		r_value = p_dict[String(p_camel)];
		return true;
	}
	if (p_dict.has(String(p_snake))) {
		r_value = p_dict[String(p_snake)];
		return true;
	}
	return false;
}

double animation_number_value(const Variant &p_value, bool &r_ok) {
	r_ok = true;
	switch (p_value.get_type()) {
		case Variant::INT:
		case Variant::FLOAT:
			return (double)p_value;
		case Variant::STRING:
		case Variant::STRING_NAME: {
			const String s = String(p_value).strip_edges().to_lower();
			if (s == "infinity" || s == "infinite" || s == "inf") {
				return INFINITY;
			}
			if (s.is_valid_float()) {
				return s.to_float();
			}
		} break;
		default:
			break;
	}
	r_ok = false;
	return 0.0;
}

} // namespace

String html_parse_timing(const Variant &p_options, AnimationTimingSpec &r_timing, String *r_id) {
	if (p_options.get_type() == Variant::NIL) {
		return String();
	}
	if (p_options.get_type() == Variant::INT || p_options.get_type() == Variant::FLOAT) {
		r_timing.duration = (double)p_options;
		return String();
	}
	if (p_options.get_type() != Variant::DICTIONARY) {
		return "TypeError: the options of animate() are a duration in milliseconds or a Dictionary.";
	}
	const Dictionary d = p_options;
	Variant v;
	bool ok = true;
	if (dictionary_option(d, "duration", "duration", v)) {
		if (v.get_type() == Variant::STRING && String(v) == "auto") {
			r_timing.duration = -1.0;
		} else {
			r_timing.duration = animation_number_value(v, ok);
			if (!ok || r_timing.duration < 0.0) {
				return "TypeError: duration must be a non-negative number or 'auto'.";
			}
		}
	}
	if (dictionary_option(d, "delay", "delay", v)) {
		r_timing.delay = animation_number_value(v, ok);
		if (!ok) {
			return "TypeError: delay must be a number.";
		}
	}
	if (dictionary_option(d, "endDelay", "end_delay", v)) {
		r_timing.end_delay = animation_number_value(v, ok);
		if (!ok) {
			return "TypeError: endDelay must be a number.";
		}
	}
	if (dictionary_option(d, "iterations", "iterations", v)) {
		r_timing.iterations = animation_number_value(v, ok);
		if (!ok) {
			return "TypeError: iterations must be a number or INF.";
		}
	}
	if (dictionary_option(d, "iterationStart", "iteration_start", v)) {
		r_timing.iteration_start = animation_number_value(v, ok);
		if (!ok) {
			return "TypeError: iterationStart must be a number.";
		}
	}
	if (dictionary_option(d, "direction", "direction", v)) {
		r_timing.direction = String(v);
	}
	if (dictionary_option(d, "fill", "fill", v)) {
		r_timing.fill = String(v);
	}
	if (dictionary_option(d, "easing", "easing", v)) {
		r_timing.easing = String(v);
	}
	if (dictionary_option(d, "composite", "composite", v)) {
		r_timing.composite = String(v);
	}
	if (r_id && dictionary_option(d, "id", "id", v)) {
		*r_id = String(v);
	}
	return String();
}

namespace {

String keyframe_from_dictionary(const Dictionary &p_dict, AnimationKeyframeSpec &r_out) {
	Array keys = p_dict.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String key = keys[i];
		const Variant value = p_dict[keys[i]];
		if (key == "offset") {
			if (value.get_type() != Variant::NIL) {
				bool ok = true;
				r_out.offset = animation_number_value(value, ok);
				if (!ok) {
					return "TypeError: a keyframe offset must be a number or null.";
				}
			}
		} else if (key == "easing") {
			r_out.easing = String(value);
		} else if (key == "composite") {
			r_out.composite = String(value);
		} else if (key == "computedOffset" || key == "computed_offset") {
			continue;
		} else {
			const StringName name = html_css_property_name(key);
			const String text = html_css_value_text(name, value);
			if (!text.is_empty()) {
				r_out.properties.push_back(Pair<StringName, String>(name, text));
			}
		}
	}
	return String();
}

} // namespace

String html_parse_keyframes(const Variant &p_keyframes, Vector<AnimationKeyframeSpec> &r_out) {
	r_out.clear();
	if (p_keyframes.get_type() == Variant::NIL) {
		return String();
	}
	if (p_keyframes.get_type() == Variant::ARRAY) {
		const Array a = p_keyframes;
		for (int i = 0; i < a.size(); i++) {
			if (a[i].get_type() != Variant::DICTIONARY) {
				return "TypeError: each keyframe is a Dictionary of CSS properties.";
			}
			AnimationKeyframeSpec k;
			const String err = keyframe_from_dictionary(a[i], k);
			if (!err.is_empty()) {
				return err;
			}
			r_out.push_back(k);
		}
		return String();
	}
	if (p_keyframes.get_type() != Variant::DICTIONARY) {
		return "TypeError: keyframes are an Array of Dictionaries or a Dictionary of Arrays.";
	}
	// Property-indexed: { "opacity": [0, 1], "transform": ["none", "scale(2)"], "easing": "ease-out" }. A property with n values gives
	// keyframes at 0, 1/(n-1), ... 1; keyframes at the same offset are one keyframe.
	const Dictionary d = p_keyframes;
	Array keys = d.keys();
	Variant offsets, easings, composites;
	struct PropValues {
		StringName name;
		Array values;
	};
	Vector<PropValues> props;
	for (int i = 0; i < keys.size(); i++) {
		const String key = keys[i];
		const Variant value = d[keys[i]];
		if (key == "offset") {
			offsets = value;
		} else if (key == "easing") {
			easings = value;
		} else if (key == "composite") {
			composites = value;
		} else {
			PropValues pv;
			pv.name = html_css_property_name(key);
			if (value.get_type() == Variant::ARRAY) {
				pv.values = value;
			} else {
				pv.values.push_back(value);
			}
			props.push_back(pv);
		}
	}
	auto pick = [](const Variant &p_v, int p_index) -> Variant {
		if (p_v.get_type() == Variant::ARRAY) {
			const Array a = p_v;
			return a.is_empty() ? Variant() : a[MIN(p_index, a.size() - 1)];
		}
		return p_v;
	};
	int count = 0;
	for (const PropValues &pv : props) {
		count = MAX(count, pv.values.size());
	}
	if (offsets.get_type() == Variant::ARRAY) {
		count = MAX(count, (int)((Array)offsets).size());
	}
	Vector<double> offs;
	for (int i = 0; i < count; i++) {
		Variant o = pick(offsets, i);
		bool ok = true;
		double off = o.get_type() == Variant::NIL ? -1.0 : animation_number_value(o, ok);
		if (!ok) {
			return "TypeError: a keyframe offset must be a number or null.";
		}
		if (off < 0.0 && o.get_type() == Variant::NIL && offsets.get_type() == Variant::NIL) {
			off = count == 1 ? 1.0 : (double)i / (double)(count - 1);
		}
		offs.push_back(off);
	}
	for (int i = 0; i < count; i++) {
		AnimationKeyframeSpec k;
		k.offset = offs[i];
		const Variant easing = pick(easings, i), composite = pick(composites, i);
		k.easing = easing.get_type() == Variant::NIL ? String() : String(easing);
		k.composite = composite.get_type() == Variant::NIL ? String() : String(composite);
		for (const PropValues &pv : props) {
			if (i < pv.values.size()) {
				const String text = html_css_value_text(pv.name, pv.values[i]);
				if (!text.is_empty()) {
					k.properties.push_back(Pair<StringName, String>(pv.name, text));
				}
			}
		}
		r_out.push_back(k);
	}
	return String();
}

} // namespace HtmlUI

// ---- HtmlAnimation ----

HtmlView *HtmlAnimation::_view() const {
	return ObjectDB::get_instance<HtmlView>(view_id);
}

bool HtmlAnimation::_info(AnimationInfo &r_info) const {
	HtmlView *view = _view();
	return view && view->style_engine.get_animation_info(node, uid, r_info);
}

void HtmlAnimation::_changed() const {
	HtmlView *view = _view();
	if (view) {
		view->animating = true;
		view->anim_dirty = true;
		view->queue_update();
	}
}

void HtmlAnimation::_report(const String &p_error) const {
	if (!p_error.is_empty()) {
		ERR_PRINT("HtmlAnimation: " + p_error);
	}
}

bool HtmlAnimation::is_valid() const {
	AnimationInfo info;
	return _info(info);
}

String HtmlAnimation::get_id() const {
	AnimationInfo info;
	return _info(info) ? info.id : String();
}

void HtmlAnimation::set_id(const String &p_id) {
	HtmlView *view = _view();
	ERR_FAIL_NULL(view);
	_report(view->style_engine.set_animation_id(node, uid, p_id));
}

String HtmlAnimation::get_kind() const {
	switch (kind) {
		case AnimationHandle::CSS_ANIMATION:
			return "css_animation";
		case AnimationHandle::CSS_TRANSITION:
			return "css_transition";
		default:
			return "script";
	}
}

String HtmlAnimation::get_animation_name() const {
	AnimationInfo info;
	return _info(info) && kind == AnimationHandle::CSS_ANIMATION ? String(info.name) : String();
}

String HtmlAnimation::get_transition_property() const {
	AnimationInfo info;
	return _info(info) && kind == AnimationHandle::CSS_TRANSITION ? String(info.name) : String();
}

Ref<HtmlElement> HtmlAnimation::get_target() const {
	HtmlView *view = _view();
	return view ? view->get_element_handle(node) : Ref<HtmlElement>();
}

Variant HtmlAnimation::get_current_time() const {
	AnimationInfo info;
	if (!_info(info)) {
		// A CSS transition that ran out is gone from the engine; its handle stays finished at the end of its effect, as in Chrome.
		return finished_seen && finished_time >= 0.0 ? Variant(finished_time) : Variant();
	}
	if (!info.has_current_time) {
		return Variant();
	}
	return info.current_time;
}

void HtmlAnimation::set_current_time(const Variant &p_time) {
	HtmlView *view = _view();
	ERR_FAIL_NULL(view);
	if (p_time.get_type() == Variant::NIL) {
		_report(view->style_engine.animation_command(view->dom, node, uid, ANIM_CLEAR_CURRENT_TIME));
	} else {
		bool ok = true;
		const double t = animation_number_value(p_time, ok);
		ERR_FAIL_COND_MSG(!ok, "HtmlAnimation: the current time is a number of milliseconds or null.");
		_report(view->style_engine.animation_command(view->dom, node, uid, ANIM_SET_CURRENT_TIME, t));
	}
	_changed();
}

Variant HtmlAnimation::get_start_time() const {
	AnimationInfo info;
	if (!_info(info) || !info.has_start_time) {
		return Variant();
	}
	return info.start_time;
}

void HtmlAnimation::set_start_time(const Variant &p_time) {
	HtmlView *view = _view();
	ERR_FAIL_NULL(view);
	if (p_time.get_type() == Variant::NIL) {
		_report(view->style_engine.animation_command(view->dom, node, uid, ANIM_CLEAR_START_TIME));
	} else {
		bool ok = true;
		const double t = animation_number_value(p_time, ok);
		ERR_FAIL_COND_MSG(!ok, "HtmlAnimation: the start time is a number of milliseconds or null.");
		_report(view->style_engine.animation_command(view->dom, node, uid, ANIM_SET_START_TIME, t));
	}
	_changed();
}

double HtmlAnimation::get_playback_rate() const {
	AnimationInfo info;
	return _info(info) ? info.playback_rate : 1.0;
}

void HtmlAnimation::set_playback_rate(double p_rate) {
	HtmlView *view = _view();
	ERR_FAIL_NULL(view);
	_report(view->style_engine.animation_command(view->dom, node, uid, ANIM_SET_PLAYBACK_RATE, p_rate));
	_changed();
}

void HtmlAnimation::update_playback_rate(double p_rate) {
	set_playback_rate(p_rate);
}

String HtmlAnimation::get_play_state() const {
	AnimationInfo info;
	if (_info(info)) {
		return info.play_state;
	}
	return finished_seen ? "finished" : "idle";
}

bool HtmlAnimation::is_pending() const {
	AnimationInfo info;
	return _info(info) && info.pending;
}

String HtmlAnimation::get_replace_state() const {
	AnimationInfo info;
	return _info(info) ? info.replace_state : (removed_seen ? String("removed") : String("active"));
}

#define ANIMATION_COMMAND(m_name, m_command) \
	void HtmlAnimation::m_name() { \
		HtmlView *view = _view(); \
		ERR_FAIL_NULL(view); \
		_report(view->style_engine.animation_command(view->dom, node, uid, m_command)); \
		_changed(); \
	}
ANIMATION_COMMAND(play, ANIM_PLAY)
ANIMATION_COMMAND(pause, ANIM_PAUSE)
ANIMATION_COMMAND(reverse, ANIM_REVERSE)
ANIMATION_COMMAND(finish, ANIM_FINISH)
ANIMATION_COMMAND(cancel, ANIM_CANCEL)
ANIMATION_COMMAND(persist, ANIM_PERSIST)
#undef ANIMATION_COMMAND

// Writes what the effect shows now into the element's style attribute, so the values stay when the animation is cancelled or replaced.
void HtmlAnimation::commit_styles() {
	HtmlView *view = _view();
	ERR_FAIL_NULL(view);
	const Vector<StringName> props = view->style_engine.get_animation_properties(node, uid);
	view->update_now();
	view->style_engine.animate(view->dom, view->style_result, view->anim_time);
	const ComputedStyle *style = view->style_result.get(view->dom, node);
	ComputedStyle *owned = nullptr;
	if (!style) {
		owned = memnew(ComputedStyle);
		if (view->style_engine.compute_on_demand(view->dom, view->style_result, node, *owned)) {
			style = owned;
		} else {
			memdelete(owned);
			view->queue_update();
			return;
		}
	}
	for (const StringName &p : props) {
		const String text = StyleEngine::get_property_value_text(*style, p);
		if (!text.is_empty()) {
			view->style_engine.set_inline_property(view->dom, node, p, text);
		}
	}
	if (owned) {
		memdelete(owned);
	}
	view->queue_update();
}

Dictionary HtmlAnimation::get_timing() const {
	Dictionary d;
	AnimationInfo info;
	if (!_info(info)) {
		return d;
	}
	d["delay"] = info.timing.delay;
	d["endDelay"] = info.timing.end_delay;
	d["fill"] = info.timing.fill;
	d["iterationStart"] = info.timing.iteration_start;
	d["iterations"] = info.timing.iterations;
	if (info.timing.duration < 0.0) {
		d["duration"] = "auto";
	} else {
		d["duration"] = info.timing.duration;
	}
	d["direction"] = info.timing.direction;
	d["easing"] = info.timing.easing;
	// The keys as scripts spell them; the web spellings above stay (deprecated: a key cannot warn).
	d["end_delay"] = d["endDelay"];
	d["iteration_start"] = d["iterationStart"];
	return d;
}

void HtmlAnimation::update_timing(const Dictionary &p_timing) {
	HtmlView *view = _view();
	ERR_FAIL_NULL(view);
	AnimationInfo info;
	ERR_FAIL_COND_MSG(!_info(info), "HtmlAnimation: the animation is gone.");
	AnimationTimingSpec spec = info.timing;
	String err = html_parse_timing(p_timing, spec, nullptr);
	if (err.is_empty()) {
		err = view->style_engine.set_animation_timing(node, uid, spec);
	}
	_report(err);
	_changed();
}

Dictionary HtmlAnimation::get_computed_timing() const {
	Dictionary d = get_timing();
	AnimationInfo info;
	if (!_info(info)) {
		return d;
	}
	if (info.timing.duration < 0.0) {
		d["duration"] = 0.0;
	}
	d["endTime"] = info.end_time;
	d["activeDuration"] = info.active_duration;
	if (info.has_current_time) {
		d["localTime"] = info.current_time;
	} else {
		d["localTime"] = Variant();
	}
	if (info.has_progress) {
		d["progress"] = info.progress;
		d["currentIteration"] = info.current_iteration;
	} else {
		d["progress"] = Variant();
		d["currentIteration"] = Variant();
	}
	if (info.timing.fill == "auto") {
		d["fill"] = "none";
	}
	d["active_duration"] = d["activeDuration"];
	d["local_time"] = d["localTime"];
	d["current_iteration"] = d["currentIteration"];
	d["end_time"] = d["endTime"];
	return d;
}

Array HtmlAnimation::get_keyframes() const {
	Array out;
	HtmlView *view = _view();
	if (!view) {
		return out;
	}
	for (const AnimationKeyframeSpec &k : view->style_engine.get_animation_keyframes(node, uid)) {
		Dictionary d;
		for (const Pair<StringName, String> &p : k.properties) {
			d[String(p.first)] = p.second;
		}
		d["offset"] = k.offset < 0.0 ? Variant() : Variant(k.offset);
		d["computedOffset"] = k.computed_offset;
		d["easing"] = k.easing;
		d["composite"] = k.composite;
		out.push_back(d);
	}
	return out;
}

void HtmlAnimation::set_keyframes(const Variant &p_keyframes) {
	HtmlView *view = _view();
	ERR_FAIL_NULL(view);
	Vector<AnimationKeyframeSpec> kfs;
	String err = html_parse_keyframes(p_keyframes, kfs);
	if (err.is_empty()) {
		err = view->style_engine.set_animation_keyframes(view->dom, node, uid, kfs);
	}
	_report(err);
	_changed();
}

HtmlAnimation::~HtmlAnimation() {
	HtmlView *view = _view();
	if (view) {
		if (view->rare.is_made()) {
			HashMap<uint32_t, HtmlAnimation *>::Iterator it = view->rare->animation_handles.find(uid);
			if (it && it->value == this) {
				view->rare->animation_handles.remove(it);
			}
		}
		(void)view->style_engine.animation_command(view->dom, node, uid, ANIM_RELEASE);
	}
}

void HtmlAnimation::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_valid"), &HtmlAnimation::is_valid);
	ClassDB::bind_method(D_METHOD("get_id"), &HtmlAnimation::get_id);
	ClassDB::bind_method(D_METHOD("set_id", "id"), &HtmlAnimation::set_id);
	ClassDB::bind_method(D_METHOD("get_kind"), &HtmlAnimation::get_kind);
	ClassDB::bind_method(D_METHOD("get_animation_name"), &HtmlAnimation::get_animation_name);
	ClassDB::bind_method(D_METHOD("get_transition_property"), &HtmlAnimation::get_transition_property);
	ClassDB::bind_method(D_METHOD("get_target"), &HtmlAnimation::get_target);
	ClassDB::bind_method(D_METHOD("get_current_time"), &HtmlAnimation::get_current_time);
	ClassDB::bind_method(D_METHOD("set_current_time", "time"), &HtmlAnimation::set_current_time);
	ClassDB::bind_method(D_METHOD("get_start_time"), &HtmlAnimation::get_start_time);
	ClassDB::bind_method(D_METHOD("set_start_time", "time"), &HtmlAnimation::set_start_time);
	ClassDB::bind_method(D_METHOD("get_playback_rate"), &HtmlAnimation::get_playback_rate);
	ClassDB::bind_method(D_METHOD("set_playback_rate", "rate"), &HtmlAnimation::set_playback_rate);
	ClassDB::bind_method(D_METHOD("update_playback_rate", "rate"), &HtmlAnimation::update_playback_rate);
	ClassDB::bind_method(D_METHOD("get_play_state"), &HtmlAnimation::get_play_state);
	ClassDB::bind_method(D_METHOD("is_pending"), &HtmlAnimation::is_pending);
	ClassDB::bind_method(D_METHOD("get_replace_state"), &HtmlAnimation::get_replace_state);
	ClassDB::bind_method(D_METHOD("play"), &HtmlAnimation::play);
	ClassDB::bind_method(D_METHOD("pause"), &HtmlAnimation::pause);
	ClassDB::bind_method(D_METHOD("reverse"), &HtmlAnimation::reverse);
	ClassDB::bind_method(D_METHOD("finish"), &HtmlAnimation::finish);
	ClassDB::bind_method(D_METHOD("cancel"), &HtmlAnimation::cancel);
	ClassDB::bind_method(D_METHOD("persist"), &HtmlAnimation::persist);
	ClassDB::bind_method(D_METHOD("commit_styles"), &HtmlAnimation::commit_styles);
	ClassDB::bind_method(D_METHOD("get_timing"), &HtmlAnimation::get_timing);
	ClassDB::bind_method(D_METHOD("update_timing", "timing"), &HtmlAnimation::update_timing);
	ClassDB::bind_method(D_METHOD("get_computed_timing"), &HtmlAnimation::get_computed_timing);
	ClassDB::bind_method(D_METHOD("get_keyframes"), &HtmlAnimation::get_keyframes);
	ClassDB::bind_method(D_METHOD("set_keyframes", "keyframes"), &HtmlAnimation::set_keyframes);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "id"), "set_id", "get_id");
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "current_time", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE | PROPERTY_USAGE_NIL_IS_VARIANT), "set_current_time", "get_current_time");
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "start_time", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE | PROPERTY_USAGE_NIL_IS_VARIANT), "set_start_time", "get_start_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "playback_rate"), "set_playback_rate", "get_playback_rate");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "play_state", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_play_state");

	ADD_SIGNAL(MethodInfo("finished", PropertyInfo(Variant::OBJECT, "animation", PROPERTY_HINT_RESOURCE_TYPE, "HtmlAnimation")));
	ADD_SIGNAL(MethodInfo("canceled", PropertyInfo(Variant::OBJECT, "animation", PROPERTY_HINT_RESOURCE_TYPE, "HtmlAnimation")));
	// Deprecated name (html_deprecation.h).
	ADD_SIGNAL(MethodInfo("cancelled", PropertyInfo(Variant::OBJECT, "animation", PROPERTY_HINT_RESOURCE_TYPE, "HtmlAnimation")));
	ADD_SIGNAL(MethodInfo("removed", PropertyInfo(Variant::OBJECT, "animation", PROPERTY_HINT_RESOURCE_TYPE, "HtmlAnimation")));
}

// ---- HtmlElement and HtmlView entry points ----

Ref<HtmlAnimation> HtmlElement::animate(const Variant &p_keyframes, const Variant &p_options) {
	ELEMENT_VIEW(Ref<HtmlAnimation>());
	ERR_FAIL_COND_V_MSG(_mod_on_game_element(*view, node), Ref<HtmlAnimation>(), "A sandboxed mod's script may not animate an element of the game's page.");
	Vector<AnimationKeyframeSpec> keyframes;
	String err = html_parse_keyframes(p_keyframes, keyframes);
	ERR_FAIL_COND_V_MSG(!err.is_empty(), Ref<HtmlAnimation>(), "HtmlElement.animate(): " + err);
	AnimationTimingSpec timing;
	String id;
	err = html_parse_timing(p_options, timing, &id);
	ERR_FAIL_COND_V_MSG(!err.is_empty(), Ref<HtmlAnimation>(), "HtmlElement.animate(): " + err);
	const uint32_t uid = view->style_engine.create_script_animation(view->dom, node, keyframes, timing, id, err);
	ERR_FAIL_COND_V_MSG(uid == 0, Ref<HtmlAnimation>(), "HtmlElement.animate(): " + err);
	view->animating = true;
	view->anim_dirty = true;
	view->queue_update();
	return view->get_animation_handle(node, uid, AnimationHandle::SCRIPT);
}

TypedArray<HtmlAnimation> HtmlElement::get_animations(bool p_subtree) const {
	ELEMENT_VIEW(TypedArray<HtmlAnimation>());
	return view->_wrap_animations(view->style_engine.get_animations(view->dom, node, p_subtree));
}

TypedArray<HtmlAnimation> HtmlView::get_animations() {
	return _wrap_animations(style_engine.get_animations(dom, INVALID_NODE, true));
}

double HtmlView::get_timeline_time() const {
	return style_engine.get_timeline_time();
}

TypedArray<HtmlAnimation> HtmlView::_wrap_animations(const Vector<AnimationHandle> &p_handles) {
	TypedArray<HtmlAnimation> out;
	for (const AnimationHandle &h : p_handles) {
		out.push_back(get_animation_handle(h.node, h.uid, h.kind));
	}
	return out;
}

Ref<HtmlAnimation> HtmlView::get_animation_handle(NodeId p_node, uint32_t p_uid, AnimationHandle::Kind p_kind) {
	Rare &r = rare.make();
	HashMap<uint32_t, HtmlAnimation *>::Iterator it = r.animation_handles.find(p_uid);
	if (it) {
		return Ref<HtmlAnimation>(it->value);
	}
	Ref<HtmlAnimation> a;
	a.instantiate();
	a->view_id = get_instance_id();
	a->node = p_node;
	a->uid = p_uid;
	a->kind = p_kind;
	r.animation_handles[p_uid] = a.ptr();
	(void)style_engine.animation_command(dom, p_node, p_uid, ANIM_RETAIN);
	return a;
}

// The engine said an animation finished, was cancelled or was replaced: its handle's signal.
void HtmlView::_deliver_animation_event(const StyleEvent &p_event) {
	if (!rare.is_made()) {
		return; // no script holds a handle
	}
	HashMap<uint32_t, HtmlAnimation *>::Iterator it = rare->animation_handles.find(p_event.uid);
	if (!it) {
		return;
	}
	Ref<HtmlAnimation> a(it->value);
	if (p_event.type == SNAME("finish")) {
		a->finished_seen = true;
		if (p_event.elapsed_time > 0.0) {
			a->finished_time = p_event.elapsed_time * 1000.0;
		}
		a->emit_signal(SNAME("finished"), a);
	} else if (p_event.type == SNAME("cancel")) {
		a->cancelled_seen = true;
		a->emit_signal(SNAME("canceled"), a);
		if (a->has_connections(SNAME("cancelled"))) {
			HtmlUI::warn_deprecated("HtmlAnimation.cancelled", "the canceled signal");
			a->emit_signal(SNAME("cancelled"), a);
		}
	} else if (p_event.type == SNAME("remove")) {
		a->removed_seen = true;
		a->emit_signal(SNAME("removed"), a);
	}
}
