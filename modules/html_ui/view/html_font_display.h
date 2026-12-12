/**************************************************************************/
/*  html_font_display.h                                                   */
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

#include "../css/css_types.h"
#include "../layout/layout_tree.h"

#include "core/templates/local_vector.h"
#include "scene/resources/font.h"

class HtmlView;

namespace HtmlUI {

// font-display (CSS Fonts 4 section 4.4) for the @font-face rules of one HtmlView (task 233).
//
// A face a page names loads synchronously, so with no delay (the default) every face is registered at once and font-display changes
// nothing, as in Chrome when the font arrives at once. With a load delay (HtmlView.font_load_delay, or the project setting
// `html_ui/debug/font_load_delay`, in seconds: a slow disk, a throttled export) the periods run as Chrome runs them. The font is
// the page's own for a family while it is loaded; before that text set in it is either invisible (the block period: laid out with
// the fallback font and not drawn) or in the fallback font:
//
//   auto, block   block period 3 s, then fallback; the font swaps in whenever it arrives
//   swap          no block period; swaps in whenever it arrives
//   fallback      block period 100 ms; swaps in only if it arrives within 3 s
//   optional      block period 100 ms; never swaps in (a font that is not there by then is for the next page)
//
// The periods count from the first time the face was wanted: here the start of the document.
class FontDisplay {
public:
	enum Display : uint8_t {
		AUTO,
		BLOCK,
		SWAP,
		FALLBACK,
		OPTIONAL,
	};
	static constexpr double BLOCK_LONG = 3.0; // seconds
	static constexpr double BLOCK_SHORT = 0.1;
	static constexpr double SWAP_LIMIT = 3.0;

	static Display parse(const CssTokenList &p_value);
	// Whether the face is wanted for a font that arrives after p_seconds, and how long its text is invisible before that.
	static double block_period(Display p_display);
	static bool swaps_in(Display p_display, double p_seconds);

private:
	struct Pending {
		String family;
		int weight = 400;
		FontStyle style = FONT_STYLE_NORMAL;
		Ref<Font> font;
		Vector<Vector2i> ranges;
		Display display = AUTO;
		double delay = 0.0; // when the font arrives
		bool blocked = false; // the family is counted as blocked
		bool done = false; // registered, or given up
	};
	LocalVector<Pending> pending;
	double elapsed = 0.0;
	float load_delay = -1.0f; // -1: the project setting

public:
	void set_load_delay(float p_seconds) { load_delay = p_seconds; }
	float get_load_delay() const;
	// A new set of faces: what was waiting is forgotten, and the families it blocked are free.
	void begin();
	// One face of the page: registered now, or when it arrives and the display says so.
	void add(const String &p_family, int p_weight, FontStyle p_style, const Ref<Font> &p_font, const Vector<Vector2i> &p_ranges, Display p_display);
	// Moves the clock. True when something changed that needs a new layout and picture (a face arrived, a block period ended).
	bool tick(double p_delta);
	bool is_waiting() const { return !pending.is_empty(); }
	~FontDisplay() { begin(); }
};

} // namespace HtmlUI
