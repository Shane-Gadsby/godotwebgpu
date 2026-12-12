/**************************************************************************/
/*  test_html_ui_emoji_font_option.h                                      */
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

#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/tests/test_html_ui_emoji.h"

// The html_ui_emoji_font build option: with it on, an emoji face is built in and draws an emoji when the project names none, with the
// platform's fonts off (a web export); with it off (the default) nothing is built in and the emoji has no face. The test follows the build
// it runs in, so each of the two builds checks its own half.

namespace TestHtmlUIEmojiFontOption {

using namespace HtmlUI;
using TestHtmlUIEmoji::Page;

TEST_CASE("[HtmlUI][EmojiFont] a built-in emoji face draws an emoji when the project names none") {
	// No emoji face set, no system fonts: only what is built in can draw it.
	Page page(Vector<String>{ "a&#x1F600;b" }, false, false);
	const Vector<Glyph> glyphs = page.glyphs_of(0);
	int emoji_glyphs = 0;
	for (const Glyph &g : glyphs) {
		emoji_glyphs += g.font_rid.is_valid() && TS->font_get_name(g.font_rid).contains("Emoji") ? 1 : 0;
	}
	// With the option on the colour face draws it; off, the code point has no face (a hex box, which has no font).
	CHECK(emoji_glyphs == (FontResolver::has_builtin_emoji_font() ? 1 : 0));
}

} // namespace TestHtmlUIEmojiFontOption
