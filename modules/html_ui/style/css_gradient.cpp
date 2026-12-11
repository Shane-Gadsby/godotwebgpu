/**************************************************************************/
/*  css_gradient.cpp                                                      */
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

// Gradients (CSS Images 3 and 4): linear, radial, conic and their repeating forms; and <image> in general.

namespace HtmlUI {

static bool _parse_stops(TokenReader &r_reader, const StyleContext &p_ctx, bool p_angular, Gradient &r_out, bool p_first_part_consumed) {
	TokenReader part;
	int count = 0;
	while (r_reader.split_comma(part)) {
		// A part is either a transition hint (one position) or a colour with up to two positions.
		const CssToken *k = part.peek();
		if (!k) {
			return false;
		}
		Color c;
		TokenReader probe = part;
		bool is_color = css_parse_color(probe, p_ctx, c);
		auto read_position = [&](TokenReader &rd, Length &l) -> bool {
			if (p_angular) {
				double deg;
				TokenReader save = rd;
				if (css_parse_angle(rd, p_ctx, deg, true)) {
					l = Length::make_percent((float)(deg / 360.0 * 100.0));
					return true;
				}
				rd = save;
			}
			return css_parse_length_percentage(rd, p_ctx, l);
		};
		if (!is_color) {
			Length pos;
			if (!read_position(part, pos) || !part.at_end() || count == 0) {
				return false;
			}
			ColorStop hint;
			hint.is_hint = true;
			hint.position = pos;
			r_out.stops.push_back(hint);
			count++;
			continue;
		}
		part = probe;
		ColorStop s;
		s.color = c;
		s.position = Length::make(Length::AUTO);
		if (!part.at_end()) {
			Length p1;
			if (!read_position(part, p1)) {
				return false;
			}
			s.position = p1;
			r_out.stops.push_back(s);
			count++;
			if (!part.at_end()) {
				Length p2;
				if (!read_position(part, p2) || !part.at_end()) {
					return false;
				}
				ColorStop s2 = s;
				s2.position = p2;
				r_out.stops.push_back(s2);
				count++;
			}
			continue;
		}
		r_out.stops.push_back(s);
		count++;
	}
	return count >= 2 || (count >= 1 && p_first_part_consumed && false);
}

static bool _config_starts(TokenReader p_part) {
	const CssToken *k = p_part.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_DIMENSION || k->type == CSS_TOKEN_PERCENTAGE || k->type == CSS_TOKEN_NUMBER) {
		return true;
	}
	if (k->type == CSS_TOKEN_FUNCTION) {
		return css_ascii_eq(k->value, "calc") || css_ascii_eq(k->value, "min") || css_ascii_eq(k->value, "max") || css_ascii_eq(k->value, "clamp");
	}
	if (k->type == CSS_TOKEN_IDENT) {
		static const char *kw[] = { "circle", "ellipse", "closest-side", "closest-corner", "farthest-side", "farthest-corner", "at", "in", "to", "from" };
		for (const char *w : kw) {
			if (css_ascii_eq(k->value, w)) {
				return true;
			}
		}
	}
	return false;
}

bool css_parse_gradient(TokenReader &r_reader, const StyleContext &p_ctx, Gradient &r_out) {
	const CssToken *k = r_reader.peek();
	if (!k || k->type != CSS_TOKEN_FUNCTION) {
		return false;
	}
	String name = k->value.to_lower();
	bool repeating = name.begins_with("repeating-");
	if (repeating) {
		name = name.substr(10);
	}
	if (name != "linear-gradient" && name != "radial-gradient" && name != "conic-gradient") {
		return false;
	}
	TokenReader save = r_reader;
	TokenReader inner;
	r_reader.enter_block(inner);
	Gradient g;
	g.repeating = repeating;
	bool ok = true;

	// Optional configuration part.
	TokenReader peek_part = inner;
	TokenReader first;
	bool have_first = peek_part.split_comma(first);
	if (!have_first) {
		r_reader = save;
		return false;
	}
	bool config = _config_starts(first);
	if (config) {
		inner = peek_part; // Past the configuration's comma.
		if (name == "linear-gradient") {
			g.angle_deg = 180.0f;
			if (first.accept_ident("to")) {
				uint8_t bits = 0;
				for (int i = 0; i < 2; i++) {
					if (first.accept_ident("top")) {
						bits |= 1;
					} else if (first.accept_ident("right")) {
						bits |= 2;
					} else if (first.accept_ident("bottom")) {
						bits |= 4;
					} else if (first.accept_ident("left")) {
						bits |= 8;
					}
				}
				ok = bits != 0 && !((bits & 1) && (bits & 4)) && !((bits & 2) && (bits & 8));
				g.to_corner = bits;
				// Single sides map to angles for simplicity of consumers.
				if (bits == 1) {
					g.angle_deg = 0;
					g.to_corner = 0;
				} else if (bits == 2) {
					g.angle_deg = 90;
					g.to_corner = 0;
				} else if (bits == 4) {
					g.angle_deg = 180;
					g.to_corner = 0;
				} else if (bits == 8) {
					g.angle_deg = 270;
					g.to_corner = 0;
				}
			} else {
				double deg;
				ok = css_parse_angle(first, p_ctx, deg, true);
				g.angle_deg = (float)deg;
			}
			if (first.accept_ident("in")) {
				first.next();
			}
			ok = ok && first.at_end();
		} else if (name == "radial-gradient") {
			g.radial_size[0] = Length::make(Length::AUTO);
			g.radial_size[1] = Length::make(Length::AUTO);
			bool shape_given = false, extent_given = false;
			int nlens = 0;
			Length lens[2];
			while (ok && !first.at_end()) {
				if (first.accept_ident("circle")) {
					g.radial_circle = true;
					shape_given = true;
				} else if (first.accept_ident("ellipse")) {
					g.radial_circle = false;
					shape_given = true;
				} else if (first.accept_ident("closest-side")) {
					g.radial_extent = 0;
					extent_given = true;
				} else if (first.accept_ident("closest-corner")) {
					g.radial_extent = 1;
					extent_given = true;
				} else if (first.accept_ident("farthest-side")) {
					g.radial_extent = 2;
					extent_given = true;
				} else if (first.accept_ident("farthest-corner")) {
					g.radial_extent = 3;
					extent_given = true;
				} else if (first.accept_ident("at")) {
					Length pos[2];
					ok = css_parse_position(first, p_ctx, pos);
					g.center[0] = pos[0];
					g.center[1] = pos[1];
				} else if (first.accept_ident("in")) {
					first.next();
				} else if (nlens < 2) {
					ok = css_parse_length_percentage(first, p_ctx, lens[nlens++]);
				} else {
					ok = false;
				}
			}
			if (ok && nlens > 0) {
				if (extent_given || (g.radial_circle && nlens != 1) || (shape_given && !g.radial_circle && nlens != 2)) {
					ok = false;
				}
				if (!shape_given) {
					g.radial_circle = nlens == 1;
				}
				if (g.radial_circle && (nlens != 1 || lens[0].percent != 0.0f)) {
					ok = false;
				}
				if (!g.radial_circle && nlens != 2) {
					ok = false;
				}
				g.radial_size[0] = lens[0];
				g.radial_size[1] = g.radial_circle ? lens[0] : lens[1];
			}
		} else {
			g.angle_deg = 0.0f;
			while (ok && !first.at_end()) {
				if (first.accept_ident("from")) {
					double deg;
					ok = css_parse_angle(first, p_ctx, deg, true);
					g.angle_deg = (float)deg;
				} else if (first.accept_ident("at")) {
					Length pos[2];
					ok = css_parse_position(first, p_ctx, pos);
					g.center[0] = pos[0];
					g.center[1] = pos[1];
				} else if (first.accept_ident("in")) {
					first.next();
				} else {
					ok = false;
				}
			}
		}
	} else if (name == "conic-gradient") {
		g.angle_deg = 0.0f;
	}
	ok = ok && _parse_stops(inner, p_ctx, name == "conic-gradient", g, false);
	if (ok) {
		// A hint cannot be first or last.
		if (g.stops.is_empty() || g.stops[0].is_hint || g.stops[g.stops.size() - 1].is_hint) {
			ok = false;
		}
	}
	if (!ok) {
		r_reader = save;
		return false;
	}
	g.kind = name == "linear-gradient" ? Gradient::LINEAR : (name == "radial-gradient" ? Gradient::RADIAL : Gradient::CONIC);
	r_out = g;
	return true;
}

bool css_parse_image(TokenReader &r_reader, const StyleContext &p_ctx, BackgroundLayer &r_layer) {
	const CssToken *k = r_reader.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_IDENT && css_ascii_eq(k->value, "none")) {
		r_reader.next();
		r_layer.image_kind = BackgroundLayer::IMAGE_NONE;
		return true;
	}
	String url;
	if (css_parse_url(r_reader, p_ctx, url)) {
		r_layer.image_kind = BackgroundLayer::IMAGE_URL;
		r_layer.url = url;
		return true;
	}
	Gradient g;
	if (css_parse_gradient(r_reader, p_ctx, g)) {
		r_layer.image_kind = BackgroundLayer::IMAGE_GRADIENT;
		r_layer.gradient = g;
		return true;
	}
	return false;
}

} // namespace HtmlUI
