/**************************************************************************/
/*  css_color.cpp                                                         */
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

#include "css_values.h"
#include "presentational_hints.h"

#include "core/math/math_funcs.h"
#include "core/templates/safe_refcount.h"

// CSS Color 4: parsing (named, hex, rgb/hsl/hwb/lab/lch/oklab/oklch/color()/color-mix()), conversion and serialisation.

namespace HtmlUI {

namespace {
struct NamedColor {
	const char *name;
	uint32_t rgb;
};
const NamedColor named_colors[] = {
	{ "aliceblue", 0xf0f8ff },
	{ "antiquewhite", 0xfaebd7 },
	{ "aqua", 0x00ffff },
	{ "aquamarine", 0x7fffd4 },
	{ "azure", 0xf0ffff },
	{ "beige", 0xf5f5dc },
	{ "bisque", 0xffe4c4 },
	{ "black", 0x000000 },
	{ "blanchedalmond", 0xffebcd },
	{ "blue", 0x0000ff },
	{ "blueviolet", 0x8a2be2 },
	{ "brown", 0xa52a2a },
	{ "burlywood", 0xdeb887 },
	{ "cadetblue", 0x5f9ea0 },
	{ "chartreuse", 0x7fff00 },
	{ "chocolate", 0xd2691e },
	{ "coral", 0xff7f50 },
	{ "cornflowerblue", 0x6495ed },
	{ "cornsilk", 0xfff8dc },
	{ "crimson", 0xdc143c },
	{ "cyan", 0x00ffff },
	{ "darkblue", 0x00008b },
	{ "darkcyan", 0x008b8b },
	{ "darkgoldenrod", 0xb8860b },
	{ "darkgray", 0xa9a9a9 },
	{ "darkgreen", 0x006400 },
	{ "darkgrey", 0xa9a9a9 },
	{ "darkkhaki", 0xbdb76b },
	{ "darkmagenta", 0x8b008b },
	{ "darkolivegreen", 0x556b2f },
	{ "darkorange", 0xff8c00 },
	{ "darkorchid", 0x9932cc },
	{ "darkred", 0x8b0000 },
	{ "darksalmon", 0xe9967a },
	{ "darkseagreen", 0x8fbc8f },
	{ "darkslateblue", 0x483d8b },
	{ "darkslategray", 0x2f4f4f },
	{ "darkslategrey", 0x2f4f4f },
	{ "darkturquoise", 0x00ced1 },
	{ "darkviolet", 0x9400d3 },
	{ "deeppink", 0xff1493 },
	{ "deepskyblue", 0x00bfff },
	{ "dimgray", 0x696969 },
	{ "dimgrey", 0x696969 },
	{ "dodgerblue", 0x1e90ff },
	{ "firebrick", 0xb22222 },
	{ "floralwhite", 0xfffaf0 },
	{ "forestgreen", 0x228b22 },
	{ "fuchsia", 0xff00ff },
	{ "gainsboro", 0xdcdcdc },
	{ "ghostwhite", 0xf8f8ff },
	{ "gold", 0xffd700 },
	{ "goldenrod", 0xdaa520 },
	{ "gray", 0x808080 },
	{ "green", 0x008000 },
	{ "greenyellow", 0xadff2f },
	{ "grey", 0x808080 },
	{ "honeydew", 0xf0fff0 },
	{ "hotpink", 0xff69b4 },
	{ "indianred", 0xcd5c5c },
	{ "indigo", 0x4b0082 },
	{ "ivory", 0xfffff0 },
	{ "khaki", 0xf0e68c },
	{ "lavender", 0xe6e6fa },
	{ "lavenderblush", 0xfff0f5 },
	{ "lawngreen", 0x7cfc00 },
	{ "lemonchiffon", 0xfffacd },
	{ "lightblue", 0xadd8e6 },
	{ "lightcoral", 0xf08080 },
	{ "lightcyan", 0xe0ffff },
	{ "lightgoldenrodyellow", 0xfafad2 },
	{ "lightgray", 0xd3d3d3 },
	{ "lightgreen", 0x90ee90 },
	{ "lightgrey", 0xd3d3d3 },
	{ "lightpink", 0xffb6c1 },
	{ "lightsalmon", 0xffa07a },
	{ "lightseagreen", 0x20b2aa },
	{ "lightskyblue", 0x87cefa },
	{ "lightslategray", 0x778899 },
	{ "lightslategrey", 0x778899 },
	{ "lightsteelblue", 0xb0c4de },
	{ "lightyellow", 0xffffe0 },
	{ "lime", 0x00ff00 },
	{ "limegreen", 0x32cd32 },
	{ "linen", 0xfaf0e6 },
	{ "magenta", 0xff00ff },
	{ "maroon", 0x800000 },
	{ "mediumaquamarine", 0x66cdaa },
	{ "mediumblue", 0x0000cd },
	{ "mediumorchid", 0xba55d3 },
	{ "mediumpurple", 0x9370db },
	{ "mediumseagreen", 0x3cb371 },
	{ "mediumslateblue", 0x7b68ee },
	{ "mediumspringgreen", 0x00fa9a },
	{ "mediumturquoise", 0x48d1cc },
	{ "mediumvioletred", 0xc71585 },
	{ "midnightblue", 0x191970 },
	{ "mintcream", 0xf5fffa },
	{ "mistyrose", 0xffe4e1 },
	{ "moccasin", 0xffe4b5 },
	{ "navajowhite", 0xffdead },
	{ "navy", 0x000080 },
	{ "oldlace", 0xfdf5e6 },
	{ "olive", 0x808000 },
	{ "olivedrab", 0x6b8e23 },
	{ "orange", 0xffa500 },
	{ "orangered", 0xff4500 },
	{ "orchid", 0xda70d6 },
	{ "palegoldenrod", 0xeee8aa },
	{ "palegreen", 0x98fb98 },
	{ "paleturquoise", 0xafeeee },
	{ "palevioletred", 0xdb7093 },
	{ "papayawhip", 0xffefd5 },
	{ "peachpuff", 0xffdab9 },
	{ "peru", 0xcd853f },
	{ "pink", 0xffc0cb },
	{ "plum", 0xdda0dd },
	{ "powderblue", 0xb0e0e6 },
	{ "purple", 0x800080 },
	{ "rebeccapurple", 0x663399 },
	{ "red", 0xff0000 },
	{ "rosybrown", 0xbc8f8f },
	{ "royalblue", 0x4169e1 },
	{ "saddlebrown", 0x8b4513 },
	{ "salmon", 0xfa8072 },
	{ "sandybrown", 0xf4a460 },
	{ "seagreen", 0x2e8b57 },
	{ "seashell", 0xfff5ee },
	{ "sienna", 0xa0522d },
	{ "silver", 0xc0c0c0 },
	{ "skyblue", 0x87ceeb },
	{ "slateblue", 0x6a5acd },
	{ "slategray", 0x708090 },
	{ "slategrey", 0x708090 },
	{ "snow", 0xfffafa },
	{ "springgreen", 0x00ff7f },
	{ "steelblue", 0x4682b4 },
	{ "tan", 0xd2b48c },
	{ "teal", 0x008080 },
	{ "thistle", 0xd8bfd8 },
	{ "tomato", 0xff6347 },
	{ "turquoise", 0x40e0d0 },
	{ "violet", 0xee82ee },
	{ "wheat", 0xf5deb3 },
	{ "white", 0xffffff },
	{ "whitesmoke", 0xf5f5f5 },
	{ "yellow", 0xffff00 },
	{ "yellowgreen", 0x9acd32 },
	// System colours (light scheme values of Chrome on Linux).
	{ "canvas", 0xffffff },
	{ "canvastext", 0x000000 },
	{ "linktext", 0x0000ee },
	{ "visitedtext", 0x551a8b },
	{ "activetext", 0xff0000 },
	{ "buttonface", 0xefefef },
	{ "buttontext", 0x000000 },
	{ "buttonborder", 0x000000 },
	{ "threedface", 0xefefef },
	{ "field", 0xffffff },
	{ "fieldtext", 0x000000 },
	{ "highlight", 0x3584e4 },
	{ "highlighttext", 0xffffff },
	{ "mark", 0xffff00 },
	{ "marktext", 0x000000 },
	{ "graytext", 0x808080 },
	{ "selecteditem", 0x3584e4 },
	{ "selecteditemtext", 0xffffff },
	{ "accentcolor", 0x3584e4 },
	{ "accentcolortext", 0xffffff },
	{ "-webkit-focus-ring-color", 0x101010 }, // The colour of `outline: auto` (Chrome: rgb(16, 16, 16)); daisyUI and many resets write `outline: 5px auto -webkit-focus-ring-color`.
};
const int named_color_count = sizeof(named_colors) / sizeof(named_colors[0]);

// The system colours as Chrome 159 on Linux gives them under `color-scheme: dark` (the ones that differ from the light table above).
const NamedColor dark_system_colors[] = {
	{ "canvas", 0x121212 },
	{ "canvastext", 0xffffff },
	{ "linktext", 0x9e9eff },
	{ "visitedtext", 0xd0adf0 },
	{ "buttonface", 0x6b6b6b },
	{ "buttontext", 0xffffff },
	{ "buttonborder", 0xffffff },
	{ "threedface", 0x6b6b6b },
	{ "field", 0x3b3b3b },
	{ "fieldtext", 0xffffff },
	{ "selecteditem", 0x99c8ff },
	{ "selecteditemtext", 0x3b3b3b },
	{ "-webkit-focus-ring-color", 0xeeeeee },
};

struct Vec3 {
	double v[3];
};

Vec3 mul3(const double m[9], const Vec3 &p) {
	return { { m[0] * p.v[0] + m[1] * p.v[1] + m[2] * p.v[2], m[3] * p.v[0] + m[4] * p.v[1] + m[5] * p.v[2], m[6] * p.v[0] + m[7] * p.v[1] + m[8] * p.v[2] } };
}

const double M_LIN_SRGB_TO_XYZ[9] = { 0.41239079926595934, 0.357584339383878, 0.1804807884018343, 0.21263900587151027, 0.715168678767756, 0.07219231536073371, 0.01933081871559182, 0.11919477979462598, 0.9505321522496607 };
const double M_XYZ_TO_LIN_SRGB[9] = { 3.2409699419045226, -1.537383177570094, -0.4986107602930034, -0.9692436362808796, 1.8759675015077202, 0.04155505740717559, 0.05563007969699366, -0.20397695888897652, 1.0569715142428786 };
const double M_D50_TO_D65[9] = { 0.9554734527042182, -0.023098536874261423, 0.0632593086610217, -0.028369706963208136, 1.0099954580058226, 0.021041398966943008, 0.012314001688319899, -0.020507696433477912, 1.3303659366080753 };
const double M_D65_TO_D50[9] = { 1.0479298208405488, 0.022946793341019088, -0.05019222954313557, 0.029627815688159344, 0.990434484573249, -0.01707382502938514, -0.009243058152591178, 0.015055144896577895, 0.7518742899580008 };
const double M_LIN_P3_TO_XYZ[9] = { 0.4865709486482162, 0.26566769316909306, 0.1982172852343625, 0.2289745640697488, 0.6917385218365064, 0.079286914093745, 0.0, 0.04511338185890264, 1.043944368900976 };

double srgb_to_lin(double c) {
	double a = Math::abs(c);
	double r = a <= 0.04045 ? a / 12.92 : Math::pow((a + 0.055) / 1.055, 2.4);
	return c < 0 ? -r : r;
}
double lin_to_srgb(double c) {
	double a = Math::abs(c);
	double r = a <= 0.0031308 ? a * 12.92 : 1.055 * Math::pow(a, 1.0 / 2.4) - 0.055;
	return c < 0 ? -r : r;
}

const double D50_WHITE[3] = { 0.3457 / 0.3585, 1.0, (1.0 - 0.3457 - 0.3585) / 0.3585 };

Vec3 lab_to_lin_srgb(double L, double a, double b) {
	const double k = 24389.0 / 27.0, e = 216.0 / 24389.0;
	double f1 = (L + 16.0) / 116.0;
	double f0 = a / 500.0 + f1;
	double f2 = f1 - b / 200.0;
	Vec3 xyz = { { (f0 * f0 * f0 > e ? f0 * f0 * f0 : (116.0 * f0 - 16.0) / k) * D50_WHITE[0], (L > k * e ? f1 * f1 * f1 : L / k) * D50_WHITE[1], (f2 * f2 * f2 > e ? f2 * f2 * f2 : (116.0 * f2 - 16.0) / k) * D50_WHITE[2] } };
	return mul3(M_XYZ_TO_LIN_SRGB, mul3(M_D50_TO_D65, xyz));
}
Vec3 lin_srgb_to_lab(const Vec3 &p_lin) {
	const double k = 24389.0 / 27.0, e = 216.0 / 24389.0;
	Vec3 xyz = mul3(M_D65_TO_D50, mul3(M_LIN_SRGB_TO_XYZ, p_lin));
	double f[3] = {};
	for (int i = 0; i < 3; i++) {
		double t = xyz.v[i] / D50_WHITE[i];
		f[i] = t > e ? Math::pow(t, 1.0 / 3.0) : (k * t + 16.0) / 116.0;
	}
	return { { 116.0 * f[1] - 16.0, 500.0 * (f[0] - f[1]), 200.0 * (f[1] - f[2]) } };
}
Vec3 oklab_to_lin_srgb(double L, double a, double b) {
	double l_ = L + 0.3963377774 * a + 0.2158037573 * b;
	double m_ = L - 0.1055613458 * a - 0.0638541728 * b;
	double s_ = L - 0.0894841775 * a - 1.2914855480 * b;
	double l = l_ * l_ * l_, m = m_ * m_ * m_, s = s_ * s_ * s_;
	return { { 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s, -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s, -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s } };
}
Vec3 lin_srgb_to_oklab(const Vec3 &p) {
	double l = 0.4122214708 * p.v[0] + 0.5363325363 * p.v[1] + 0.0514459929 * p.v[2];
	double m = 0.2119034982 * p.v[0] + 0.6806995451 * p.v[1] + 0.1073969566 * p.v[2];
	double s = 0.0883024619 * p.v[0] + 0.2817188376 * p.v[1] + 0.6299787005 * p.v[2];
	double l_ = Math::pow(Math::abs(l), 1.0 / 3.0) * (l < 0 ? -1 : 1);
	double m_ = Math::pow(Math::abs(m), 1.0 / 3.0) * (m < 0 ? -1 : 1);
	double s_ = Math::pow(Math::abs(s), 1.0 / 3.0) * (s < 0 ? -1 : 1);
	return { { 0.2104542553 * l_ + 0.7936177850 * m_ - 0.0040720468 * s_, 1.9779984951 * l_ - 2.4285922050 * m_ + 0.4505937099 * s_, 0.0259040371 * l_ + 0.7827717662 * m_ - 0.8086757660 * s_ } };
}

Color lin_to_color(const Vec3 &p_lin, double p_alpha) {
	return Color((float)CLAMP(lin_to_srgb(p_lin.v[0]), 0.0, 1.0), (float)CLAMP(lin_to_srgb(p_lin.v[1]), 0.0, 1.0), (float)CLAMP(lin_to_srgb(p_lin.v[2]), 0.0, 1.0), (float)CLAMP(p_alpha, 0.0, 1.0));
}

void hsl_to_rgb(double h, double s, double l, double &r, double &g, double &b) {
	h = Math::fposmod(h, 360.0) / 360.0;
	s = CLAMP(s, 0.0, 1.0);
	l = CLAMP(l, 0.0, 1.0);
	double q = l < 0.5 ? l * (1 + s) : l + s - l * s;
	double p = 2 * l - q;
	auto hue = [&](double t) {
		if (t < 0) {
			t += 1;
		}
		if (t > 1) {
			t -= 1;
		}
		if (t < 1.0 / 6) {
			return p + (q - p) * 6 * t;
		}
		if (t < 0.5) {
			return q;
		}
		if (t < 2.0 / 3) {
			return p + (q - p) * (2.0 / 3 - t) * 6;
		}
		return p;
	};
	r = hue(h + 1.0 / 3);
	g = hue(h);
	b = hue(h - 1.0 / 3);
}

void rgb_to_hsl(double r, double g, double b, double &h, double &s, double &l) {
	double mx = MAX(r, MAX(g, b)), mn = MIN(r, MIN(g, b));
	l = (mx + mn) / 2;
	double d = mx - mn;
	h = 0;
	s = 0;
	if (d > 1e-12) {
		s = l > 0.5 ? d / (2 - mx - mn) : d / (mx + mn);
		if (mx == r) {
			h = (g - b) / d + (g < b ? 6 : 0);
		} else if (mx == g) {
			h = (b - r) / d + 2;
		} else {
			h = (r - g) / d + 4;
		}
		h *= 60;
	}
}

bool hex_digit(char32_t c, int &r_v) {
	if (c >= '0' && c <= '9') {
		r_v = c - '0';
	} else if (c >= 'a' && c <= 'f') {
		r_v = c - 'a' + 10;
	} else if (c >= 'A' && c <= 'F') {
		r_v = c - 'A' + 10;
	} else {
		return false;
	}
	return true;
}

bool parse_hex(const String &p_hex, Color &r_out) {
	int n = p_hex.length();
	int d[8] = {};
	if (n != 3 && n != 4 && n != 6 && n != 8) {
		return false;
	}
	for (int i = 0; i < n; i++) {
		if (!hex_digit(p_hex[i], d[i])) {
			return false;
		}
	}
	float c[4] = { 0, 0, 0, 1 };
	if (n <= 4) {
		for (int i = 0; i < n; i++) {
			c[i] = (d[i] * 17) / 255.0f;
		}
	} else {
		for (int i = 0; i < n / 2; i++) {
			c[i] = (d[i * 2] * 16 + d[i * 2 + 1]) / 255.0f;
		}
	}
	r_out = Color(c[0], c[1], c[2], c[3]);
	return true;
}

// A colour component: a number, a percentage (as a fraction) or an angle, or `none`.
struct Comp {
	double value = 0.0;
	bool percent = false;
	bool is_angle = false;
	bool none = false;
};

bool read_comp(TokenReader &r, const StyleContext &p_ctx, Comp &r_c) {
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	r_c = Comp();
	if (k->type == CSS_TOKEN_NUMBER) {
		r_c.value = k->number;
		r.next();
		return true;
	}
	if (k->type == CSS_TOKEN_PERCENTAGE) {
		r_c.value = k->number / 100.0;
		r_c.percent = true;
		r.next();
		return true;
	}
	if (k->type == CSS_TOKEN_DIMENSION) {
		double deg = 0.0;
		if (css_parse_angle(r, p_ctx, deg)) {
			r_c.value = deg;
			r_c.is_angle = true;
			return true;
		}
		return false;
	}
	if (k->type == CSS_TOKEN_IDENT && css_ascii_eq(k->value, "none")) {
		r_c.none = true;
		r.next();
		return true;
	}
	if (k->type == CSS_TOKEN_FUNCTION) {
		CalcValue v;
		if (!css_parse_calc(r, p_ctx, v)) {
			return false;
		}
		if (v.type == CalcValue::NUMBER) {
			r_c.value = v.number;
			return true;
		}
		if (v.type == CalcValue::ANGLE) {
			r_c.value = v.number;
			r_c.is_angle = true;
			return true;
		}
		if (v.type == CalcValue::LENGTH_PERCENT && !v.has_length && v.node.is_null()) {
			r_c.value = v.pct / 100.0;
			r_c.percent = true;
			return true;
		}
	}
	return false;
}

// Reads "c1 c2 c3 [/ alpha]" or the legacy comma form; returns the components and alpha (-1 when omitted).
bool read_color_args(TokenReader &r, const StyleContext &p_ctx, Comp r_c[3], double &r_alpha, bool p_allow_alpha = true) {
	r_alpha = 1.0;
	for (int i = 0; i < 3; i++) {
		if (!read_comp(r, p_ctx, r_c[i])) {
			return false;
		}
		if (i < 2) {
			r.accept(CSS_TOKEN_COMMA);
		}
	}
	if (!r.at_end()) {
		if (!p_allow_alpha || !(r.accept_delim('/') || r.accept(CSS_TOKEN_COMMA))) {
			return false;
		}
		Comp a;
		if (!read_comp(r, p_ctx, a) || a.is_angle) {
			return false;
		}
		r_alpha = a.none ? 0.0 : CLAMP(a.value, 0.0, 1.0);
	}
	return r.at_end();
}

// Colour spaces for interpolation.
enum Space { SP_SRGB,
	SP_SRGB_LINEAR,
	SP_LAB,
	SP_OKLAB,
	SP_HSL,
	SP_HWB,
	SP_LCH,
	SP_OKLCH,
	SP_XYZ };

bool space_is_polar(Space s) {
	return s == SP_HSL || s == SP_HWB || s == SP_LCH || s == SP_OKLCH;
}

// Converts to the space's coordinates. For polar spaces coordinate 2 (or 0 for hsl/hwb hue) is the hue in degrees.
// Layout: rectangular (a,b,c); hsl/hwb (h, s/w, l/b); lch/oklch (L, C, h).
Vec3 to_space(const Color &c, Space s) {
	Vec3 lin = { { srgb_to_lin(c.r), srgb_to_lin(c.g), srgb_to_lin(c.b) } };
	switch (s) {
		case SP_SRGB:
			return { { c.r, c.g, c.b } };
		case SP_SRGB_LINEAR:
			return lin;
		case SP_XYZ:
			return mul3(M_LIN_SRGB_TO_XYZ, lin);
		case SP_LAB:
			return lin_srgb_to_lab(lin);
		case SP_OKLAB:
			return lin_srgb_to_oklab(lin);
		case SP_HSL: {
			double h, sa, l;
			rgb_to_hsl(c.r, c.g, c.b, h, sa, l);
			return { { h, sa, l } };
		}
		case SP_HWB: {
			double h, sa, l;
			rgb_to_hsl(c.r, c.g, c.b, h, sa, l);
			double w = MIN(c.r, MIN(c.g, c.b));
			double bl = 1.0 - MAX(c.r, MAX(c.g, c.b));
			return { { h, w, bl } };
		}
		case SP_LCH:
		case SP_OKLCH: {
			Vec3 lab = s == SP_LCH ? lin_srgb_to_lab(lin) : lin_srgb_to_oklab(lin);
			double C = Math::sqrt(lab.v[1] * lab.v[1] + lab.v[2] * lab.v[2]);
			double h = Math::rad_to_deg(Math::atan2(lab.v[2], lab.v[1]));
			if (C < (s == SP_LCH ? 0.02 : 0.000004)) {
				h = 0;
			}
			return { { lab.v[0], C, Math::fposmod(h, 360.0) } };
		}
	}
	return lin;
}

Color from_space(const Vec3 &p, Space s, double a) {
	switch (s) {
		case SP_SRGB:
			return Color((float)CLAMP(p.v[0], 0.0, 1.0), (float)CLAMP(p.v[1], 0.0, 1.0), (float)CLAMP(p.v[2], 0.0, 1.0), (float)a);
		case SP_SRGB_LINEAR:
			return lin_to_color(p, a);
		case SP_XYZ:
			return lin_to_color(mul3(M_XYZ_TO_LIN_SRGB, p), a);
		case SP_LAB:
			return lin_to_color(lab_to_lin_srgb(p.v[0], p.v[1], p.v[2]), a);
		case SP_OKLAB:
			return lin_to_color(oklab_to_lin_srgb(p.v[0], p.v[1], p.v[2]), a);
		case SP_HSL: {
			double r, g, b;
			hsl_to_rgb(p.v[0], p.v[1], p.v[2], r, g, b);
			return Color((float)r, (float)g, (float)b, (float)a);
		}
		case SP_HWB: {
			double w = p.v[1], bl = p.v[2];
			double r, g, b;
			if (w + bl >= 1.0) {
				double gray = w / (w + bl);
				r = g = b = gray;
			} else {
				hsl_to_rgb(p.v[0], 1.0, 0.5, r, g, b);
				double f = 1.0 - w - bl;
				r = r * f + w;
				g = g * f + w;
				b = b * f + w;
			}
			return Color((float)CLAMP(r, 0.0, 1.0), (float)CLAMP(g, 0.0, 1.0), (float)CLAMP(b, 0.0, 1.0), (float)a);
		}
		case SP_LCH:
		case SP_OKLCH: {
			double hr = Math::deg_to_rad(p.v[2]);
			double la = p.v[1] * Math::cos(hr), lb = p.v[1] * Math::sin(hr);
			return s == SP_LCH ? lin_to_color(lab_to_lin_srgb(p.v[0], la, lb), a) : lin_to_color(oklab_to_lin_srgb(p.v[0], la, lb), a);
		}
	}
	return Color();
}

bool parse_color_value(TokenReader &r, const StyleContext &p_ctx, Color &r_out, int p_depth);

bool parse_color_mix(TokenReader &p_args, const StyleContext &p_ctx, Color &r_out, int p_depth) {
	if (!p_args.accept_ident("in")) {
		return false;
	}
	const CssToken *sp = p_args.next();
	if (!sp || sp->type != CSS_TOKEN_IDENT) {
		return false;
	}
	static const CssKeyword spaces[] = { { "srgb", SP_SRGB }, { "srgb-linear", SP_SRGB_LINEAR }, { "lab", SP_LAB }, { "oklab", SP_OKLAB }, { "hsl", SP_HSL }, { "hwb", SP_HWB }, { "lch", SP_LCH }, { "oklch", SP_OKLCH }, { "xyz", SP_XYZ }, { "xyz-d65", SP_XYZ } };
	int sv = css_find_keyword(sp->value, spaces);
	if (sv < 0) {
		return false;
	}
	Space space = (Space)sv;
	int hue_method = 0; // 0 shorter, 1 longer, 2 increasing, 3 decreasing
	if (!p_args.peek_type(CSS_TOKEN_COMMA)) {
		const CssToken *hm = p_args.next();
		if (!hm || hm->type != CSS_TOKEN_IDENT || !space_is_polar(space) || !p_args.accept_ident("hue")) {
			return false;
		}
		static const CssKeyword methods[] = { { "shorter", 0 }, { "longer", 1 }, { "increasing", 2 }, { "decreasing", 3 } };
		hue_method = css_find_keyword(hm->value, methods);
		if (hue_method < 0) {
			return false;
		}
	}
	if (!p_args.accept(CSS_TOKEN_COMMA)) {
		return false;
	}
	Color col[2];
	double pct[2] = { -1, -1 };
	for (int i = 0; i < 2; i++) {
		TokenReader part;
		if (!p_args.split_comma(part)) {
			return false;
		}
		bool have_col = false;
		while (!part.at_end()) {
			const CssToken *k = part.peek();
			if (k->type == CSS_TOKEN_PERCENTAGE && pct[i] < 0) {
				pct[i] = k->number;
				part.next();
			} else if (!have_col) {
				if (!parse_color_value(part, p_ctx, col[i], p_depth + 1)) {
					return false;
				}
				have_col = true;
			} else {
				return false;
			}
		}
		if (!have_col || pct[i] > 100) {
			return false;
		}
	}
	if (!p_args.at_end()) {
		return false;
	}
	double p1 = pct[0], p2 = pct[1];
	if (p1 < 0 && p2 < 0) {
		p1 = p2 = 50;
	} else if (p1 < 0) {
		p1 = 100 - p2;
	} else if (p2 < 0) {
		p2 = 100 - p1;
	}
	double sum = p1 + p2;
	if (sum <= 0) {
		return false;
	}
	double alpha_mult = sum < 100 ? sum / 100.0 : 1.0;
	double w1 = p1 / sum, w2 = p2 / sum;
	Vec3 a = to_space(col[0], space), b = to_space(col[1], space);
	double a1 = col[0].a, a2 = col[1].a;
	double alpha = a1 * w1 + a2 * w2;
	Vec3 out;
	int hue_idx = space == SP_HSL || space == SP_HWB ? 0 : (space_is_polar(space) ? 2 : -1);
	for (int i = 0; i < 3; i++) {
		if (i == hue_idx) {
			double h1 = a.v[i], h2 = b.v[i];
			double d = h2 - h1;
			switch (hue_method) {
				case 0:
					if (d > 180) {
						h1 += 360;
					} else if (d < -180) {
						h2 += 360;
					}
					break;
				case 1:
					if (d > 0 && d < 180) {
						h1 += 360;
					} else if (d > -180 && d <= 0) {
						h2 += 360;
					}
					break;
				case 2:
					if (h2 < h1) {
						h2 += 360;
					}
					break;
				case 3:
					if (h1 < h2) {
						h1 += 360;
					}
					break;
			}
			out.v[i] = Math::fposmod(h1 * w1 + h2 * w2, 360.0);
		} else if (alpha > 0) {
			out.v[i] = (a.v[i] * a1 * w1 + b.v[i] * a2 * w2) / alpha;
		} else {
			out.v[i] = a.v[i] * w1 + b.v[i] * w2;
		}
	}
	r_out = from_space(out, space, alpha * alpha_mult);
	return true;
}

bool parse_color_function(const String &p_name, TokenReader &p_args, const StyleContext &p_ctx, Color &r_out, int p_depth) {
	String name = p_name.to_lower();
	Comp c[3];
	double alpha = 0.0;
	if (name == "rgb" || name == "rgba") {
		if (!read_color_args(p_args, p_ctx, c, alpha)) {
			return false;
		}
		double v[3] = {};
		for (int i = 0; i < 3; i++) {
			if (c[i].is_angle) {
				return false;
			}
			v[i] = c[i].none ? 0.0 : (c[i].percent ? c[i].value : c[i].value / 255.0);
			v[i] = CLAMP(v[i], 0.0, 1.0);
		}
		r_out = Color((float)v[0], (float)v[1], (float)v[2], (float)alpha);
		return true;
	}
	if (name == "hsl" || name == "hsla" || name == "hwb") {
		if (!read_color_args(p_args, p_ctx, c, alpha)) {
			return false;
		}
		if (c[0].percent) {
			return false;
		}
		double h = c[0].none ? 0 : c[0].value;
		double s = c[1].none ? 0 : (c[1].percent ? c[1].value : c[1].value / 100.0);
		double l = c[2].none ? 0 : (c[2].percent ? c[2].value : c[2].value / 100.0);
		Vec3 p = { { h, s, l } };
		r_out = from_space(p, name == "hwb" ? SP_HWB : SP_HSL, alpha);
		return true;
	}
	if (name == "lab" || name == "oklab" || name == "lch" || name == "oklch") {
		if (!read_color_args(p_args, p_ctx, c, alpha)) {
			return false;
		}
		bool ok = name[0] == 'o';
		bool polar = name.ends_with("ch");
		double L = c[0].none ? 0 : (c[0].percent ? c[0].value * (ok ? 1.0 : 100.0) : c[0].value);
		double a1, a2;
		if (polar) {
			if (c[2].percent) {
				return false;
			}
			a1 = c[1].none ? 0 : (c[1].percent ? c[1].value * (ok ? 0.4 : 150.0) : c[1].value);
			a2 = c[2].none ? 0 : c[2].value;
			Vec3 p = { { ok ? CLAMP(L, 0.0, 1.0) : CLAMP(L, 0.0, 100.0), MAX(a1, 0.0), a2 } };
			r_out = from_space(p, ok ? SP_OKLCH : SP_LCH, alpha);
		} else {
			a1 = c[1].none ? 0 : (c[1].percent ? c[1].value * (ok ? 0.4 : 125.0) : c[1].value);
			a2 = c[2].none ? 0 : (c[2].percent ? c[2].value * (ok ? 0.4 : 125.0) : c[2].value);
			Vec3 p = { { ok ? CLAMP(L, 0.0, 1.0) : CLAMP(L, 0.0, 100.0), a1, a2 } };
			r_out = from_space(p, ok ? SP_OKLAB : SP_LAB, alpha);
		}
		return true;
	}
	if (name == "color") {
		const CssToken *sp = p_args.next();
		if (!sp || sp->type != CSS_TOKEN_IDENT) {
			return false;
		}
		String space = sp->value.to_lower();
		if (!read_color_args(p_args, p_ctx, c, alpha)) {
			return false;
		}
		double v[3] = {};
		for (int i = 0; i < 3; i++) {
			if (c[i].is_angle) {
				return false;
			}
			v[i] = c[i].none ? 0.0 : c[i].value;
		}
		Vec3 p = { { v[0], v[1], v[2] } };
		if (space == "srgb") {
			// A Theme colour is four floats: above 1 is brighter than the display's white (HDR), which the sheet may keep.
			r_out = p_ctx.allow_hdr_colors ? Color((float)MAX(v[0], 0.0), (float)MAX(v[1], 0.0), (float)MAX(v[2], 0.0), (float)CLAMP(alpha, 0.0, 1.0)) : from_space(p, SP_SRGB, alpha);
		} else if (space == "srgb-linear") {
			r_out = from_space(p, SP_SRGB_LINEAR, alpha);
		} else if (space == "display-p3") {
			Vec3 lin = { { srgb_to_lin(v[0]), srgb_to_lin(v[1]), srgb_to_lin(v[2]) } };
			r_out = lin_to_color(mul3(M_XYZ_TO_LIN_SRGB, mul3(M_LIN_P3_TO_XYZ, lin)), alpha);
		} else if (space == "xyz" || space == "xyz-d65") {
			r_out = from_space(p, SP_XYZ, alpha);
		} else if (space == "xyz-d50") {
			r_out = lin_to_color(mul3(M_XYZ_TO_LIN_SRGB, mul3(M_D50_TO_D65, p)), alpha);
		} else {
			return false;
		}
		return true;
	}
	if (name == "color-mix") {
		return parse_color_mix(p_args, p_ctx, r_out, p_depth);
	}
	if (name == "light-dark") {
		TokenReader a, b;
		if (!p_args.split_comma(a) || !p_args.split_comma(b)) {
			return false;
		}
		Color light, dark;
		if (!parse_color_value(a, p_ctx, light, p_depth + 1) || !parse_color_value(b, p_ctx, dark, p_depth + 1)) {
			return false;
		}
		r_out = p_ctx.style && p_ctx.style->scheme_dark ? dark : light;
		return true;
	}
	return false;
}

bool parse_color_value(TokenReader &r, const StyleContext &p_ctx, Color &r_out, int p_depth) {
	if (p_depth > 8) {
		return false;
	}
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	switch (k->type) {
		case CSS_TOKEN_HASH:
			if (parse_hex(k->value, r_out)) {
				r.next();
				return true;
			}
			return false;
		case CSS_TOKEN_IDENT: {
			if (css_ascii_eq(k->value, "currentcolor")) {
				r_out = p_ctx.current_color();
				r.next();
				return true;
			}
			if (css_ascii_eq(k->value, "transparent")) {
				r_out = Color(0, 0, 0, 0);
				r.next();
				return true;
			}
			if ((css_ascii_eq(k->value, "-godot-accent") || css_ascii_eq(k->value, "-godot-accent-text")) && p_ctx.style) {
				// The accent of the native look: the author's accent-color, else Chrome's blue (a light blue in the dark scheme, where the mark on it is dark).
				const bool text = css_ascii_eq(k->value, "-godot-accent-text");
				if (p_ctx.style->accent_auto) {
					r_out = p_ctx.style->scheme_dark ? (text ? Color(0.2314f, 0.2314f, 0.2314f, 1.0f) : Color(0.6f, 0.7843f, 1.0f, 1.0f)) : (text ? Color(1, 1, 1, 1) : Color(0.0f, 0.4588f, 1.0f, 1.0f));
				} else {
					r_out = text ? (p_ctx.style->accent_color.get_luminance() > 0.5f ? Color(0, 0, 0, 1) : Color(1, 1, 1, 1)) : p_ctx.style->accent_color;
				}
				r.next();
				return true;
			}
			if ((css_ascii_eq(k->value, "accentcolor") || css_ascii_eq(k->value, "accentcolortext")) && p_ctx.style) {
				// The accent-color of the element (a control's own colour), Chrome's blue when it has none.
				const bool text = css_ascii_eq(k->value, "accentcolortext");
				const Color accent = p_ctx.style->accent_auto ? Color(0.0f, 0.4588f, 1.0f, 1.0f) : p_ctx.style->accent_color;
				r_out = text ? (accent.get_luminance() > 0.5f ? Color(0, 0, 0, 1) : Color(1, 1, 1, 1)) : accent;
				r.next();
				return true;
			}
			// The document's link colours (the body's link and alink attributes): what the UA rules for links use. vlink has no keyword: nothing
			// matches :visited, as nothing records a history.
			if (css_ascii_eq(k->value, "-webkit-link") || css_ascii_eq(k->value, "-webkit-activelink")) {
				r_out = css_document_link_color(p_ctx.dom, css_ascii_eq(k->value, "-webkit-link") ? 0 : 2);
				r.next();
				return true;
			}
			if (p_ctx.style && p_ctx.style->scheme_dark && css_dark_system_color(k->value, r_out)) {
				r.next();
				return true;
			}
			if (css_named_color(k->value, r_out)) {
				r.next();
				return true;
			}
			return false;
		}
		case CSS_TOKEN_FUNCTION: {
			String name = k->value;
			TokenReader save = r;
			TokenReader inner;
			r.enter_block(inner);
			if (parse_color_function(name, inner, p_ctx, r_out, p_depth)) {
				return true;
			}
			r = save;
			return false;
		}
		default:
			return false;
	}
}
} // namespace

bool css_resolve_scheme_dark(uint8_t p_scheme, bool p_prefers_dark) {
	const bool dark = p_scheme & ComputedStyle::COLOR_SCHEME_DARK;
	const bool light = p_scheme & ComputedStyle::COLOR_SCHEME_LIGHT;
	if (dark && !light) {
		return true;
	}
	return dark && light && p_prefers_dark;
}

bool css_dark_system_color(const String &p_name, Color &r_out) {
	for (const NamedColor &c : dark_system_colors) {
		if (css_ascii_eq(p_name, c.name)) {
			r_out = Color(((c.rgb >> 16) & 0xff) / 255.0f, ((c.rgb >> 8) & 0xff) / 255.0f, (c.rgb & 0xff) / 255.0f, 1.0f);
			return true;
		}
	}
	return false;
}

Vector<String> css_get_named_color_names() {
	Vector<String> out;
	for (int i = 0; i < named_color_count; i++) {
		out.push_back(named_colors[i].name);
	}
	return out;
}

static Color named_color_value(int p_index) {
	const uint32_t v = named_colors[p_index].rgb;
	return Color(((v >> 16) & 0xff) / 255.0f, ((v >> 8) & 0xff) / 255.0f, (v & 0xff) / 255.0f, 1.0f);
}

static SafeNumeric<uint64_t> named_color_compares;

uint64_t css_named_color_compare_count() {
	return named_color_compares.get();
}

bool css_named_color_by_scan(const String &p_name, Color &r_out) {
	for (int i = 0; i < named_color_count; i++) {
		if (css_ascii_eq(p_name, named_colors[i].name)) {
			r_out = named_color_value(i);
			return true;
		}
	}
	return false;
}

bool css_named_color(const String &p_name, Color &r_out) {
	// The table in the order of its names (made once; the first of two spellings of a name keeps it, as the scan found the first).
	struct Sorted {
		int index[named_color_count];
		int longest = 0;
	};
	static const Sorted sorted = [] {
		Sorted t;
		for (int i = 0; i < named_color_count; i++) {
			t.index[i] = i;
			t.longest = MAX(t.longest, (int)strlen(named_colors[i].name));
		}
		// (insertion sort, stable: the equal names stay in table order)
		for (int i = 1; i < named_color_count; i++) {
			const int v = t.index[i];
			int j = i - 1;
			while (j >= 0 && strcmp(named_colors[t.index[j]].name, named_colors[v].name) > 0) {
				t.index[j + 1] = t.index[j];
				j--;
			}
			t.index[j + 1] = v;
		}
		return t;
	}();
	const int length = p_name.length();
	if (length == 0 || length > sorted.longest) {
		return false;
	}
	// The name in lower case ASCII, in a buffer: no String is made for it.
	char lower[32];
	for (int i = 0; i < length; i++) {
		const char32_t c = p_name[i];
		if (c >= 0x80) {
			return false;
		}
		lower[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : (char)c;
	}
	lower[length] = 0;
	int lo = 0, hi = named_color_count - 1, found = -1;
	uint64_t compares = 0;
	while (lo <= hi) {
		const int mid = (lo + hi) / 2;
		compares++;
		const int c = strcmp(lower, named_colors[sorted.index[mid]].name);
		if (c == 0) {
			found = mid;
			hi = mid - 1; // the first of equal names, in table order
		} else if (c < 0) {
			hi = mid - 1;
		} else {
			lo = mid + 1;
		}
	}
	named_color_compares.add(compares);
	if (found < 0) {
		return false;
	}
	r_out = named_color_value(sorted.index[found]);
	return true;
}

bool css_parse_color(TokenReader &r_reader, const StyleContext &p_ctx, Color &r_out) {
	return parse_color_value(r_reader, p_ctx, r_out, 0);
}

String css_color_name_of(const Color &p_color) {
	if (p_color.a < 1.0f) {
		return String();
	}
	const uint32_t rgb = ((uint32_t)CLAMP((int)Math::round(p_color.r * 255.0f), 0, 255) << 16) | ((uint32_t)CLAMP((int)Math::round(p_color.g * 255.0f), 0, 255) << 8) | (uint32_t)CLAMP((int)Math::round(p_color.b * 255.0f), 0, 255);
	String found;
	for (int i = 0; i < named_color_count; i++) {
		if (named_colors[i].rgb == rgb) {
			// Two spellings of one colour (grey and gray, aqua and cyan): the first in the table.
			return String(named_colors[i].name);
		}
	}
	return found;
}

bool css_color_components(const Color &p_color, const String &p_space, double r_values[3]) {
	Space space;
	if (css_ascii_eq(p_space, "hsl")) {
		space = SP_HSL;
	} else if (css_ascii_eq(p_space, "hwb")) {
		space = SP_HWB;
	} else if (css_ascii_eq(p_space, "lab")) {
		space = SP_LAB;
	} else if (css_ascii_eq(p_space, "lch")) {
		space = SP_LCH;
	} else if (css_ascii_eq(p_space, "oklab")) {
		space = SP_OKLAB;
	} else if (css_ascii_eq(p_space, "oklch")) {
		space = SP_OKLCH;
	} else {
		return false;
	}
	const Vec3 v = to_space(p_color, space);
	for (int i = 0; i < 3; i++) {
		r_values[i] = v.v[i];
	}
	return true;
}

Color css_srgb_to_linear(const Color &p_c) {
	return Color((float)srgb_to_lin(p_c.r), (float)srgb_to_lin(p_c.g), (float)srgb_to_lin(p_c.b), p_c.a);
}

Color css_linear_to_srgb(const Color &p_c) {
	return Color((float)lin_to_srgb(p_c.r), (float)lin_to_srgb(p_c.g), (float)lin_to_srgb(p_c.b), p_c.a);
}

String css_serialize_color(const Color &p_color) {
	int r = CLAMP((int)Math::round(p_color.r * 255.0f), 0, 255);
	int g = CLAMP((int)Math::round(p_color.g * 255.0f), 0, 255);
	int b = CLAMP((int)Math::round(p_color.b * 255.0f), 0, 255);
	int a8 = CLAMP((int)Math::round(p_color.a * 255.0f), 0, 255);
	if (a8 == 255) {
		return vformat("rgb(%d, %d, %d)", r, g, b);
	}
	// Blink: two decimals when they round-trip to the same 8-bit alpha, else three.
	double a2 = Math::round(p_color.a * 100.0) / 100.0;
	double alpha = (int)Math::round(a2 * 255.0) == a8 ? a2 : Math::round(p_color.a * 1000.0) / 1000.0;
	return vformat("rgba(%d, %d, %d, %s)", r, g, b, css_format_number(alpha));
}

} // namespace HtmlUI
