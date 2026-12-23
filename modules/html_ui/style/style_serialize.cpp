/**************************************************************************/
/*  style_serialize.cpp                                                   */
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

#include "css_counter_style.h"
#include "css_keyword_tables.h"
#include "css_values.h"
#include "transform_matrix.h"

// Serialisation of computed values as getComputedStyle() prints them in Chrome.

namespace HtmlUI {

String css_serialize_length(const Length &p_length) {
	if (p_length.calc.is_valid() && p_length.kind != Length::FIXED) {
		// calc-size(<keyword>, <sum with size>)
		Length keyword = Length::make(p_length.kind);
		return "calc-size(" + css_serialize_length(keyword) + ", " + Object::cast_to<CalcNode>(p_length.calc.ptr())->to_text() + ")";
	}
	switch (p_length.kind) {
		case Length::AUTO:
			return "auto";
		case Length::NONE:
			return "none";
		case Length::MIN_CONTENT:
			return "min-content";
		case Length::MAX_CONTENT:
			return "max-content";
		case Length::NORMAL:
			return "normal";
		case Length::FIT_CONTENT:
			if (p_length.px != 0.0f || p_length.percent != 0.0f) {
				Length inner = p_length;
				inner.kind = Length::FIXED;
				return "fit-content(" + css_serialize_length(inner) + ")";
			}
			return "fit-content";
		case Length::FIXED:
			break;
	}
	if (p_length.calc.is_valid()) {
		return "calc(" + Object::cast_to<CalcNode>(p_length.calc.ptr())->to_text() + ")";
	}
	if (p_length.px != 0.0f && p_length.percent != 0.0f) {
		return "calc(" + css_format_number(p_length.percent) + "% " + (p_length.px < 0 ? "- " + css_format_number(-p_length.px) : "+ " + css_format_number(p_length.px)) + "px)";
	}
	if (p_length.percent != 0.0f) {
		return css_format_number(p_length.percent) + "%";
	}
	return css_format_number(p_length.px) + "px";
}

const char *css_cursor_name(uint8_t p_cursor) {
	return css_keyword_name(p_cursor, kw_cursor);
}

const char *css_list_style_type_name(uint8_t p_type) {
	return css_keyword_name(p_type, kw_list_style_type);
}

namespace {

String px(float v) {
	return css_format_number(v) + "px";
}

String time_text(float s) {
	return css_format_number(s) + "s";
}

String quote(const String &p_s) {
	String r = "\"";
	for (int i = 0; i < p_s.length(); i++) {
		char32_t c = p_s[i];
		if (c == '"' || c == '\\') {
			r += '\\';
			r += c;
		} else if (c == '\n') {
			r += "\\a ";
		} else {
			r += c;
		}
	}
	return r + "\"";
}

String shader_function_text(const String &p_url, const Vector<ShaderParam> &p_args);

bool is_plain_ident(const String &s) {
	if (s.is_empty()) {
		return false;
	}
	for (int i = 0; i < s.length(); i++) {
		char32_t c = s[i];
		bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-' || c >= 0x80 || (i > 0 && c >= '0' && c <= '9');
		if (!ok) {
			return false;
		}
	}
	return !(s[0] == '-' && s.length() > 1 && s[1] >= '0' && s[1] <= '9');
}

String align_text(const AlignValue &a) {
	String name = css_keyword_name(a.value, kw_align);
	if (a.legacy) {
		return a.value == ALIGN_NORMAL ? String("legacy") : "legacy " + name;
	}
	return (a.safe ? "safe " : (a.unsafe ? "unsafe " : "")) + name;
}

String shadow_text(const Vector<Shadow> &p_list, bool p_box) {
	if (p_list.is_empty()) {
		return "none";
	}
	String s;
	for (int i = 0; i < p_list.size(); i++) {
		const Shadow &sh = p_list[i];
		if (i > 0) {
			s += ", ";
		}
		s += css_serialize_color(sh.color) + " " + px(sh.offset_x) + " " + px(sh.offset_y) + " " + px(sh.blur);
		if (p_box) {
			s += " " + px(sh.spread);
			if (sh.inset) {
				s += " inset";
			}
		}
	}
	return s;
}

String stop_list_text(const Gradient &g) {
	String s;
	for (int i = 0; i < g.stops.size(); i++) {
		const ColorStop &st = g.stops[i];
		s += ", ";
		if (st.is_hint) {
			s += css_serialize_length(st.position);
			continue;
		}
		s += css_serialize_color(st.color);
		if (st.position.kind != Length::AUTO) {
			s += " " + css_serialize_length(st.position);
		}
	}
	return s;
}

String gradient_text(const Gradient &g) {
	String name = String(g.repeating ? "repeating-" : "") + (g.kind == Gradient::LINEAR ? "linear-gradient" : (g.kind == Gradient::RADIAL ? "radial-gradient" : "conic-gradient"));
	String cfg;
	if (g.kind == Gradient::LINEAR) {
		if (g.to_corner != 0) {
			cfg = "to";
			if (g.to_corner & 1) {
				cfg += " top";
			}
			if (g.to_corner & 4) {
				cfg += " bottom";
			}
			if (g.to_corner & 2) {
				cfg += " right";
			}
			if (g.to_corner & 8) {
				cfg += " left";
			}
		} else if (g.angle_deg != 180.0f) {
			cfg = css_format_number(g.angle_deg) + "deg";
		}
	} else if (g.kind == Gradient::RADIAL) {
		static const char *extents[] = { "closest-side", "closest-corner", "farthest-side", "farthest-corner" };
		cfg = g.radial_circle ? "circle" : "ellipse";
		if (g.radial_size[0].kind == Length::AUTO) {
			cfg += String(" ") + extents[g.radial_extent];
		} else {
			cfg += " " + css_serialize_length(g.radial_size[0]);
			if (!g.radial_circle) {
				cfg += " " + css_serialize_length(g.radial_size[1]);
			}
		}
		if (!(g.center[0] == Length::make_percent(50) && g.center[1] == Length::make_percent(50))) {
			cfg += " at " + css_serialize_length(g.center[0]) + " " + css_serialize_length(g.center[1]);
		}
	} else {
		cfg = "from " + css_format_number(g.angle_deg) + "deg";
		if (!(g.center[0] == Length::make_percent(50) && g.center[1] == Length::make_percent(50))) {
			cfg += " at " + css_serialize_length(g.center[0]) + " " + css_serialize_length(g.center[1]);
		}
	}
	String stops = stop_list_text(g);
	if (cfg.is_empty()) {
		stops = stops.substr(2);
	}
	return name + "(" + cfg + stops + ")";
}

String track_size_text(const GridTrackSize &t) {
	switch (t.kind) {
		case GridTrackSize::LENGTH:
			return css_serialize_length(t.min);
		case GridTrackSize::FLEX:
			return css_format_number(t.fr) + "fr";
		case GridTrackSize::MINMAX:
			return "minmax(" + css_serialize_length(t.min) + ", " + (t.max_is_fr ? css_format_number(t.fr) + "fr" : css_serialize_length(t.max)) + ")";
		case GridTrackSize::FIT_CONTENT:
			return "fit-content(" + css_serialize_length(t.min) + ")";
	}
	return "";
}

String names_text(const Vector<StringName> &n) {
	String s = "[";
	for (int i = 0; i < n.size(); i++) {
		s += (i ? " " : "") + String(n[i]);
	}
	return s + "]";
}

String track_list_text(const GridTrackList &l) {
	if (l.none) {
		return "none";
	}
	if (l.masonry) {
		return "masonry";
	}
	String s;
	auto add = [&](const String &x) { s += (s.is_empty() ? "" : " ") + x; };
	if (l.subgrid) {
		s = "subgrid";
		for (int i = 0; i <= l.tracks.size(); i++) {
			for (const GridRepeat &r : l.repeats) {
				if (r.insert_index == i) {
					String inner;
					for (const GridTrackEntry &e : r.tracks) {
						inner += (inner.is_empty() ? "" : " ") + names_text(e.line_names_before);
					}
					add("repeat(auto-fill, " + inner + ")");
				}
			}
			if (i < l.tracks.size()) {
				add(names_text(l.tracks[i].line_names_before));
			}
		}
		return s;
	}
	int ri = 0;
	for (int i = 0; i <= l.tracks.size(); i++) {
		while (ri < l.repeats.size() && l.repeats[ri].insert_index == i) {
			const GridRepeat &r = l.repeats[ri++];
			String inner;
			for (const GridTrackEntry &e : r.tracks) {
				if (!e.line_names_before.is_empty()) {
					inner += (inner.is_empty() ? "" : " ") + names_text(e.line_names_before);
				}
				inner += (inner.is_empty() ? "" : " ") + track_size_text(e.size);
			}
			if (!r.trailing_line_names.is_empty()) {
				inner += " " + names_text(r.trailing_line_names);
			}
			add(String("repeat(") + (r.kind == GridRepeat::AUTO_FILL ? "auto-fill" : "auto-fit") + ", " + inner + ")");
		}
		if (i < l.tracks.size()) {
			if (!l.tracks[i].line_names_before.is_empty()) {
				add(names_text(l.tracks[i].line_names_before));
			}
			add(track_size_text(l.tracks[i].size));
		}
	}
	if (!l.trailing_line_names.is_empty()) {
		add(names_text(l.trailing_line_names));
	}
	return s;
}

String grid_line_text(const GridLine &g) {
	switch (g.kind) {
		case GridLine::AUTO:
			return "auto";
		case GridLine::LINE:
			return itos(g.value) + (g.name == StringName() ? "" : " " + String(g.name));
		case GridLine::SPAN:
			return "span " + itos(g.value) + (g.name == StringName() ? "" : " " + String(g.name));
		case GridLine::NAMED:
			return String(g.name);
	}
	return "auto";
}

// The matrix of the transform list when every argument is absolute; false otherwise.
bool transform_absolute(const Vector<TransformFunction> &p_list);
bool transform_absolute(const Vector<TransformFunction> &p_list) {
	for (const TransformFunction &t : p_list) {
		if (t.kind == TransformFunction::TRANSLATE && (t.args[0].percent != 0.0f || t.args[1].percent != 0.0f || t.args[0].calc.is_valid() || t.args[1].calc.is_valid())) {
			return false;
		}
		if (t.kind == TransformFunction::BLEND) {
			const TransformBlend *b = static_cast<const TransformBlend *>(t.blend.ptr());
			if (!b || !transform_absolute(b->from) || !transform_absolute(b->to)) {
				return false;
			}
		}
	}
	return true;
}

String filter_text(const Vector<FilterFunction> &p_list) {
	if (p_list.is_empty()) {
		return "none";
	}
	String s;
	for (const FilterFunction &f : p_list) {
		if (!s.is_empty()) {
			s += " ";
		}
		switch (f.kind) {
			case FilterFunction::BLUR:
				s += "blur(" + px(f.amount) + ")";
				break;
			case FilterFunction::BRIGHTNESS:
				s += "brightness(" + css_format_number(f.amount) + ")";
				break;
			case FilterFunction::CONTRAST:
				s += "contrast(" + css_format_number(f.amount) + ")";
				break;
			case FilterFunction::DROP_SHADOW:
				s += "drop-shadow(" + css_serialize_color(f.color) + " " + px(f.offset_x) + " " + px(f.offset_y) + " " + px(f.amount) + ")";
				break;
			case FilterFunction::GRAYSCALE:
				s += "grayscale(" + css_format_number(f.amount) + ")";
				break;
			case FilterFunction::HUE_ROTATE:
				s += "hue-rotate(" + css_format_number(f.amount) + "deg)";
				break;
			case FilterFunction::INVERT:
				s += "invert(" + css_format_number(f.amount) + ")";
				break;
			case FilterFunction::OPACITY:
				s += "opacity(" + css_format_number(f.amount) + ")";
				break;
			case FilterFunction::SATURATE:
				s += "saturate(" + css_format_number(f.amount) + ")";
				break;
			case FilterFunction::SEPIA:
				s += "sepia(" + css_format_number(f.amount) + ")";
				break;
			case FilterFunction::URL:
				s += "url(" + quote(f.url) + ")";
				break;
			case FilterFunction::SHADER:
				s += shader_function_text(f.url, f.shader_args);
				break;
		}
	}
	return s;
}

String transform_text(const Vector<TransformFunction> &p_list) {
	if (p_list.is_empty()) {
		return "none";
	}
	if (transform_absolute(p_list)) {
		Matrix4 mat = css_transform_list_matrix(p_list, Vector2());
		for (int i = 0; i < 16; i++) {
			if (Math::abs(mat.m[i]) < 1e-9) {
				mat.m[i] = 0;
			}
		}
		// A plain 2D matrix is written as matrix(), anything with depth or perspective as matrix3d().
		const double *m = mat.m;
		const bool flat = m[2] == 0 && m[3] == 0 && m[6] == 0 && m[7] == 0 && m[8] == 0 && m[9] == 0 && m[10] == 1 && m[11] == 0 && m[14] == 0 && m[15] == 1;
		if (flat) {
			return "matrix(" + css_format_number(m[0]) + ", " + css_format_number(m[1]) + ", " + css_format_number(m[4]) + ", " + css_format_number(m[5]) + ", " + css_format_number(m[12]) + ", " + css_format_number(m[13]) + ")";
		}
		String s = "matrix3d(";
		for (int i = 0; i < 16; i++) {
			s += (i ? ", " : "") + css_format_number(m[i]);
		}
		return s + ")";
	}
	String s;
	for (const TransformFunction &t : p_list) {
		if (!s.is_empty()) {
			s += " ";
		}
		switch (t.kind) {
			case TransformFunction::TRANSLATE:
				if (t.z != 0.0f) {
					s += "translate3d(" + css_serialize_length(t.args[0]) + ", " + css_serialize_length(t.args[1]) + ", " + px(t.z) + ")";
				} else {
					s += "translate(" + css_serialize_length(t.args[0]) + ", " + css_serialize_length(t.args[1]) + ")";
				}
				break;
			case TransformFunction::SCALE:
				if (t.z != 1.0f) {
					s += "scale3d(" + css_format_number(t.args[0].px) + ", " + css_format_number(t.args[1].px) + ", " + css_format_number(t.z) + ")";
				} else {
					s += "scale(" + css_format_number(t.args[0].px) + ", " + css_format_number(t.args[1].px) + ")";
				}
				break;
			case TransformFunction::ROTATE:
				s += "rotate(" + css_format_number(t.args[0].px) + "deg)";
				break;
			case TransformFunction::ROTATE3D:
				s += "rotate3d(" + css_format_number(t.axis[0]) + ", " + css_format_number(t.axis[1]) + ", " + css_format_number(t.axis[2]) + ", " + css_format_number(t.args[0].px) + "deg)";
				break;
			case TransformFunction::SKEW:
				s += "skew(" + css_format_number(t.args[0].px) + "deg, " + css_format_number(t.args[1].px) + "deg)";
				break;
			case TransformFunction::PERSPECTIVE:
				s += t.args[0].px > 0.0f ? "perspective(" + px(t.args[0].px) + ")" : String("perspective(none)");
				break;
			case TransformFunction::MATRIX:
				s += "matrix(" + css_format_number(t.matrix[0]) + ", " + css_format_number(t.matrix[1]) + ", " + css_format_number(t.matrix[4]) + ", " + css_format_number(t.matrix[5]) + ", " + css_format_number(t.matrix[12]) + ", " + css_format_number(t.matrix[13]) + ")";
				break;
			case TransformFunction::MATRIX3D: {
				s += "matrix3d(";
				for (int i = 0; i < 16; i++) {
					s += (i ? ", " : "") + css_format_number(t.matrix[i]);
				}
				s += ")";
				break;
			}
			case TransformFunction::BLEND: {
				// An animation sample between lists that cannot be paired: whichever end it is nearer.
				const TransformBlend *b = static_cast<const TransformBlend *>(t.blend.ptr());
				if (b) {
					s += transform_text(b->t < 0.5 ? b->from : b->to);
				}
				break;
			}
		}
	}
	return s;
}

String translate_property_text(const TranslateProperty &p) {
	if (!p.set) {
		return "none";
	}
	String s = css_serialize_length(p.x);
	if (p.z != 0.0f) {
		return s + " " + css_serialize_length(p.y) + " " + px(p.z);
	}
	// A zero y is left out (translate: 10px), as browsers serialise it.
	const bool y_zero = p.y.px == 0.0f && p.y.percent == 0.0f && !p.y.calc.is_valid();
	return y_zero ? s : s + " " + css_serialize_length(p.y);
}

String rotate_property_text(const RotateProperty &p) {
	if (!p.set) {
		return "none";
	}
	const String angle = css_format_number(p.angle) + "deg";
	if (p.axis[0] == 0.0f && p.axis[1] == 0.0f && p.axis[2] == 1.0f) {
		return angle;
	}
	if (p.axis[0] == 1.0f && p.axis[1] == 0.0f && p.axis[2] == 0.0f) {
		return "x " + angle;
	}
	if (p.axis[0] == 0.0f && p.axis[1] == 1.0f && p.axis[2] == 0.0f) {
		return "y " + angle;
	}
	return css_format_number(p.axis[0]) + " " + css_format_number(p.axis[1]) + " " + css_format_number(p.axis[2]) + " " + angle;
}

String scale_property_text(const ScaleProperty &p) {
	if (!p.set) {
		return "none";
	}
	String s = css_format_number(p.s[0]);
	if (p.s[2] != 1.0f) {
		return s + " " + css_format_number(p.s[1]) + " " + css_format_number(p.s[2]);
	}
	return p.s[1] == p.s[0] ? s : s + " " + css_format_number(p.s[1]);
}

// animation-timeline and animation-range values.
String css_serialize_timeline(const TimelineRef &p_timeline) {
	switch (p_timeline.kind) {
		case TimelineRef::AUTO:
			return "auto";
		case TimelineRef::NONE:
			return "none";
		case TimelineRef::NAMED:
			return String(p_timeline.name);
		default:
			break;
	}
	const bool is_scroll = p_timeline.kind == TimelineRef::SCROLL;
	String inner;
	if (is_scroll && p_timeline.scroller != 0) {
		inner = css_keyword_name(p_timeline.scroller, kw_timeline_scroller);
	}
	if (p_timeline.axis != 0) {
		inner += String(inner.is_empty() ? "" : " ") + css_keyword_name(p_timeline.axis, kw_timeline_axis);
	}
	if (!is_scroll && (p_timeline.inset[0].kind != Length::AUTO || p_timeline.inset[1].kind != Length::AUTO)) {
		inner += String(inner.is_empty() ? "" : " ") + css_serialize_length(p_timeline.inset[0]);
		if (!(p_timeline.inset[0] == p_timeline.inset[1])) {
			inner += " " + css_serialize_length(p_timeline.inset[1]);
		}
	}
	return String(is_scroll ? "scroll(" : "view(") + inner + ")";
}

String css_serialize_range_point(const RangePoint &p_point) {
	if (p_point.name == RangePoint::NORMAL) {
		return p_point.offset.kind == Length::AUTO ? String("normal") : css_serialize_length(p_point.offset);
	}
	String r = css_keyword_name(p_point.name, kw_range_name);
	if (p_point.offset.kind != Length::AUTO) {
		r += " " + css_serialize_length(p_point.offset);
	}
	return r;
}

String box4_text(const String v[4]) {
	if (v[0] == v[1] && v[1] == v[2] && v[2] == v[3]) {
		return v[0];
	}
	if (v[0] == v[2] && v[1] == v[3]) {
		return v[0] + " " + v[1];
	}
	if (v[1] == v[3]) {
		return v[0] + " " + v[1] + " " + v[2];
	}
	return v[0] + " " + v[1] + " " + v[2] + " " + v[3];
}

String border_side_text(const ComputedStyle &s, int i) {
	return px(s.border_width[i]) + " " + css_keyword_name(s.border_style[i], kw_border_style) + " " + css_serialize_color(s.border_color[i]);
}

String flag_set_text(uint16_t p_bits, const CssFlagKeyword *p_table, int p_count) {
	if (p_bits == 0) {
		return "normal";
	}
	String r;
	for (int i = 0; i < p_count; i++) {
		if (p_bits & p_table[i].bit) {
			r += String(r.is_empty() ? "" : " ") + p_table[i].name;
		}
	}
	return r;
}

String four_text(const Vector<String> &p_sides) {
	// The shortest form: 1 to 4 values.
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

String border_image_slice_text(const BorderImageSlice &p_slice) {
	Vector<String> sides;
	for (int i = 0; i < 4; i++) {
		sides.push_back(p_slice.value[i].percent != 0.0f ? css_format_number(p_slice.value[i].percent) + "%" : css_format_number(p_slice.value[i].px));
	}
	return four_text(sides) + (p_slice.fill ? " fill" : "");
}

String border_image_edges_text(const BorderImageEdges &p_edges) {
	Vector<String> sides;
	for (int i = 0; i < 4; i++) {
		const BorderImageEdge &e = p_edges.side[i];
		sides.push_back(e.kind == BorderImageEdge::AUTO ? String("auto") : (e.kind == BorderImageEdge::NUMBER ? css_format_number(e.number) : css_serialize_length(e.length)));
	}
	return four_text(sides);
}

String border_image_repeat_text(const ComputedStyle &s) {
	const String x = css_keyword_name(s.rare().border_image_repeat_x, kw_border_image_repeat);
	return s.rare().border_image_repeat_x == s.rare().border_image_repeat_y ? x : x + " " + css_keyword_name(s.rare().border_image_repeat_y, kw_border_image_repeat);
}

// A background-position component: Chrome keeps a written 0% (and the keyword left or top) as "0%", where a zero length is "0px".
static String bg_position_text(const Length &p_length) {
	if (p_length.kind == Length::FIXED && p_length.calc.is_null() && p_length.percent_unit && p_length.px == 0.0f && p_length.percent == 0.0f) {
		return "0%";
	}
	return css_serialize_length(p_length);
}

// The layers getComputedStyle reads: the painted ones, or what the longhands say when no layer has an image.
static const Vector<BackgroundLayer> &bg_layers_of(const ComputedStyle &s) {
	return s.background_layers.is_empty() ? s.background_layers_unpainted : s.background_layers;
}

// One value of a background longhand's list.
static String bg_layer_text(BackgroundWritten::Kind p_kind, const BackgroundLayer &l) {
	switch (p_kind) {
		case BackgroundWritten::POSITION_X:
			return bg_position_text(l.position[0]);
		case BackgroundWritten::POSITION_Y:
			return bg_position_text(l.position[1]);
		case BackgroundWritten::SIZE: {
			if (l.size_keyword == 1) {
				return "cover";
			}
			if (l.size_keyword == 2) {
				return "contain";
			}
			// `auto auto` is `auto`; any other pair prints both, a lone width as `10px auto`.
			if (l.size[0].kind == Length::AUTO && l.size[1].kind == Length::AUTO) {
				return "auto";
			}
			return css_serialize_length(l.size[0]) + " " + css_serialize_length(l.size[1]);
		}
		case BackgroundWritten::REPEAT:
			if (l.repeat_x == 0 && l.repeat_y == 1) {
				return "repeat-x";
			}
			if (l.repeat_x == 1 && l.repeat_y == 0) {
				return "repeat-y";
			}
			if (l.repeat_x == l.repeat_y) {
				return css_keyword_name(l.repeat_x, kw_bg_repeat1);
			}
			return String(css_keyword_name(l.repeat_x, kw_bg_repeat1)) + " " + css_keyword_name(l.repeat_y, kw_bg_repeat1);
		case BackgroundWritten::ORIGIN:
			return css_keyword_name(l.origin, kw_bg_box);
		case BackgroundWritten::CLIP:
			return css_keyword_name(l.clip, kw_bg_box);
		case BackgroundWritten::ATTACHMENT:
			return css_keyword_name(l.attachment, kw_bg_attachment);
		case BackgroundWritten::BLEND_MODE:
			return css_keyword_name(l.blend_mode, kw_blend_mode);
		default:
			return String();
	}
}

// A background longhand as Chrome computes it: the list it was written with, whatever the number of images, and the initial value alone
// when it was not written.
static String bg_written_text(const ComputedStyle &s, BackgroundWritten::Kind p_kind) {
	const BackgroundWritten &w = s.background_written;
	const int n = w.count[p_kind];
	if (n == 0 || w.layers.size() < n) {
		return bg_layer_text(p_kind, BackgroundLayer());
	}
	String r;
	for (int i = 0; i < n; i++) {
		r += (i ? ", " : "") + bg_layer_text(p_kind, w.layers[i]);
	}
	return r;
}

String image_source_text(const BackgroundLayer &l) {
	if (l.image_kind == BackgroundLayer::IMAGE_SHADER) {
		return shader_function_text(l.url, l.shader_args);
	}
	return l.image_kind == BackgroundLayer::IMAGE_URL ? "url(" + quote(l.url) + ")" : (l.image_kind == BackgroundLayer::IMAGE_GRADIENT ? gradient_text(l.gradient) : String("none"));
}

String shader_param_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::FLOAT:
			return css_format_number((float)p_value);
		case Variant::BOOL:
			return (bool)p_value ? "true" : "false";
		case Variant::COLOR:
			return css_serialize_color((Color)p_value);
		case Variant::VECTOR2: {
			const Vector2 v = p_value;
			return css_format_number(v.x) + " " + css_format_number(v.y);
		}
		case Variant::VECTOR3: {
			const Vector3 v = p_value;
			return css_format_number(v.x) + " " + css_format_number(v.y) + " " + css_format_number(v.z);
		}
		case Variant::VECTOR4: {
			const Vector4 v = p_value;
			return css_format_number(v.x) + " " + css_format_number(v.y) + " " + css_format_number(v.z) + " " + css_format_number(v.w);
		}
		case Variant::STRING:
			return "url(" + quote((String)p_value) + ")";
		default:
			return String(p_value);
	}
}

// shader(url("x.gdshader"), name value, ...)
String shader_function_text(const String &p_url, const Vector<ShaderParam> &p_args) {
	String r = "shader(url(" + quote(p_url) + ")";
	for (const ShaderParam &sp : p_args) {
		r += ", " + String(sp.name) + " " + shader_param_text(sp.value);
	}
	return r + ")";
}

String font_variant_text(const FontVariant &v) {
	String r;
	auto add = [&](const String &p_text) {
		r += String(r.is_empty() ? "" : " ") + p_text;
	};
	if (v.caps) {
		add(css_keyword_name(v.caps, kw_font_variant_caps));
	}
	if (v.ligatures) {
		add(flag_set_text(v.ligatures, kw_font_variant_ligatures, sizeof(kw_font_variant_ligatures) / sizeof(CssFlagKeyword)));
	}
	if (v.numeric) {
		add(flag_set_text(v.numeric, kw_font_variant_numeric, sizeof(kw_font_variant_numeric) / sizeof(CssFlagKeyword)));
	}
	if (v.east_asian) {
		add(flag_set_text(v.east_asian, kw_font_variant_east_asian, sizeof(kw_font_variant_east_asian) / sizeof(CssFlagKeyword)));
	}
	if (v.position) {
		add(css_keyword_name(v.position, kw_font_variant_position));
	}
	return r.is_empty() ? String("normal") : r;
}

String serialize_contain_intrinsic(const ContainIntrinsicSize &p_size) {
	const String value = p_size.none ? String("none") : css_format_number(p_size.px) + "px";
	return p_size.is_auto ? "auto " + value : value;
}

} // namespace

String css_serialize_property(CssProp p, const ComputedStyle &s) {
	p = css_logical_to_physical(p, s.direction == DIRECTION_RTL, s.writing_mode);
	if ((p >= CSS_PROP_OFFSET_PATH && p <= CSS_PROP_OFFSET_POSITION) || p == CSS_PROP_OFFSET) {
		return css_serialize_motion_property(p, s);
	}
	if (p >= CSS_PROP_CLIP_PATH && p <= CSS_PROP_PAINT_ORDER) {
		Vector<String> mask_images;
		for (const BackgroundLayer &l : s.mask_image) {
			mask_images.push_back(image_source_text(l));
		}
		String out;
		if (css_serialize_masking_property(p, s, out, image_source_text(s.rare().box_reflect.mask) == "none" ? String() : image_source_text(s.rare().box_reflect.mask), mask_images, image_source_text(s.rare().mask_border_source) == "none" ? String() : image_source_text(s.rare().mask_border_source))) {
			return out;
		}
	}
	if (p >= CSS_PROP_TOP && p <= CSS_PROP_LEFT) {
		return css_serialize_length(s.inset[p - CSS_PROP_TOP]);
	}
	if (p >= CSS_PROP_MARGIN_TOP && p <= CSS_PROP_MARGIN_LEFT) {
		return css_serialize_length(s.margin[p - CSS_PROP_MARGIN_TOP]);
	}
	if (p >= CSS_PROP_PADDING_TOP && p <= CSS_PROP_PADDING_LEFT) {
		return css_serialize_length(s.padding[p - CSS_PROP_PADDING_TOP]);
	}
	if (p >= CSS_PROP_BORDER_TOP_WIDTH && p <= CSS_PROP_BORDER_LEFT_WIDTH) {
		return px(s.border_width[p - CSS_PROP_BORDER_TOP_WIDTH]);
	}
	if (p >= CSS_PROP_SCROLL_MARGIN_TOP && p <= CSS_PROP_SCROLL_MARGIN_LEFT) {
		return px(s.scroll_margin[p - CSS_PROP_SCROLL_MARGIN_TOP]);
	}
	if (p >= CSS_PROP_BORDER_TOP_STYLE && p <= CSS_PROP_BORDER_LEFT_STYLE) {
		return css_keyword_name(s.border_style[p - CSS_PROP_BORDER_TOP_STYLE], kw_border_style);
	}
	if (p >= CSS_PROP_BORDER_TOP_COLOR && p <= CSS_PROP_BORDER_LEFT_COLOR) {
		return css_serialize_color(s.border_color[p - CSS_PROP_BORDER_TOP_COLOR]);
	}
	if (p >= CSS_PROP_BORDER_TOP_LEFT_RADIUS && p <= CSS_PROP_BORDER_BOTTOM_LEFT_RADIUS) {
		const BorderRadius &r = s.border_radius[p - CSS_PROP_BORDER_TOP_LEFT_RADIUS];
		String h = css_serialize_length(r.horizontal);
		return r.horizontal == r.vertical ? h : h + " " + css_serialize_length(r.vertical);
	}
	switch (p) {
		case CSS_PROP_DISPLAY:
			if (s.display_webkit_box && (s.display == DISPLAY_BLOCK || s.display == DISPLAY_INLINE_BLOCK)) {
				return s.display == DISPLAY_BLOCK ? "-webkit-box" : "-webkit-inline-box";
			}
			if (s.display_grid_lanes && (s.display == DISPLAY_GRID || s.display == DISPLAY_INLINE_GRID)) {
				return s.display == DISPLAY_GRID ? "grid-lanes" : "inline-grid-lanes";
			}
			return css_keyword_name(s.display, kw_display);
		case CSS_PROP_POSITION:
			return css_keyword_name(s.position, kw_position);
		case CSS_PROP_BOX_SIZING:
			return css_keyword_name(s.box_sizing, kw_box_sizing);
		case CSS_PROP_WIDTH:
			return css_serialize_length(s.width);
		case CSS_PROP_HEIGHT:
			return css_serialize_length(s.height);
		case CSS_PROP_MIN_WIDTH:
			return css_serialize_length(s.min_width);
		case CSS_PROP_MIN_HEIGHT:
			return css_serialize_length(s.min_height);
		case CSS_PROP_MAX_WIDTH:
			return css_serialize_length(s.max_width);
		case CSS_PROP_MAX_HEIGHT:
			return css_serialize_length(s.max_height);
		case CSS_PROP_ASPECT_RATIO: {
			if (s.aspect_ratio == 0.0f) {
				return "auto";
			}
			String r = css_format_number(s.aspect_ratio);
			return s.aspect_ratio_auto ? "auto " + r : r;
		}
		case CSS_PROP_OUTLINE_WIDTH:
			return px(s.outline_width);
		case CSS_PROP_OUTLINE_STYLE:
			return css_keyword_name(s.outline_style, kw_border_style);
		case CSS_PROP_OUTLINE_COLOR:
			return css_serialize_color(s.outline_color);
		case CSS_PROP_OUTLINE_OFFSET:
			return px(s.outline_offset);
		case CSS_PROP_OVERFLOW_X:
			return css_keyword_name(s.specified_overflow_x(), kw_overflow);
		case CSS_PROP_OVERFLOW_Y:
			return css_keyword_name(s.specified_overflow_y(), kw_overflow);
		case CSS_PROP_Z_INDEX:
			return s.z_index_auto ? String("auto") : itos(s.z_index);
		case CSS_PROP_VISIBILITY:
			return css_keyword_name(s.visibility, kw_visibility);
		case CSS_PROP_OPACITY:
			return css_format_number(s.opacity);
		case CSS_PROP_FLOAT:
			return s.float_side == 0 ? "none" : (s.float_side == 1 ? "left" : "right");
		case CSS_PROP_CLEAR:
			return css_keyword_name(s.clear, kw_clear);
		case CSS_PROP_COLOR:
			return css_serialize_color(s.color);
		case CSS_PROP_FONT_FAMILY: {
			String r;
			for (int i = 0; i < s.font_family.size(); i++) {
				const String &f = s.font_family[i];
				bool generic = css_find_keyword(f, kw_generic_families, sizeof(kw_generic_families) / sizeof(kw_generic_families[0])) >= 0;
				r += (i ? ", " : "") + (generic || is_plain_ident(f) ? f : quote(f));
			}
			return r;
		}
		case CSS_PROP_FONT_SIZE:
			return px(s.font_size);
		case CSS_PROP_FONT_WEIGHT:
			return itos(s.font_weight);
		case CSS_PROP_FONT_STYLE:
			return css_keyword_name(s.font_style, kw_font_style);
		case CSS_PROP_FONT_STRETCH:
			return css_format_number(s.font_stretch) + "%";
		case CSS_PROP_LINE_HEIGHT:
			if (s.line_height.kind == LineHeight::NORMAL) {
				return "normal";
			}
			return px(s.line_height.kind == LineHeight::NUMBER ? s.line_height.value * s.font_size : s.line_height.value);
		case CSS_PROP_LETTER_SPACING:
			return s.letter_spacing == 0.0f ? String("normal") : px(s.letter_spacing);
		case CSS_PROP_WORD_SPACING:
			return px(s.word_spacing); // `normal` is 0px in a computed value (Chrome)
		case CSS_PROP_TEXT_INDENT:
			return css_serialize_length(s.text_indent);
		case CSS_PROP_TEXT_ALIGN:
			return css_keyword_name(s.text_align, kw_text_align);
		case CSS_PROP_TEXT_ALIGN_LAST:
			return s.text_align_last == TEXT_ALIGN_START ? String("auto") : String(css_keyword_name(s.text_align_last, kw_text_align));
		case CSS_PROP_TEXT_TRANSFORM: {
			if (s.text_transform == TEXT_TRANSFORM_NONE) {
				return "none";
			}
			String out;
			for (const int bit : { s.text_transform & TEXT_TRANSFORM_CASE_MASK, s.text_transform & TEXT_TRANSFORM_FULL_WIDTH, s.text_transform & TEXT_TRANSFORM_FULL_SIZE_KANA }) {
				if (bit) {
					out += String(out.is_empty() ? "" : " ") + css_keyword_name(bit, kw_text_transform);
				}
			}
			return out;
		}
		case CSS_PROP_WHITE_SPACE_COLLAPSE:
			return css_keyword_name(s.white_space_collapse, kw_ws_collapse);
		case CSS_PROP_TEXT_WRAP_MODE:
			return css_keyword_name(s.text_wrap_mode, kw_text_wrap_mode);
		case CSS_PROP_UNICODE_BIDI:
			return css_keyword_name(s.unicode_bidi, kw_unicode_bidi);
		case CSS_PROP_WORD_BREAK:
			return css_keyword_name(s.word_break, kw_word_break);
		case CSS_PROP_LINE_BREAK:
			return css_keyword_name(s.line_break, kw_line_break);
		case CSS_PROP_OVERFLOW_WRAP:
			return css_keyword_name(s.overflow_wrap, kw_overflow_wrap);
		case CSS_PROP_DIRECTION:
			return css_keyword_name(s.direction, kw_direction);
		case CSS_PROP_WRITING_MODE:
			return css_keyword_name(s.writing_mode, kw_writing_mode);
		case CSS_PROP_TEXT_ORIENTATION:
			return css_keyword_name(s.text_orientation, kw_text_orientation);
		case CSS_PROP_TEXT_COMBINE_UPRIGHT:
			if (s.text_combine_upright <= 1) {
				return s.text_combine_upright == 0 ? "none" : "all";
			}
			return s.text_combine_upright == 2 ? String("digits") : String("digits ") + itos(s.text_combine_upright);
		case CSS_PROP_RUBY_POSITION:
			return css_keyword_name(s.ruby_position, kw_ruby_position);
		case CSS_PROP_RUBY_ALIGN:
			return css_keyword_name(s.ruby_align, kw_ruby_align);
		case CSS_PROP_RUBY_OVERHANG:
			return css_keyword_name(s.ruby_overhang, kw_ruby_overhang);
		case CSS_PROP_TEXT_EMPHASIS_STYLE: {
			if (s.text_emphasis_shape == 0) {
				return "none";
			}
			if (s.text_emphasis_shape == 6) {
				return String("\"") + s.text_emphasis_string + "\"";
			}
			return String(s.text_emphasis_filled ? "filled " : "open ") + css_keyword_name(s.text_emphasis_shape, kw_emphasis_shape);
		}
		case CSS_PROP_TEXT_EMPHASIS_COLOR:
			return css_serialize_color(s.text_emphasis_color_auto ? s.color : s.text_emphasis_color);
		case CSS_PROP_TEXT_EMPHASIS_POSITION:
			return String(s.text_emphasis_under ? "under " : "over ") + (s.text_emphasis_left ? "left" : "right");
		case CSS_PROP_TAB_SIZE:
			return itos(s.tab_size);
		case CSS_PROP_FONT_FEATURE_SETTINGS:
			return s.font_feature_settings.is_empty() ? String("normal") : s.font_feature_settings;
		case CSS_PROP_FONT_KERNING:
			return s.font_kerning ? "auto" : "none";
		case CSS_PROP_LIST_STYLE_TYPE:
			return css_counter_style_ref_text(s.list_style_type, s.list_style_ref);
		case CSS_PROP_LIST_STYLE_POSITION:
			return css_keyword_name(s.list_style_position, kw_list_style_position);
		case CSS_PROP_LIST_STYLE_IMAGE:
			return image_source_text(s.rare().list_style_image);
		case CSS_PROP_BORDER_COLLAPSE:
			return s.border_collapse ? "collapse" : "separate";
		case CSS_PROP_CAPTION_SIDE:
			return s.caption_bottom ? "bottom" : "top";
		case CSS_PROP_TABLE_LAYOUT:
			return s.table_layout_fixed ? "fixed" : "auto";
		case CSS_PROP_BORDER_SPACING:
			return s.border_spacing_h == s.border_spacing_v ? px(s.border_spacing_h) : px(s.border_spacing_h) + " " + px(s.border_spacing_v);
		case CSS_PROP_CURSOR:
			return css_cursor_name(s.cursor);
		case CSS_PROP_POINTER_EVENTS:
			return s.pointer_events ? "auto" : "none";
		case CSS_PROP_USER_SELECT:
			return css_keyword_name(s.user_select, kw_user_select);
		case CSS_PROP_INTERPOLATE_SIZE:
			return s.interpolate_size_keywords ? "allow-keywords" : "numeric-only";
		case CSS_PROP_FIELD_SIZING:
			return s.field_sizing_content ? "content" : "fixed";
		case CSS_PROP_TOUCH_ACTION: {
			if (s.touch_action == ComputedStyle::TOUCH_ACTION_AUTO) {
				return "auto";
			}
			if (s.touch_action == 0) {
				return "none";
			}
			if (s.touch_action == (ComputedStyle::TOUCH_PAN_X | ComputedStyle::TOUCH_PAN_Y | ComputedStyle::TOUCH_PINCH_ZOOM)) {
				return "manipulation";
			}
			String out;
			const struct {
				uint8_t bit;
				const char *name;
			} words[] = { { ComputedStyle::TOUCH_PAN_X, "pan-x" }, { ComputedStyle::TOUCH_PAN_Y, "pan-y" }, { ComputedStyle::TOUCH_PINCH_ZOOM, "pinch-zoom" } };
			for (const auto &w : words) {
				if (s.touch_action & w.bit) {
					out += (out.is_empty() ? "" : " ") + String(w.name);
				}
			}
			return out;
		}
		case CSS_PROP__GODOT_TEXT_RENDERING:
			return css_keyword_name(s.text_rendering, kw_text_rendering);
		case CSS_PROP_TEXT_SHADOW:
			return shadow_text(s.text_shadow, false);
		case CSS_PROP_TEXT_DECORATION_LINE: {
			if (s.text_decoration_line == 0) {
				return "none";
			}
			String r;
			if (s.text_decoration_line & TEXT_DECORATION_UNDERLINE) {
				r += "underline";
			}
			if (s.text_decoration_line & TEXT_DECORATION_OVERLINE) {
				r += String(r.is_empty() ? "" : " ") + "overline";
			}
			if (s.text_decoration_line & TEXT_DECORATION_LINE_THROUGH) {
				r += String(r.is_empty() ? "" : " ") + "line-through";
			}
			return r;
		}
		case CSS_PROP_TEXT_DECORATION_COLOR:
			return css_serialize_color(s.text_decoration_color);
		case CSS_PROP_TEXT_DECORATION_STYLE:
			return css_keyword_name(s.text_decoration_style, kw_td_style);
		case CSS_PROP_TEXT_DECORATION_THICKNESS:
			return css_serialize_length(s.text_decoration_thickness);
		case CSS_PROP_TEXT_UNDERLINE_OFFSET:
			return css_serialize_length(s.text_underline_offset);
		case CSS_PROP_TEXT_UNDERLINE_POSITION: {
			if (s.text_underline_position == 0) {
				return "auto";
			}
			String out;
			if (s.text_underline_position & TEXT_UNDERLINE_UNDER) {
				out = "under";
			} else if (s.text_underline_position & TEXT_UNDERLINE_FROM_FONT) {
				out = "from-font";
			}
			if (s.text_underline_position & (TEXT_UNDERLINE_LEFT | TEXT_UNDERLINE_RIGHT)) {
				out += String(out.is_empty() ? "" : " ") + ((s.text_underline_position & TEXT_UNDERLINE_LEFT) ? "left" : "right");
			}
			return out;
		}
		case CSS_PROP_TEXT_OVERFLOW:
			return css_keyword_name(s.text_overflow, kw_text_overflow);
		case CSS_PROP_VERTICAL_ALIGN:
			return s.vertical_align.kind == VerticalAlign::LENGTH ? css_serialize_length(s.vertical_align.length) : String(css_keyword_name(s.vertical_align.kind, kw_vertical_align));
		case CSS_PROP_BACKGROUND_COLOR:
			return css_serialize_color(s.background_color);
		case CSS_PROP_BACKGROUND_IMAGE: {
			if (bg_layers_of(s).is_empty()) {
				// `none, none` keeps both entries, which no layer is kept for.
				String r = "none";
				for (int i = 1; i < s.background_written.count[BackgroundWritten::IMAGE]; i++) {
					r += ", none";
				}
				return r;
			}
			String r;
			for (int i = 0; i < bg_layers_of(s).size(); i++) {
				const BackgroundLayer &l = bg_layers_of(s)[i];
				r += i ? ", " : "";
				r += image_source_text(l);
			}
			return r;
		}
		case CSS_PROP_BACKGROUND_POSITION_X:
			return bg_written_text(s, BackgroundWritten::POSITION_X);
		case CSS_PROP_BACKGROUND_POSITION_Y:
			return bg_written_text(s, BackgroundWritten::POSITION_Y);
		case CSS_PROP_BACKGROUND_SIZE:
			return bg_written_text(s, BackgroundWritten::SIZE);
		case CSS_PROP_BACKGROUND_REPEAT:
			return bg_written_text(s, BackgroundWritten::REPEAT);
		case CSS_PROP_BACKGROUND_ORIGIN:
			return bg_written_text(s, BackgroundWritten::ORIGIN);
		case CSS_PROP_BACKGROUND_CLIP:
			return bg_written_text(s, BackgroundWritten::CLIP);
		case CSS_PROP_BACKGROUND_ATTACHMENT:
			return bg_written_text(s, BackgroundWritten::ATTACHMENT);
		case CSS_PROP_BACKGROUND_BLEND_MODE:
			return bg_written_text(s, BackgroundWritten::BLEND_MODE);
		case CSS_PROP_BOX_SHADOW:
			return shadow_text(s.box_shadow, true);
		case CSS_PROP_TRANSFORM:
			return transform_text(s.transform);
		case CSS_PROP_FILTER:
			return filter_text(s.filter);
		case CSS_PROP_BACKDROP_FILTER:
			return filter_text(s.backdrop_filter);
		case CSS_PROP_MIX_BLEND_MODE:
			return css_keyword_name(s.mix_blend_mode, kw_blend_mode);
		case CSS_PROP_ISOLATION:
			return css_keyword_name(s.isolation_isolate ? 1 : 0, kw_isolation);
		case CSS_PROP_TRANSFORM_ORIGIN:
			return css_serialize_length(s.transform_origin[0]) + " " + css_serialize_length(s.transform_origin[1]) + (s.transform_origin_z != 0.0f ? " " + px(s.transform_origin_z) : String());
		case CSS_PROP_TRANSLATE:
			return translate_property_text(s.translate_property);
		case CSS_PROP_ROTATE:
			return rotate_property_text(s.rotate_property);
		case CSS_PROP_SCALE:
			return scale_property_text(s.scale_property);
		case CSS_PROP_PERSPECTIVE:
			return s.perspective > 0.0f ? px(s.perspective) : String("none");
		case CSS_PROP_PERSPECTIVE_ORIGIN:
			return css_serialize_length(s.perspective_origin[0]) + " " + css_serialize_length(s.perspective_origin[1]);
		case CSS_PROP_TRANSFORM_STYLE:
			return css_keyword_name(s.transform_style_preserve_3d ? 1 : 0, kw_transform_style);
		case CSS_PROP_BACKFACE_VISIBILITY:
			return css_keyword_name(s.backface_hidden ? 1 : 0, kw_backface_visibility);
		case CSS_PROP_OBJECT_FIT:
			return css_keyword_name(s.object_fit, kw_object_fit);
		case CSS_PROP_OBJECT_POSITION:
			return css_serialize_length(s.object_position[0]) + " " + css_serialize_length(s.object_position[1]);
		case CSS_PROP_FLEX_DIRECTION:
			return css_keyword_name(s.flex_direction, kw_flex_direction);
		case CSS_PROP_FLEX_WRAP:
			return css_keyword_name(s.flex_wrap, kw_flex_wrap);
		case CSS_PROP_FLEX_GROW:
			return css_format_number(s.flex_grow);
		case CSS_PROP_FLEX_SHRINK:
			return css_format_number(s.flex_shrink);
		case CSS_PROP_FLEX_BASIS:
			return css_serialize_length(s.flex_basis);
		case CSS_PROP_ORDER:
			return itos(s.order);
		case CSS_PROP_JUSTIFY_CONTENT:
			return align_text(s.justify_content);
		case CSS_PROP_ALIGN_CONTENT:
			return align_text(s.align_content);
		case CSS_PROP_ALIGN_ITEMS:
			return align_text(s.align_items);
		case CSS_PROP_ALIGN_SELF:
			return align_text(s.align_self);
		case CSS_PROP_JUSTIFY_ITEMS:
			return align_text(s.justify_items);
		case CSS_PROP_JUSTIFY_SELF:
			return align_text(s.justify_self);
		case CSS_PROP_ROW_GAP:
			return css_serialize_length(s.row_gap);
		case CSS_PROP_COLUMN_GAP:
			return css_serialize_length(s.column_gap);
		case CSS_PROP_COLUMN_COUNT:
			return s.column_count > 0 ? itos(s.column_count) : String("auto");
		case CSS_PROP_COLUMN_WIDTH:
			return css_serialize_length(s.column_width);
		case CSS_PROP_COLUMN_FILL:
			return css_keyword_name(s.column_fill, kw_column_fill);
		case CSS_PROP_GRID_LANES_DIRECTION:
			return css_keyword_name(s.grid_lanes_direction, kw_grid_lanes_direction);
		case CSS_PROP_FLOW_TOLERANCE:
			if (s.flow_tolerance.kind == Length::FIXED && s.flow_tolerance.px >= FLOW_TOLERANCE_INFINITE) {
				return "infinite";
			}
			return css_serialize_length(s.flow_tolerance);
		case CSS_PROP_COLUMN_HEIGHT:
			return css_serialize_length(s.column_height);
		case CSS_PROP_COLUMN_WRAP:
			return css_keyword_name(s.column_wrap, kw_column_wrap);
		case CSS_PROP_COLUMN_RULE_BREAK:
			return css_keyword_name(s.column_rule_break, kw_column_rule_break);
		case CSS_PROP_COLUMN_SPAN:
			return css_keyword_name(s.column_span, kw_column_span);
		case CSS_PROP_COLUMN_RULE_WIDTH:
			return px(s.column_rule_width);
		case CSS_PROP_COLUMN_RULE_STYLE:
			return css_keyword_name(s.column_rule_style, kw_border_style);
		case CSS_PROP_COLUMN_RULE_COLOR:
			return css_serialize_color(s.column_rule_color);
		case CSS_PROP_BREAK_BEFORE:
			return css_keyword_name(s.break_before, kw_break_between);
		case CSS_PROP_BREAK_AFTER:
			return css_keyword_name(s.break_after, kw_break_between);
		case CSS_PROP_BREAK_INSIDE:
			return css_keyword_name(s.break_inside, kw_break_inside);
		case CSS_PROP_ORPHANS:
			return itos(s.orphans);
		case CSS_PROP_WIDOWS:
			return itos(s.widows);
		case CSS_PROP_GRID_TEMPLATE_COLUMNS:
			return track_list_text(s.grid_template_columns);
		case CSS_PROP_GRID_TEMPLATE_ROWS:
			return track_list_text(s.grid_template_rows);
		case CSS_PROP_GRID_TEMPLATE_AREAS: {
			if (s.grid_template_areas.rows == 0) {
				return "none";
			}
			String r;
			for (int y = 0; y < s.grid_template_areas.rows; y++) {
				String row;
				for (int x = 0; x < s.grid_template_areas.columns; x++) {
					const StringName &n = s.grid_template_areas.cells[y * s.grid_template_areas.columns + x];
					row += (x ? " " : "") + (n == StringName() ? String(".") : String(n));
				}
				r += (y ? " " : "") + quote(row);
			}
			return r;
		}
		case CSS_PROP_GRID_AUTO_COLUMNS:
		case CSS_PROP_GRID_AUTO_ROWS: {
			const Vector<GridTrackSize> &l = p == CSS_PROP_GRID_AUTO_COLUMNS ? s.grid_auto_columns : s.grid_auto_rows;
			if (l.is_empty()) {
				return "auto";
			}
			String r;
			for (int i = 0; i < l.size(); i++) {
				r += (i ? " " : "") + track_size_text(l[i]);
			}
			return r;
		}
		case CSS_PROP_GRID_AUTO_FLOW: {
			String r = (s.grid_auto_flow & GRID_AUTO_FLOW_COLUMN) ? "column" : "row";
			return (s.grid_auto_flow & GRID_AUTO_FLOW_DENSE) ? r + " dense" : r;
		}
		case CSS_PROP_GRID_ROW_START:
			return grid_line_text(s.grid_row_start);
		case CSS_PROP_GRID_ROW_END:
			return grid_line_text(s.grid_row_end);
		case CSS_PROP_GRID_COLUMN_START:
			return grid_line_text(s.grid_column_start);
		case CSS_PROP_GRID_COLUMN_END:
			return grid_line_text(s.grid_column_end);
		case CSS_PROP_TRANSITION_PROPERTY:
		case CSS_PROP_TRANSITION_DURATION:
		case CSS_PROP_TRANSITION_DELAY:
		case CSS_PROP_TRANSITION_TIMING_FUNCTION:
		case CSS_PROP_TRANSITION_BEHAVIOR: {
			if (s.transitions.is_empty()) {
				TransitionDef d;
				d.property = SNAME("all");
				return p == CSS_PROP_TRANSITION_PROPERTY ? String("all") : (p == CSS_PROP_TRANSITION_TIMING_FUNCTION ? css_serialize_easing(d.easing) : (p == CSS_PROP_TRANSITION_BEHAVIOR ? String("normal") : String("0s")));
			}
			String r;
			for (int i = 0; i < s.transitions.size(); i++) {
				const TransitionDef &d = s.transitions[i];
				r += i ? ", " : "";
				switch (p) {
					case CSS_PROP_TRANSITION_PROPERTY:
						r += String(d.property);
						break;
					case CSS_PROP_TRANSITION_DURATION:
						r += time_text(d.duration);
						break;
					case CSS_PROP_TRANSITION_DELAY:
						r += time_text(d.delay);
						break;
					case CSS_PROP_TRANSITION_TIMING_FUNCTION:
						r += css_serialize_easing(d.easing);
						break;
					default:
						r += d.allow_discrete ? "allow-discrete" : "normal";
						break;
				}
			}
			return r;
		}
		case CSS_PROP_ANIMATION_NAME:
		case CSS_PROP_ANIMATION_DURATION:
		case CSS_PROP_ANIMATION_DELAY:
		case CSS_PROP_ANIMATION_ITERATION_COUNT:
		case CSS_PROP_ANIMATION_DIRECTION:
		case CSS_PROP_ANIMATION_FILL_MODE:
		case CSS_PROP_ANIMATION_PLAY_STATE:
		case CSS_PROP_ANIMATION_TIMING_FUNCTION: {
			if (s.animations.is_empty()) {
				AnimationDef d;
				switch (p) {
					case CSS_PROP_ANIMATION_NAME:
						return "none";
					case CSS_PROP_ANIMATION_ITERATION_COUNT:
						return "1";
					case CSS_PROP_ANIMATION_DIRECTION:
						return "normal";
					case CSS_PROP_ANIMATION_FILL_MODE:
						return "none";
					case CSS_PROP_ANIMATION_PLAY_STATE:
						return "running";
					case CSS_PROP_ANIMATION_TIMING_FUNCTION:
						return css_serialize_easing(d.easing);
					default:
						return "0s";
				}
			}
			String r;
			for (int i = 0; i < s.animations.size(); i++) {
				const AnimationDef &d = s.animations[i];
				r += i ? ", " : "";
				switch (p) {
					case CSS_PROP_ANIMATION_NAME:
						r += d.name == StringName() ? String("none") : String(d.name);
						break;
					case CSS_PROP_ANIMATION_DURATION:
						r += time_text(d.duration);
						break;
					case CSS_PROP_ANIMATION_DELAY:
						r += time_text(d.delay);
						break;
					case CSS_PROP_ANIMATION_ITERATION_COUNT:
						r += Math::is_inf(d.iteration_count) ? String("infinite") : css_format_number(d.iteration_count);
						break;
					case CSS_PROP_ANIMATION_DIRECTION:
						r += css_keyword_name(d.direction, kw_anim_direction);
						break;
					case CSS_PROP_ANIMATION_FILL_MODE:
						r += css_keyword_name(d.fill_mode, kw_anim_fill);
						break;
					case CSS_PROP_ANIMATION_PLAY_STATE:
						r += d.paused ? "paused" : "running";
						break;
					default:
						r += css_serialize_easing(d.easing);
						break;
				}
			}
			return r;
		}
		case CSS_PROP_CONTENT: {
			if (s.content_none) {
				return "normal";
			}
			if (s.content_items.is_empty()) {
				return quote(s.content_text);
			}
			String r;
			for (int i = 0; i < s.content_items.size(); i++) {
				const ContentItem &it = s.content_items[i];
				if (i > 0) {
					r += " ";
				}
				if (it.kind == ContentItem::TEXT) {
					r += quote(it.text);
					continue;
				}
				if (it.kind >= ContentItem::OPEN_QUOTE) {
					static const char *const names[] = { "open-quote", "close-quote", "no-open-quote", "no-close-quote" };
					r += names[it.kind - ContentItem::OPEN_QUOTE];
					continue;
				}
				if (it.kind == ContentItem::IMAGE) {
					r += it.is_gradient() ? gradient_text(it.gradient.gradient) : "url(" + quote(it.text) + ")";
					continue;
				}
				r += it.kind == ContentItem::COUNTER ? "counter(" : "counters(";
				r += String(it.name);
				if (it.kind == ContentItem::COUNTERS) {
					r += ", " + quote(it.text);
				}
				if (it.style != 3) {
					r += ", " + css_counter_style_ref_text(it.style, it.style_ref);
				}
				r += ")";
			}
			return r;
		}
		case CSS_PROP_COUNTER_RESET:
		case CSS_PROP_COUNTER_INCREMENT:
		case CSS_PROP_COUNTER_SET: {
			const Vector<CounterOp> &ops = p == CSS_PROP_COUNTER_RESET ? s.counter_reset : (p == CSS_PROP_COUNTER_INCREMENT ? s.counter_increment : s.counter_set);
			if (ops.is_empty()) {
				return "none";
			}
			String r;
			for (int i = 0; i < ops.size(); i++) {
				const CounterOp &op = ops[i];
				r += (i > 0 ? " " : "") + (op.reversed ? "reversed(" + String(op.name) + ")" : String(op.name));
				if (op.has_value) {
					r += " " + itos(op.value);
				}
			}
			return r;
		}
		case CSS_PROP_CONTENT_VISIBILITY:
			return css_keyword_name(s.content_visibility, kw_content_visibility);
		case CSS_PROP_CONTAIN: {
			// Chrome writes size, layout, style, paint in that order, strict for all four and content for the last three.
			const uint8_t c = s.contain;
			if (c == 0) {
				return "none";
			}
			if (c == (CONTAIN_SIZE | CONTAIN_LAYOUT | CONTAIN_STYLE | CONTAIN_PAINT)) {
				return "strict";
			}
			if (c == (CONTAIN_LAYOUT | CONTAIN_STYLE | CONTAIN_PAINT)) {
				return "content";
			}
			String r;
			const struct {
				uint8_t bit;
				const char *name;
			} names[] = { { CONTAIN_SIZE, "size" }, { CONTAIN_INLINE_SIZE, "inline-size" }, { CONTAIN_LAYOUT, "layout" }, { CONTAIN_STYLE, "style" }, { CONTAIN_PAINT, "paint" } };
			for (const auto &n : names) {
				if (c & n.bit) {
					r += (r.is_empty() ? "" : " ") + String(n.name);
				}
			}
			return r;
		}
		case CSS_PROP_CONTAIN_INTRINSIC_WIDTH:
			return serialize_contain_intrinsic(s.contain_intrinsic[0]);
		case CSS_PROP_CONTAIN_INTRINSIC_HEIGHT:
			return serialize_contain_intrinsic(s.contain_intrinsic[1]);
		case CSS_PROP_CONTAIN_INTRINSIC_SIZE: {
			const String a = serialize_contain_intrinsic(s.contain_intrinsic[0]);
			const String b = serialize_contain_intrinsic(s.contain_intrinsic[1]);
			return a == b ? a : a + " " + b;
		}
		case CSS_PROP_COLOR_SCHEME: {
			if ((s.color_scheme & (ComputedStyle::COLOR_SCHEME_LIGHT | ComputedStyle::COLOR_SCHEME_DARK)) == 0) {
				return "normal";
			}
			String out;
			if (s.color_scheme & ComputedStyle::COLOR_SCHEME_LIGHT) {
				out = "light";
			}
			if (s.color_scheme & ComputedStyle::COLOR_SCHEME_DARK) {
				out += out.is_empty() ? "dark" : " dark";
			}
			if (s.color_scheme & ComputedStyle::COLOR_SCHEME_ONLY) {
				out += " only";
			}
			return out;
		}
		case CSS_PROP__GODOT_EDGE_COLOR:
			return css_serialize_color(s.edge_color);
		case CSS_PROP__GODOT_FOCUS_WRAP:
			return css_keyword_name(s.focus_wrap, kw_focus_wrap);
		case CSS_PROP__GODOT_LAYER:
			return css_keyword_name(s.godot_layer, kw_godot_layer);
		case CSS_PROP_NAV_UP:
		case CSS_PROP_NAV_DOWN:
		case CSS_PROP_NAV_LEFT:
		case CSS_PROP_NAV_RIGHT: {
			const StringName &target = s.rare().nav_target.v[p - CSS_PROP_NAV_UP];
			return target == StringName() ? String("auto") : "#" + String(target);
		}
		case CSS_PROP__GODOT_HAPTIC:
			return css_keyword_name(s.haptic, kw_haptic);
		case CSS_PROP__GODOT_SOUND_HOVER:
		case CSS_PROP__GODOT_SOUND_PRESS:
		case CSS_PROP__GODOT_SOUND_FOCUS:
		case CSS_PROP__GODOT_SOUND_OPEN:
		case CSS_PROP__GODOT_SOUND_CLOSE:
		case CSS_PROP__GODOT_SOUND_CHANGE:
		case CSS_PROP__GODOT_SOUND_DRAG:
		case CSS_PROP__GODOT_SOUND_DROP:
		case CSS_PROP__GODOT_SOUND_ERROR:
		case CSS_PROP__GODOT_SOUND_TYPE: {
			const StringName &sound = s.sound[p - CSS_PROP__GODOT_SOUND_HOVER];
			if (sound == StringName()) {
				return "none";
			}
			const String text = sound;
			return text.contains("://") ? "url(" + quote(text) + ")" : text;
		}
		case CSS_PROP__GODOT_TEXT_EFFECT:
			return css_serialize_text_effects(s.text_effect);
		case CSS_PROP__GODOT_OUTLINE:
			return s.rare().godot_outline.is_none() ? String("none") : px(s.rare().godot_outline.width) + " " + css_serialize_color(s.rare().godot_outline.resolved(s.color));
		case CSS_PROP__GODOT_TYPEWRITER: {
			if (s.typewriter_interval <= 0.0f) {
				return "none";
			}
			static const char *unit_names[] = { "grapheme", "word", "line" };
			const String t = css_format_number(s.typewriter_interval) + "s";
			return s.typewriter_unit == 0 ? t : t + " " + unit_names[MIN((int)s.typewriter_unit, 2)];
		}
		case CSS_PROP__GODOT_TYPEWRITER_PAUSES: {
			if (s.typewriter_pauses.is_empty()) {
				return "none";
			}
			String r;
			for (int i = 0; i < s.typewriter_pauses.size(); i++) {
				r += String(i > 0 ? ", " : "") + quote(s.typewriter_pauses[i].chars) + " " + css_format_number(s.typewriter_pauses[i].seconds) + "s";
			}
			return r;
		}
		case CSS_PROP__GODOT_TYPEWRITER_SPEED:
			return css_format_number(s.typewriter_speed);
		case CSS_PROP__GODOT_SOUND_VOLUME:
			return String::num(s.sound_volume, 3);
		case CSS_PROP__GODOT_SOUND_PITCH:
			return s.sound_pitch_min == s.sound_pitch_max ? String::num(s.sound_pitch_min, 3) : String::num(s.sound_pitch_min, 3) + " " + String::num(s.sound_pitch_max, 3);
		case CSS_PROP_SCROLL_BEHAVIOR:
			return css_keyword_name(s.scroll_behavior, kw_scroll_behavior);
		case CSS_PROP_SCROLL_SNAP_TYPE:
			if (s.scroll_snap_axis == 0) {
				return "none";
			}
			return String(css_keyword_name(s.scroll_snap_axis, kw_snap_axis)) + (s.scroll_snap_strict ? " mandatory" : "");
		case CSS_PROP_SCROLL_SNAP_ALIGN:
			if (s.scroll_snap_align[0] == s.scroll_snap_align[1]) {
				return css_keyword_name(s.scroll_snap_align[0], kw_snap_align);
			}
			return String(css_keyword_name(s.scroll_snap_align[0], kw_snap_align)) + " " + css_keyword_name(s.scroll_snap_align[1], kw_snap_align);
		case CSS_PROP_SCROLL_SNAP_STOP:
			return css_keyword_name(s.scroll_snap_stop, kw_snap_stop);
		case CSS_PROP_SCROLL_PADDING_TOP:
		case CSS_PROP_SCROLL_PADDING_RIGHT:
		case CSS_PROP_SCROLL_PADDING_BOTTOM:
		case CSS_PROP_SCROLL_PADDING_LEFT:
			return css_serialize_length(s.rare().scroll_padding.v[p - CSS_PROP_SCROLL_PADDING_TOP]);
		case CSS_PROP_SCROLL_PADDING: {
			String v[4];
			for (int i = 0; i < 4; i++) {
				v[i] = css_serialize_length(s.rare().scroll_padding.v[i]);
			}
			return box4_text(v);
		}
		case CSS_PROP_SCROLL_MARGIN_INLINE:
		case CSS_PROP_SCROLL_MARGIN_BLOCK:
		case CSS_PROP_SCROLL_PADDING_INLINE:
		case CSS_PROP_SCROLL_PADDING_BLOCK: {
			// The shorthand of two logical sides: each is read from the physical side it is for this element's direction and writing mode.
			const bool inline_axis = p == CSS_PROP_SCROLL_MARGIN_INLINE || p == CSS_PROP_SCROLL_PADDING_INLINE;
			const bool margin = p == CSS_PROP_SCROLL_MARGIN_INLINE || p == CSS_PROP_SCROLL_MARGIN_BLOCK;
			String v[2];
			for (int i = 0; i < 2; i++) {
				const CssProp logical = margin ? (inline_axis ? (i == 0 ? CSS_PROP_SCROLL_MARGIN_INLINE_START : CSS_PROP_SCROLL_MARGIN_INLINE_END) : (i == 0 ? CSS_PROP_SCROLL_MARGIN_BLOCK_START : CSS_PROP_SCROLL_MARGIN_BLOCK_END))
											   : (inline_axis ? (i == 0 ? CSS_PROP_SCROLL_PADDING_INLINE_START : CSS_PROP_SCROLL_PADDING_INLINE_END) : (i == 0 ? CSS_PROP_SCROLL_PADDING_BLOCK_START : CSS_PROP_SCROLL_PADDING_BLOCK_END));
				v[i] = css_serialize_property(logical, s);
			}
			return v[0] == v[1] ? v[0] : v[0] + " " + v[1];
		}
		case CSS_PROP_OVERFLOW_ANCHOR:
			return css_keyword_name(s.overflow_anchor, kw_overflow_anchor);
		case CSS_PROP__GODOT_SCROLL_FOLLOW:
			return css_keyword_name(s.scroll_follow, kw_scroll_follow);
		case CSS_PROP_OVERSCROLL_BEHAVIOR_X:
			return css_keyword_name(s.overscroll_behavior[0], kw_overscroll);
		case CSS_PROP_OVERSCROLL_BEHAVIOR_Y:
			return css_keyword_name(s.overscroll_behavior[1], kw_overscroll);
		case CSS_PROP_OVERSCROLL_BEHAVIOR:
			if (s.overscroll_behavior[0] == s.overscroll_behavior[1]) {
				return css_keyword_name(s.overscroll_behavior[0], kw_overscroll);
			}
			return String(css_keyword_name(s.overscroll_behavior[0], kw_overscroll)) + " " + css_keyword_name(s.overscroll_behavior[1], kw_overscroll);
		case CSS_PROP_SCROLLBAR_WIDTH:
			return css_keyword_name(s.scrollbar_width, kw_scrollbar_width);
		case CSS_PROP_SCROLLBAR_COLOR:
			if (s.scrollbar_color_auto) {
				return "auto";
			}
			return css_serialize_color(s.scrollbar_thumb_color) + " " + css_serialize_color(s.scrollbar_track_color);
		case CSS_PROP_SCROLLBAR_GUTTER:
			if (!(s.scrollbar_gutter & ComputedStyle::SCROLLBAR_GUTTER_STABLE)) {
				return "auto";
			}
			return (s.scrollbar_gutter & ComputedStyle::SCROLLBAR_GUTTER_BOTH_EDGES) ? "stable both-edges" : "stable";
		case CSS_PROP_SCROLL_TIMELINE_NAME:
			return s.scroll_timeline_name == StringName() ? String("none") : String(s.scroll_timeline_name);
		case CSS_PROP_VIEW_TIMELINE_NAME:
			return s.view_timeline_name == StringName() ? String("none") : String(s.view_timeline_name);
		case CSS_PROP_SCROLL_TIMELINE_AXIS:
			return css_keyword_name(s.scroll_timeline_axis, kw_timeline_axis);
		case CSS_PROP_VIEW_TIMELINE_AXIS:
			return css_keyword_name(s.view_timeline_axis, kw_timeline_axis);
		case CSS_PROP_VIEW_TIMELINE_INSET:
			return s.rare().view_timeline_inset.v[0] == s.rare().view_timeline_inset.v[1] ? css_serialize_length(s.rare().view_timeline_inset.v[0]) : css_serialize_length(s.rare().view_timeline_inset.v[0]) + " " + css_serialize_length(s.rare().view_timeline_inset.v[1]);
		case CSS_PROP_SCROLL_TIMELINE:
			return (s.scroll_timeline_name == StringName() ? String("none") : String(s.scroll_timeline_name)) + " " + css_keyword_name(s.scroll_timeline_axis, kw_timeline_axis);
		case CSS_PROP_VIEW_TIMELINE:
			return (s.view_timeline_name == StringName() ? String("none") : String(s.view_timeline_name)) + " " + css_keyword_name(s.view_timeline_axis, kw_timeline_axis) + " " + css_serialize_length(s.rare().view_timeline_inset.v[0]) + (s.rare().view_timeline_inset.v[0] == s.rare().view_timeline_inset.v[1] ? String() : " " + css_serialize_length(s.rare().view_timeline_inset.v[1]));
		case CSS_PROP_TIMELINE_SCOPE: {
			if (s.timeline_scope.is_empty()) {
				return "none";
			}
			String r;
			for (int i = 0; i < s.timeline_scope.size(); i++) {
				r += (i ? ", " : "") + String(s.timeline_scope[i]);
			}
			return r;
		}
		case CSS_PROP_ANIMATION_TIMELINE:
		case CSS_PROP_ANIMATION_RANGE_START:
		case CSS_PROP_ANIMATION_RANGE_END:
		case CSS_PROP_ANIMATION_RANGE: {
			String r;
			const int n = MAX(1, (int)s.animations.size());
			for (int i = 0; i < n; i++) {
				const AnimationDef d = s.animations.is_empty() ? AnimationDef() : s.animations[i];
				r += i ? ", " : "";
				if (p == CSS_PROP_ANIMATION_TIMELINE) {
					r += css_serialize_timeline(d.timeline);
				} else if (p == CSS_PROP_ANIMATION_RANGE_START) {
					r += css_serialize_range_point(d.range_start);
				} else if (p == CSS_PROP_ANIMATION_RANGE_END) {
					r += css_serialize_range_point(d.range_end);
				} else {
					r += css_serialize_range_point(d.range_start) + " " + css_serialize_range_point(d.range_end);
				}
			}
			return r;
		}
		case CSS_PROP__GODOT_HOLD_DURATION:
			return String::num(s.hold_duration, 3) + "s";
		case CSS_PROP__GODOT_FOCUS_GROUP: {
			if (!(s.focus_group & ComputedStyle::FOCUS_GROUP)) {
				return "none";
			}
			String r = "group";
			if (s.focus_group & ComputedStyle::FOCUS_GROUP_EXIT_UP) {
				r += " up";
			}
			if (s.focus_group & ComputedStyle::FOCUS_GROUP_EXIT_DOWN) {
				r += " down";
			}
			if (s.focus_group & ComputedStyle::FOCUS_GROUP_EXIT_LEFT) {
				r += " left";
			}
			if (s.focus_group & ComputedStyle::FOCUS_GROUP_EXIT_RIGHT) {
				r += " right";
			}
			return r;
		}
		case CSS_PROP_CONTAINER_TYPE:
			if (s.container_anchored) {
				return s.container_type == CONTAINER_NORMAL ? String("anchored") : String(css_keyword_name(s.container_type, kw_container_type)) + " anchored";
			}
			return css_keyword_name(s.container_type, kw_container_type);
		case CSS_PROP_APPEARANCE:
			return css_keyword_name(s.appearance == 3 ? 0 : s.appearance, kw_appearance);
		case CSS_PROP_RESIZE:
			return css_keyword_name(s.resize, kw_resize);
		case CSS_PROP_ACCENT_COLOR:
			return s.accent_auto ? String("auto") : css_serialize_color(s.accent_color);
		case CSS_PROP_CARET_COLOR:
			return s.caret_auto ? String("auto") : css_serialize_color(s.caret_color);
		case CSS_PROP_CONTAINER_NAME: {
			if (s.container_names.is_empty()) {
				return "none";
			}
			String r;
			for (int i = 0; i < s.container_names.size(); i++) {
				r += (i ? " " : "") + String(s.container_names[i]);
			}
			return r;
		}
		case CSS_PROP_ANCHOR_SCOPE: {
			if (s.anchor_scope_all) {
				return "all";
			}
			if (s.anchor_scope_names.is_empty()) {
				return "none";
			}
			String r;
			for (int i = 0; i < s.anchor_scope_names.size(); i++) {
				r += (i ? ", " : "") + String(s.anchor_scope_names[i]);
			}
			return r;
		}
		case CSS_PROP_ANCHOR_NAME: {
			if (s.anchor_names.is_empty()) {
				return "none";
			}
			String r;
			for (int i = 0; i < s.anchor_names.size(); i++) {
				r += (i ? ", " : "") + String(s.anchor_names[i]);
			}
			return r;
		}
		case CSS_PROP_POSITION_ANCHOR:
			return s.position_anchor_none ? String("none") : (s.position_anchor.is_empty() ? String(s.position_anchor_auto ? "auto" : "normal") : String(s.position_anchor));
		case CSS_PROP_POSITION_AREA:
			return css_serialize_position_area(s.position_area);
		case CSS_PROP_POSITION_TRY_FALLBACKS:
			return css_serialize_position_try_fallbacks(s.position_try_fallbacks);
		case CSS_PROP_POSITION_TRY_ORDER: {
			static const char *const names[] = { "normal", "most-width", "most-height", "most-block-size", "most-inline-size" };
			return names[MIN((int)s.position_try_order, 4)];
		}
		case CSS_PROP_POSITION_VISIBILITY: {
			if (s.position_visibility == ComputedStyle::POSITION_VISIBILITY_ALWAYS) {
				return "always";
			}
			String r;
			if (s.position_visibility & ComputedStyle::POSITION_VISIBILITY_ANCHORS_VALID) {
				r += "anchors-valid";
			}
			if (s.position_visibility & ComputedStyle::POSITION_VISIBILITY_ANCHORS_VISIBLE) {
				r += (r.is_empty() ? "" : " ") + String("anchors-visible");
			}
			if (s.position_visibility & ComputedStyle::POSITION_VISIBILITY_NO_OVERFLOW) {
				r += (r.is_empty() ? "" : " ") + String("no-overflow");
			}
			return r;
		}
		case CSS_PROP_POSITION_TRY: {
			const String order = css_serialize_property(CSS_PROP_POSITION_TRY_ORDER, s);
			const String fb = css_serialize_property(CSS_PROP_POSITION_TRY_FALLBACKS, s);
			return s.position_try_order == 0 ? fb : order + " " + fb;
		}
		case CSS_PROP_VIEW_TRANSITION_NAME:
			return s.view_transition_name == StringName() ? String("none") : String(s.view_transition_name);
		case CSS_PROP_CONTAINER: {
			const String name = css_serialize_property(CSS_PROP_CONTAINER_NAME, s);
			return s.container_type == CONTAINER_NORMAL && !s.container_anchored ? name : name + " / " + css_serialize_property(CSS_PROP_CONTAINER_TYPE, s);
		}

		// ---- Shorthands ----
		case CSS_PROP_MARGIN: {
			String v[4];
			for (int i = 0; i < 4; i++) {
				v[i] = css_serialize_length(s.margin[i]);
			}
			return box4_text(v);
		}
		case CSS_PROP_PADDING: {
			String v[4];
			for (int i = 0; i < 4; i++) {
				v[i] = css_serialize_length(s.padding[i]);
			}
			return box4_text(v);
		}
		case CSS_PROP_INSET: {
			String v[4];
			for (int i = 0; i < 4; i++) {
				v[i] = css_serialize_length(s.inset[i]);
			}
			return box4_text(v);
		}
		case CSS_PROP_MARGIN_INLINE:
		case CSS_PROP_MARGIN_BLOCK:
		case CSS_PROP_PADDING_INLINE:
		case CSS_PROP_PADDING_BLOCK:
		case CSS_PROP_INSET_INLINE:
		case CSS_PROP_INSET_BLOCK:
		case CSS_PROP_BORDER_INLINE_WIDTH:
		case CSS_PROP_BORDER_BLOCK_WIDTH:
		case CSS_PROP_BORDER_INLINE_STYLE:
		case CSS_PROP_BORDER_BLOCK_STYLE:
		case CSS_PROP_BORDER_INLINE_COLOR:
		case CSS_PROP_BORDER_BLOCK_COLOR: {
			// The two sides of an axis, start then end (each follows the direction and writing mode as its longhand does); one
			// value when they match.
			const CssPropertyInfo &info = css_property_info(p);
			const String a = css_serialize_property((CssProp)css_shorthand_longhands[info.longhand_start], s);
			const String b = css_serialize_property((CssProp)css_shorthand_longhands[info.longhand_start + 1], s);
			return a == b ? a : a + " " + b;
		}
		case CSS_PROP_SCROLL_MARGIN: {
			String v[4];
			for (int i = 0; i < 4; i++) {
				v[i] = px(s.scroll_margin[i]);
			}
			return box4_text(v);
		}
		case CSS_PROP_BORDER_WIDTH: {
			String v[4];
			for (int i = 0; i < 4; i++) {
				v[i] = px(s.border_width[i]);
			}
			return box4_text(v);
		}
		case CSS_PROP_BORDER_STYLE: {
			String v[4];
			for (int i = 0; i < 4; i++) {
				v[i] = css_keyword_name(s.border_style[i], kw_border_style);
			}
			return box4_text(v);
		}
		case CSS_PROP_BORDER_COLOR: {
			String v[4];
			for (int i = 0; i < 4; i++) {
				v[i] = css_serialize_color(s.border_color[i]);
			}
			return box4_text(v);
		}
		case CSS_PROP_BORDER_TOP:
			return border_side_text(s, 0);
		case CSS_PROP_BORDER_RIGHT:
			return border_side_text(s, 1);
		case CSS_PROP_BORDER_BOTTOM:
			return border_side_text(s, 2);
		case CSS_PROP_BORDER_LEFT:
			return border_side_text(s, 3);
		case CSS_PROP_BORDER: {
			String t = border_side_text(s, 0);
			for (int i = 1; i < 4; i++) {
				if (border_side_text(s, i) != t) {
					return String();
				}
			}
			return t;
		}
		case CSS_PROP_BORDER_RADIUS: {
			String h[4], v[4];
			bool same = true;
			for (int i = 0; i < 4; i++) {
				h[i] = css_serialize_length(s.border_radius[i].horizontal);
				v[i] = css_serialize_length(s.border_radius[i].vertical);
				same = same && h[i] == v[i];
			}
			return same ? box4_text(h) : box4_text(h) + " / " + box4_text(v);
		}
		case CSS_PROP_OUTLINE:
			return px(s.outline_width) + " " + css_keyword_name(s.outline_style, kw_border_style) + " " + css_serialize_color(s.outline_color);
		case CSS_PROP_COLUMN_RULE:
			return px(s.column_rule_width) + " " + css_keyword_name(s.column_rule_style, kw_border_style) + " " + css_serialize_color(s.column_rule_color);
		case CSS_PROP_COLUMNS:
			return css_serialize_length(s.column_width) + " " + (s.column_count > 0 ? itos(s.column_count) : String("auto"));
		case CSS_PROP_GAP:
		case CSS_PROP_GRID_GAP: {
			String r = css_serialize_length(s.row_gap), c = css_serialize_length(s.column_gap);
			return r == c ? r : r + " " + c;
		}
		case CSS_PROP_OVERFLOW: {
			String x = css_keyword_name(s.specified_overflow_x(), kw_overflow), y = css_keyword_name(s.specified_overflow_y(), kw_overflow);
			return x == y ? x : x + " " + y;
		}
		case CSS_PROP_FLEX:
			return css_format_number(s.flex_grow) + " " + css_format_number(s.flex_shrink) + " " + css_serialize_length(s.flex_basis);
		case CSS_PROP_FLEX_FLOW:
			return String(css_keyword_name(s.flex_direction, kw_flex_direction)) + " " + css_keyword_name(s.flex_wrap, kw_flex_wrap);
		case CSS_PROP_PLACE_CONTENT:
			return align_text(s.align_content) + " " + align_text(s.justify_content);
		case CSS_PROP_PLACE_ITEMS:
			return align_text(s.align_items) + " " + align_text(s.justify_items);
		case CSS_PROP_PLACE_SELF:
			return align_text(s.align_self) + " " + align_text(s.justify_self);
		case CSS_PROP_LIST_STYLE:
			return css_counter_style_ref_text(s.list_style_type, s.list_style_ref) + " " + css_keyword_name(s.list_style_position, kw_list_style_position) + " " + image_source_text(s.rare().list_style_image);
		case CSS_PROP_WHITE_SPACE: {
			bool nowrap = s.text_wrap_mode == TEXT_NOWRAP;
			switch (s.white_space_collapse) {
				case WS_COLLAPSE:
					return nowrap ? "nowrap" : "normal";
				case WS_PRESERVE:
					return nowrap ? "pre" : "pre-wrap";
				case WS_PRESERVE_BREAKS:
					return nowrap ? "preserve-breaks nowrap" : "pre-line";
				case WS_BREAK_SPACES:
					return nowrap ? "break-spaces nowrap" : "break-spaces";
			}
			return "normal";
		}
		case CSS_PROP_TEXT_DECORATION:
			return css_serialize_property(CSS_PROP_TEXT_DECORATION_LINE, s) + " " + css_serialize_property(CSS_PROP_TEXT_DECORATION_STYLE, s) + " " + css_serialize_color(s.text_decoration_color);
		case CSS_PROP_BACKGROUND_POSITION: {
			// One `x y` pair per entry of the longer list, the shorter one cycling.
			const BackgroundWritten &w = s.background_written;
			const int nx = w.layers.size() < w.count[BackgroundWritten::POSITION_X] ? 0 : w.count[BackgroundWritten::POSITION_X];
			const int ny = w.layers.size() < w.count[BackgroundWritten::POSITION_Y] ? 0 : w.count[BackgroundWritten::POSITION_Y];
			const int n = MAX(MAX(nx, ny), 1);
			String r;
			for (int i = 0; i < n; i++) {
				const BackgroundLayer &lx = nx ? w.layers[i % nx] : BackgroundLayer();
				const BackgroundLayer &ly = ny ? w.layers[i % ny] : BackgroundLayer();
				r += (i ? ", " : "") + bg_position_text(lx.position[0]) + " " + bg_position_text(ly.position[1]);
			}
			return r;
		}
		case CSS_PROP_GRID_ROW:
			return grid_line_text(s.grid_row_start) + " / " + grid_line_text(s.grid_row_end);
		case CSS_PROP_GRID_COLUMN:
			return grid_line_text(s.grid_column_start) + " / " + grid_line_text(s.grid_column_end);
		case CSS_PROP_BORDER_IMAGE_SOURCE:
			return image_source_text(s.rare().border_image_source);
		case CSS_PROP_BORDER_IMAGE_SLICE:
			return border_image_slice_text(s.rare().border_image_slice);
		case CSS_PROP_BORDER_IMAGE_WIDTH:
			return border_image_edges_text(s.rare().border_image_width);
		case CSS_PROP_BORDER_IMAGE_OUTSET:
			return border_image_edges_text(s.rare().border_image_outset);
		case CSS_PROP_BORDER_IMAGE_REPEAT:
			return border_image_repeat_text(s);
		case CSS_PROP_MASK_BORDER:
			return (image_source_text(s.rare().mask_border_source) == "none" ? String("none") : image_source_text(s.rare().mask_border_source)) + " " + css_serialize_box_image_geometry(s.rare().mask_border) + (s.rare().mask_border_mode == 1 ? String(" luminance") : String());
		case CSS_PROP_BORDER_IMAGE:
			return image_source_text(s.rare().border_image_source) + " " + border_image_slice_text(s.rare().border_image_slice) + " / " + border_image_edges_text(s.rare().border_image_width) + " / " + border_image_edges_text(s.rare().border_image_outset) + " " + border_image_repeat_text(s);
		case CSS_PROP_FORCED_COLOR_ADJUST:
			return css_keyword_name(s.forced_color_adjust, kw_forced_color_adjust);
		case CSS_PROP_FILL:
		case CSS_PROP_STROKE: {
			const SvgPaint &paint = p == CSS_PROP_FILL ? s.fill : s.stroke;
			switch (paint.kind) {
				case SvgPaint::PAINT_NONE:
					return "none";
				case SvgPaint::PAINT_CURRENT_COLOR:
					return "currentcolor";
				case SvgPaint::PAINT_URL:
					return "url(\"" + paint.url + "\")";
				default:
					return css_serialize_color(paint.color);
			}
		}
		case CSS_PROP_STROKE_WIDTH:
			return css_format_number(s.stroke_width) + "px";
		case CSS_PROP_FILL_OPACITY:
			return css_format_number(s.fill_opacity);
		case CSS_PROP_STROKE_OPACITY:
			return css_format_number(s.stroke_opacity);
		case CSS_PROP_STROKE_LINECAP:
			return css_keyword_name(s.stroke_linecap, kw_stroke_linecap);
		case CSS_PROP_STROKE_LINEJOIN:
			return css_keyword_name(s.stroke_linejoin, kw_stroke_linejoin);
		case CSS_PROP_FILL_RULE:
			return css_keyword_name(s.fill_rule, kw_fill_rule);
		case CSS_PROP_CLIP_RULE:
			return css_keyword_name(s.clip_rule, kw_fill_rule);
		case CSS_PROP_STROKE_MITERLIMIT:
			return css_format_number(s.stroke_miterlimit);
		case CSS_PROP_STROKE_DASHOFFSET:
			return css_format_number(s.stroke_dashoffset) + "px";
		case CSS_PROP_STROKE_DASHARRAY: {
			if (s.stroke_dasharray.is_empty()) {
				return "none";
			}
			String out;
			for (int i = 0; i < s.stroke_dasharray.size(); i++) {
				out += (i ? ", " : "") + css_format_number(s.stroke_dasharray[i]);
			}
			return out;
		}
		case CSS_PROP_IMAGE_RENDERING:
			return css_keyword_name(s.image_rendering, kw_image_rendering);
		case CSS_PROP__GODOT_STYLEBOX:
			return s.godot_stylebox.is_empty() ? String("none") : "url(" + quote(s.godot_stylebox) + ")";
		case CSS_PROP__GODOT_MATERIAL:
			return s.godot_material.is_empty() ? String("none") : "url(" + quote(s.godot_material) + ")";
		case CSS_PROP__GODOT_SHADER_PARAMS: {
			if (s.godot_shader_params.is_empty()) {
				return "none";
			}
			String r;
			for (int i = 0; i < s.godot_shader_params.size(); i++) {
				r += String(i ? ", " : "") + String(s.godot_shader_params[i].name) + " " + shader_param_text(s.godot_shader_params[i].value);
			}
			return r;
		}
		case CSS_PROP__GODOT_MATERIAL_MARGIN:
			return px(s.godot_material_margin);
		case CSS_PROP_FONT_VARIATION_SETTINGS:
			return s.font_variation_settings.is_empty() ? String("normal") : s.font_variation_settings;
		case CSS_PROP_FONT_VARIANT_CAPS:
			return css_keyword_name(s.font_variant.caps, kw_font_variant_caps);
		case CSS_PROP_FONT_VARIANT_POSITION:
			return css_keyword_name(s.font_variant.position, kw_font_variant_position);
		case CSS_PROP_FONT_VARIANT_LIGATURES:
			return flag_set_text(s.font_variant.ligatures, kw_font_variant_ligatures, sizeof(kw_font_variant_ligatures) / sizeof(CssFlagKeyword));
		case CSS_PROP_FONT_VARIANT_NUMERIC:
			return flag_set_text(s.font_variant.numeric, kw_font_variant_numeric, sizeof(kw_font_variant_numeric) / sizeof(CssFlagKeyword));
		case CSS_PROP_FONT_VARIANT_EAST_ASIAN:
			return flag_set_text(s.font_variant.east_asian, kw_font_variant_east_asian, sizeof(kw_font_variant_east_asian) / sizeof(CssFlagKeyword));
		case CSS_PROP_FONT_VARIANT:
			return font_variant_text(s.font_variant);
		case CSS_PROP_TEXT_WRAP_STYLE:
			return css_keyword_name(s.text_wrap_style, kw_text_wrap_style);
		case CSS_PROP_TEXT_WRAP:
			return s.text_wrap_style == 0 ? String(css_keyword_name(s.text_wrap_mode, kw_text_wrap_mode)) : String(css_keyword_name(s.text_wrap_mode, kw_text_wrap_mode)) + " " + css_keyword_name(s.text_wrap_style, kw_text_wrap_style);
		case CSS_PROP_BOX_DECORATION_BREAK:
			return css_keyword_name(s.box_decoration_break, kw_box_decoration_break);
		case CSS_PROP_HYPHENS:
			return css_keyword_name(s.hyphens, kw_hyphens);
		case CSS_PROP_QUOTES: {
			if (s.quotes_mode == 1) {
				return "none";
			}
			if (s.quotes_mode == 0) {
				return "auto";
			}
			String r;
			for (int i = 0; i < s.quotes.size(); i++) {
				r += (i > 0 ? " " : "") + quote(s.quotes[i]);
			}
			return r;
		}
		case CSS_PROP_HYPHENATE_CHARACTER:
			return s.hyphenate_character.is_empty() ? String("auto") : quote(s.hyphenate_character);
		case CSS_PROP_HYPHENATE_LIMIT_CHARS: {
			auto one = [](int p_v) { return p_v == 0 ? String("auto") : itos(p_v); };
			if (s.hyphenate_limit_before == 0 && s.hyphenate_limit_after == 0) {
				return one(s.hyphenate_limit_word);
			}
			if (s.hyphenate_limit_after == 0 || s.hyphenate_limit_after == s.hyphenate_limit_before) {
				return one(s.hyphenate_limit_word) + " " + one(s.hyphenate_limit_before);
			}
			return one(s.hyphenate_limit_word) + " " + one(s.hyphenate_limit_before) + " " + one(s.hyphenate_limit_after);
		}
		case CSS_PROP__WEBKIT_LINE_CLAMP:
			return s.line_clamp > 0 ? itos(s.line_clamp) : String("none");
		case CSS_PROP__WEBKIT_BOX_ORIENT:
			return s.box_orient ? "vertical" : "horizontal";
		default:
			return String();
	}
}

// Every keyword of every table in css_keyword_tables.h, once each, in table order: the vocabulary an editor probes with
// css_declaration_is_valid() to learn which keywords a property takes (language/lang_values.cpp). A table added to the header must be
// listed here; the language tests read the header and fail when one is missing.
Vector<String> css_get_keyword_vocabulary() {
	Vector<String> out;
	HashSet<String> seen;
#define CSS_VOCAB_TABLE(m_table) \
	for (const CssKeyword &k : m_table) { \
		if (!seen.has(k.name)) { \
			seen.insert(k.name); \
			out.push_back(k.name); \
		} \
	}
	CSS_VOCAB_TABLE(kw_display)
	CSS_VOCAB_TABLE(kw_position)
	CSS_VOCAB_TABLE(kw_box_sizing)
	CSS_VOCAB_TABLE(kw_overflow)
	CSS_VOCAB_TABLE(kw_visibility)
	CSS_VOCAB_TABLE(kw_border_style)
	CSS_VOCAB_TABLE(kw_font_style)
	CSS_VOCAB_TABLE(kw_text_align)
	CSS_VOCAB_TABLE(kw_text_transform)
	CSS_VOCAB_TABLE(kw_ws_collapse)
	CSS_VOCAB_TABLE(kw_text_wrap_mode)
	CSS_VOCAB_TABLE(kw_unicode_bidi)
	CSS_VOCAB_TABLE(kw_line_break)
	CSS_VOCAB_TABLE(kw_word_break)
	CSS_VOCAB_TABLE(kw_overflow_wrap)
	CSS_VOCAB_TABLE(kw_direction)
	CSS_VOCAB_TABLE(kw_writing_mode)
	CSS_VOCAB_TABLE(kw_text_orientation)
	CSS_VOCAB_TABLE(kw_emphasis_shape)
	CSS_VOCAB_TABLE(kw_ruby_position)
	CSS_VOCAB_TABLE(kw_ruby_align)
	CSS_VOCAB_TABLE(kw_ruby_overhang)
	CSS_VOCAB_TABLE(kw_content_visibility)
	CSS_VOCAB_TABLE(kw_contain)
	CSS_VOCAB_TABLE(kw_container_type)
	CSS_VOCAB_TABLE(kw_text_overflow)
	CSS_VOCAB_TABLE(kw_float)
	CSS_VOCAB_TABLE(kw_clear)
	CSS_VOCAB_TABLE(kw_vertical_align)
	CSS_VOCAB_TABLE(kw_list_style_type)
	CSS_VOCAB_TABLE(kw_list_style_position)
	CSS_VOCAB_TABLE(kw_cursor)
	CSS_VOCAB_TABLE(kw_user_select)
	CSS_VOCAB_TABLE(kw_interpolate_size)
	CSS_VOCAB_TABLE(kw_field_sizing)
	CSS_VOCAB_TABLE(kw_appearance)
	CSS_VOCAB_TABLE(kw_resize)
	CSS_VOCAB_TABLE(kw_text_rendering)
	CSS_VOCAB_TABLE(kw_focus_wrap)
	CSS_VOCAB_TABLE(kw_godot_layer)
	CSS_VOCAB_TABLE(kw_overflow_anchor)
	CSS_VOCAB_TABLE(kw_scroll_follow)
	CSS_VOCAB_TABLE(kw_haptic)
	CSS_VOCAB_TABLE(kw_scroll_behavior)
	CSS_VOCAB_TABLE(kw_snap_axis)
	CSS_VOCAB_TABLE(kw_snap_strict)
	CSS_VOCAB_TABLE(kw_snap_align)
	CSS_VOCAB_TABLE(kw_snap_stop)
	CSS_VOCAB_TABLE(kw_overscroll)
	CSS_VOCAB_TABLE(kw_scrollbar_width)
	CSS_VOCAB_TABLE(kw_timeline_axis)
	CSS_VOCAB_TABLE(kw_timeline_scroller)
	CSS_VOCAB_TABLE(kw_range_name)
	CSS_VOCAB_TABLE(kw_forced_color_adjust)
	CSS_VOCAB_TABLE(kw_image_rendering)
	CSS_VOCAB_TABLE(kw_blend_mode)
	CSS_VOCAB_TABLE(kw_isolation)
	CSS_VOCAB_TABLE(kw_transform_style)
	CSS_VOCAB_TABLE(kw_backface_visibility)
	CSS_VOCAB_TABLE(kw_text_wrap_style)
	CSS_VOCAB_TABLE(kw_column_fill)
	CSS_VOCAB_TABLE(kw_column_span)
	CSS_VOCAB_TABLE(kw_break_between)
	CSS_VOCAB_TABLE(kw_break_inside)
	CSS_VOCAB_TABLE(kw_box_decoration_break)
	CSS_VOCAB_TABLE(kw_hyphens)
	CSS_VOCAB_TABLE(kw_border_image_repeat)
	CSS_VOCAB_TABLE(kw_box_orient)
	CSS_VOCAB_TABLE(kw_font_variant_caps)
	CSS_VOCAB_TABLE(kw_font_variant_position)
	CSS_VOCAB_TABLE(kw_stroke_linecap)
	CSS_VOCAB_TABLE(kw_stroke_linejoin)
	CSS_VOCAB_TABLE(kw_fill_rule)
	CSS_VOCAB_TABLE(kw_object_fit)
	CSS_VOCAB_TABLE(kw_flex_direction)
	CSS_VOCAB_TABLE(kw_flex_wrap)
	CSS_VOCAB_TABLE(kw_bg_box)
	CSS_VOCAB_TABLE(kw_bg_attachment)
	CSS_VOCAB_TABLE(kw_bg_repeat1)
	CSS_VOCAB_TABLE(kw_td_style)
	CSS_VOCAB_TABLE(kw_anim_direction)
	CSS_VOCAB_TABLE(kw_anim_fill)
	CSS_VOCAB_TABLE(kw_generic_families)
	CSS_VOCAB_TABLE(kw_align)
	CSS_VOCAB_TABLE(kw_column_wrap)
	CSS_VOCAB_TABLE(kw_column_rule_break)
	CSS_VOCAB_TABLE(kw_grid_lanes_direction)
#undef CSS_VOCAB_TABLE
	// The flag tables (font-variant-ligatures and the like) are a different struct with the same word first.
#define CSS_VOCAB_FLAGS(m_table) \
	for (const CssFlagKeyword &k : m_table) { \
		if (!seen.has(k.name)) { \
			seen.insert(k.name); \
			out.push_back(k.name); \
		} \
	}
	CSS_VOCAB_FLAGS(kw_font_variant_ligatures)
	CSS_VOCAB_FLAGS(kw_font_variant_numeric)
	CSS_VOCAB_FLAGS(kw_font_variant_east_asian)
#undef CSS_VOCAB_FLAGS
	return out;
}

// ---- color-mix() as Chrome writes it ----

namespace {

// The tokens p_tokens[p_from, p_to) with the whitespace at both ends cut off.
void color_mix_trim(const CssToken *p_tokens, int &r_from, int &r_to) {
	while (r_from < r_to && p_tokens[r_from].type == CSS_TOKEN_WHITESPACE) {
		r_from++;
	}
	while (r_to > r_from && p_tokens[r_to - 1].type == CSS_TOKEN_WHITESPACE) {
		r_to--;
	}
}

// One colour of a mix. A named colour keeps its name (a computed value has it as rgb()), currentcolor stays the keyword, a nested mix is
// written the same way, a legacy colour is rgb()/rgba(), and a colour in a space of its own (lab, oklch, color()) is kept as written
// (Chrome writes it in that space; the module keeps one sRGB colour, so the notation is not rebuilt).
String color_mix_operand_text(const CssToken *p_tokens, int p_from, int p_to, bool p_computed) {
	color_mix_trim(p_tokens, p_from, p_to);
	if (p_from >= p_to) {
		return String();
	}
	const CssToken &first = p_tokens[p_from];
	if (p_to - p_from == 1 && first.type == CSS_TOKEN_IDENT) {
		if (css_ascii_eq(first.value, "currentcolor")) {
			return "currentcolor";
		}
		Color named;
		if (!p_computed && (css_named_color(first.value, named) || css_ascii_eq(first.value, "transparent"))) {
			return first.value.to_lower();
		}
	}
	if (first.type == CSS_TOKEN_FUNCTION) {
		const String name = first.value.to_lower();
		if (name == "color-mix") {
			const String nested = css_serialize_color_mix(p_tokens + p_from, p_to - p_from, p_computed);
			return nested.is_empty() ? css_serialize_tokens(p_tokens + p_from, p_to - p_from) : nested;
		}
		if (name == "lab" || name == "lch" || name == "oklab" || name == "oklch" || name == "color") {
			return css_serialize_tokens(p_tokens + p_from, p_to - p_from);
		}
	}
	StyleContext ctx;
	TokenReader reader(p_tokens + p_from, p_to - p_from);
	Color c;
	if (!css_parse_color(reader, ctx, c) || !reader.at_end()) {
		return css_serialize_tokens(p_tokens + p_from, p_to - p_from);
	}
	return css_serialize_color(c);
}

} // namespace

String css_serialize_color_mix(const CssToken *p_tokens, int p_count, bool p_computed) {
	int from = 0, to = p_count;
	color_mix_trim(p_tokens, from, to);
	if (to - from < 3 || p_tokens[from].type != CSS_TOKEN_FUNCTION || !css_ascii_eq(p_tokens[from].value, "color-mix") || p_tokens[to - 1].type != CSS_TOKEN_CLOSE_PAREN) {
		return String();
	}
	// The arguments, cut at the commas that are not inside a nested function or parenthesis; the last paren must be the function's own.
	LocalVector<int> cuts; // start of each argument, then the end of the last
	cuts.push_back(from + 1);
	int depth = 1;
	for (int i = from + 1; i < to; i++) {
		const CssTokenType t = p_tokens[i].type;
		if (t == CSS_TOKEN_FUNCTION || t == CSS_TOKEN_OPEN_PAREN) {
			depth++;
		} else if (t == CSS_TOKEN_CLOSE_PAREN) {
			depth--;
			if (depth == 0 && i != to - 1) {
				return String();
			}
		} else if (t == CSS_TOKEN_COMMA && depth == 1) {
			cuts.push_back(i + 1);
		}
	}
	if (depth != 0 || cuts.size() != 3) {
		return String();
	}
	// `in <space> [<hue method> hue]`.
	String method_text;
	String space;
	{
		int a = cuts[0], b = cuts[1] - 1;
		color_mix_trim(p_tokens, a, b);
		LocalVector<const CssToken *> words;
		for (int i = a; i < b; i++) {
			if (p_tokens[i].type == CSS_TOKEN_WHITESPACE) {
				continue;
			}
			if (p_tokens[i].type != CSS_TOKEN_IDENT) {
				return String();
			}
			words.push_back(&p_tokens[i]);
		}
		if (words.size() != 2 && words.size() != 4) {
			return String();
		}
		if (!css_ascii_eq(words[0]->value, "in")) {
			return String();
		}
		space = words[1]->value.to_lower();
		if (words.size() == 4) {
			if (!css_ascii_eq(words[3]->value, "hue")) {
				return String();
			}
			const String m = words[2]->value.to_lower();
			method_text = m == "shorter" ? String() : " " + m + " hue";
		}
	}
	// Each colour with its optional percentage, which may come before or after it.
	String colors[2];
	double pct[2] = { -1.0, -1.0 };
	for (int k = 0; k < 2; k++) {
		const int a = cuts[k + 1];
		const int b = k == 0 ? cuts[2] - 1 : to - 1;
		int c0 = a, c1 = b;
		color_mix_trim(p_tokens, c0, c1);
		if (c0 < c1 && p_tokens[c0].type == CSS_TOKEN_PERCENTAGE) {
			pct[k] = p_tokens[c0].number;
			c0++;
		} else if (c0 < c1 && p_tokens[c1 - 1].type == CSS_TOKEN_PERCENTAGE) {
			pct[k] = p_tokens[c1 - 1].number;
			c1--;
		}
		colors[k] = color_mix_operand_text(p_tokens, c0, c1, p_computed);
		if (colors[k].is_empty()) {
			return String();
		}
	}
	// The percentages as Chrome writes them: a missing one is the rest of 100, and nothing is written for the even split. A computed
	// value also scales a pair that adds up to more than 100 down to 100; one that adds up to less keeps its numbers (the mix is then
	// partly transparent).
	String percent_text[2];
	if (pct[0] >= 0.0 || pct[1] >= 0.0) {
		double p1 = pct[0], p2 = pct[1];
		if (p1 < 0.0) {
			p1 = 100.0 - p2;
		} else if (p2 < 0.0) {
			p2 = 100.0 - p1;
		}
		const double sum = p1 + p2;
		if (p_computed && sum > 100.0) {
			p1 = p1 * 100.0 / sum;
			p2 = p2 * 100.0 / sum;
		}
		if (!(Math::is_equal_approx(p1, 50.0) && Math::is_equal_approx(p2, 50.0))) {
			percent_text[0] = " " + css_format_number(p1) + "%";
			percent_text[1] = " " + css_format_number(p2) + "%";
		}
	}
	String out = "color-mix(";
	if (space != "oklab" || !method_text.is_empty()) { // (oklab is the default space, and is left out)
		out += "in " + space + method_text + ", ";
	}
	return out + colors[0] + percent_text[0] + ", " + colors[1] + percent_text[1] + ")";
}

} // namespace HtmlUI
