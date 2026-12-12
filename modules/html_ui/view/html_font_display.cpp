/**************************************************************************/
/*  html_font_display.cpp                                                 */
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

#include "html_font_display.h"

#include "core/config/project_settings.h"

namespace HtmlUI {

FontDisplay::Display FontDisplay::parse(const CssTokenList &p_value) {
	for (const CssToken &t : p_value) {
		if (t.type == CSS_TOKEN_IDENT) {
			const String v = t.value.to_lower();
			if (v == "block") {
				return BLOCK;
			} else if (v == "swap") {
				return SWAP;
			} else if (v == "fallback") {
				return FALLBACK;
			} else if (v == "optional") {
				return OPTIONAL;
			}
		}
	}
	return AUTO;
}

double FontDisplay::block_period(Display p_display) {
	switch (p_display) {
		case SWAP:
			return 0.0;
		case FALLBACK:
		case OPTIONAL:
			return BLOCK_SHORT;
		default:
			return BLOCK_LONG;
	}
}

bool FontDisplay::swaps_in(Display p_display, double p_seconds) {
	switch (p_display) {
		case FALLBACK:
			return p_seconds <= SWAP_LIMIT;
		case OPTIONAL:
			return p_seconds <= BLOCK_SHORT; // it is only ever used if it was there by the end of the block period
		default:
			return true;
	}
}

float FontDisplay::get_load_delay() const {
	if (load_delay >= 0.0f) {
		return load_delay;
	}
	return ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/debug/font_load_delay") ? (float)(double)GLOBAL_GET("html_ui/debug/font_load_delay") : 0.0f;
}

void FontDisplay::begin() {
	for (Pending &p : pending) {
		if (p.blocked) {
			FontResolver::block_family(p.family, false);
		}
	}
	pending.clear();
	elapsed = 0.0;
}

void FontDisplay::add(const String &p_family, int p_weight, FontStyle p_style, const Ref<Font> &p_font, const Vector<Vector2i> &p_ranges, Display p_display) {
	const double delay = get_load_delay();
	if (delay <= 0.0) {
		FontResolver::register_font_face(p_family, p_weight, p_style, p_font, p_ranges);
		return;
	}
	Pending p;
	p.family = p_family;
	p.weight = p_weight;
	p.style = p_style;
	p.font = p_font;
	p.ranges = p_ranges;
	p.display = p_display;
	p.delay = delay;
	if (block_period(p_display) > 0.0) {
		p.blocked = true;
		FontResolver::block_family(p_family, true);
	}
	pending.push_back(p);
}

bool FontDisplay::tick(double p_delta) {
	if (pending.is_empty()) {
		return false;
	}
	elapsed += p_delta;
	bool changed = false;
	for (Pending &p : pending) {
		if (p.done) {
			continue;
		}
		// The block period ends when it runs out or the font arrives, whichever is first.
		if (p.blocked && elapsed >= MIN(block_period(p.display), p.delay)) {
			FontResolver::block_family(p.family, false);
			p.blocked = false;
			changed = true;
		}
		if (elapsed >= p.delay) {
			p.done = true;
			if (swaps_in(p.display, p.delay)) {
				FontResolver::register_font_face(p.family, p.weight, p.style, p.font, p.ranges);
			}
			changed = true;
		}
	}
	return changed;
}

} // namespace HtmlUI
