/**************************************************************************/
/*  value_editors.h                                                       */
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

#pragma once

#include "core/string/ustring.h"
#include "core/templates/vector.h"

// The text half of the Styles pane's value editors (task 341), as the dev tools have them: an angle dial, a shadow editor, an easing
// curve and a gradient bar. They find the parts of a declaration's value an editor applies to, read each into numbers, and write the
// numbers back as text; nothing here knows a scene type, so the unit tests drive it. A part that does not read (a var(), a calc(), a
// unit the editor has no field for) is not offered an editor at all, so an editor never rewrites what it did not understand.

namespace HtmlUI {

class ValueEditors {
public:
	enum Kind {
		KIND_ANGLE,
		KIND_SHADOW,
		KIND_EASING,
		KIND_GRADIENT,
	};

	// Where in the value an editor's part is: [begin, end) in code points, trimmed.
	struct Span {
		Kind kind = KIND_ANGLE;
		int begin = 0;
		int end = 0;
	};

	// Every part of p_value that an editor reads, in order of position. p_property is the declaration's name.
	static Vector<Span> find(const String &p_property, const String &p_value);
	// p_value with the part p_span replaced by p_text.
	static String replace(const String &p_value, const Span &p_span, const String &p_text);

	// ---- Angle ----
	struct Angle {
		float value = 0;
		String unit = "deg"; // deg, rad, grad or turn.
	};
	static bool parse_angle(const String &p_text, Angle &r_angle);
	static String format_angle(const Angle &p_angle);
	static float angle_to_degrees(const Angle &p_angle);
	// The same direction in another unit (the number changes, the direction does not).
	static Angle angle_from_degrees(float p_degrees, const String &p_unit);

	// ---- Shadow ----
	struct Length {
		float value = 0;
		String unit = "px"; // "" for a bare 0.
	};
	struct Shadow {
		bool inset = false;
		Length x;
		Length y;
		Length blur;
		Length spread;
		bool has_blur = false; // Written only when the text had it or it is not 0.
		bool has_spread = false;
		bool has_color = false;
		String color; // As written: `#0003`, `rgb(0 0 0 / 20%)`, `var(--shadow)`.
	};
	// One shadow of a box-shadow / text-shadow list, or the arguments of a drop-shadow().
	static bool parse_shadow(const String &p_text, Shadow &r_shadow);
	// p_with_spread false (text-shadow, drop-shadow) leaves out the spread and inset, which those cannot have.
	static String format_shadow(const Shadow &p_shadow, bool p_with_spread = true);
	static String format_length(const Length &p_length);

	// ---- Easing ----
	struct Easing {
		enum Type {
			BEZIER, // Also the keywords ease, ease-in, ease-out, ease-in-out and linear: p holds their points.
			STEPS,
		};
		Type type = BEZIER;
		float p[4] = { 0.25f, 0.1f, 0.25f, 1.0f }; // x1, y1, x2, y2.
		int steps = 1;
		String jump = "end"; // start, end, none, both (the second argument of steps()).
	};
	static bool parse_easing(const String &p_text, Easing &r_easing);
	// A bezier that matches a keyword is written as the keyword; step-start and step-end for the one step forms.
	static String format_easing(const Easing &p_easing);
	// The keyword a bezier is, or empty.
	static String easing_keyword(const float p_points[4]);
	static Vector<String> easing_keywords();
	// The value of the timing function at p_t (0..1): what the editor's curve and preview dot show.
	static float easing_value(const Easing &p_easing, float p_t);

	// ---- Gradient ----
	struct GradientStop {
		String color;
		bool has_position = false;
		float position = 0; // Percent along the line, when has_position.
		String tail; // A second position (`red 0% 40%`), kept as written.
		bool hint = false; // A transition hint (`30%`) instead of a colour.
	};
	struct Gradient {
		String function; // linear-gradient, repeating-radial-gradient, conic-gradient, ...
		String prelude; // `to right`, `45deg`, `circle at center`, `from 90deg`; empty for none.
		Vector<GradientStop> stops;
		bool repeating() const { return function.begins_with("repeating-"); }
		String shape() const { return function.trim_prefix("repeating-").trim_suffix("-gradient"); } // linear, radial, conic.
	};
	static bool parse_gradient(const String &p_text, Gradient &r_gradient);
	static String format_gradient(const Gradient &p_gradient);
	// The positions every stop has once the gaps are filled in as the page does it (first 0%, last 100%, the ones between spaced
	// evenly between the neighbours that have one, never going back).
	static Vector<float> resolved_positions(const Gradient &p_gradient);
	// The angle of a linear gradient's direction in degrees (`to right` is 90), or false when the prelude is not one.
	static bool gradient_angle(const Gradient &p_gradient, float &r_degrees);
	// A conic gradient's `from` angle.
	static bool conic_from(const Gradient &p_gradient, float &r_degrees);
};

} // namespace HtmlUI
