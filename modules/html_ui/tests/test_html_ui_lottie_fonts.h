/**************************************************************************/
/*  test_html_ui_lottie_fonts.h                                           */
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

#include "core/io/file_access.h"
#include "core/io/image.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/dotlottie.h"
#include "modules/html_ui/view/lottie_player.h"

// Task 377: text layers in a font that is a file (a data URI in the JSON, or f/ in a dotLottie) or only a name (drawn with the fallback
// font), against dotlottie-web in Chrome (tests/lottie/dotlottie_reference.mjs makes references/dl_*.png); and merge paths (mm), which
// no browser player draws (lottie-web has no mm and ThorVG leaves it out), against the shape the operation has by definition.
// A build without the `lottie` option or the zip module skips what needs them.

namespace TestHtmlUILottieFonts {

using namespace HtmlUI;

static const char *SAMPLES = "res://modules/html_ui/tests/lottie/samples/";
static const char *REFERENCES = "res://modules/html_ui/tests/lottie/references/";

#define SKIP_WITHOUT_FONTS() \
	if (!LottiePlayer::is_supported() || !DotLottie::is_supported()) { \
		MESSAGE("built without the lottie option or the zip module: skipped"); \
		return; \
	}

static Color over_white(const Color &p_c) {
	return Color(p_c.r * p_c.a + (1.0f - p_c.a), p_c.g * p_c.a + (1.0f - p_c.a), p_c.b * p_c.a + (1.0f - p_c.a), 1.0f);
}

// The share of pixels where a channel is over 40/255 away, both laid over white.
static double share_off(const Ref<Image> &p_a, const Ref<Image> &p_b) {
	REQUIRE(p_a.is_valid());
	REQUIRE(p_b.is_valid());
	REQUIRE(p_a->get_size() == p_b->get_size());
	int64_t off = 0;
	for (int y = 0; y < p_a->get_height(); y++) {
		for (int x = 0; x < p_a->get_width(); x++) {
			const Color a = over_white(p_a->get_pixel(x, y)), b = over_white(p_b->get_pixel(x, y));
			if (MAX(MAX(Math::abs(a.r - b.r), Math::abs(a.g - b.g)), Math::abs(a.b - b.b)) * 255.0 > 40.0) {
				off++;
			}
		}
	}
	return (double)off / (double)(p_a->get_width() * p_a->get_height());
}

static Ref<Image> reference(const String &p_name) {
	Ref<Image> img = Image::load_from_file(vformat("%sdl_%s_f0.png", REFERENCES, p_name));
	REQUIRE_MESSAGE(img.is_valid(), vformat("missing reference %s", p_name));
	img->convert(Image::FORMAT_RGBA8);
	return img;
}

// The first frame of a sample (a .json or a dotLottie) at 200x80; p_with_fonts false leaves a dotLottie's f/ folder out.
static Ref<Image> draw(const String &p_file, bool p_with_fonts = true) {
	LottiePlayer player;
	Vector<uint8_t> bytes;
	DotLottie::Info info;
	if (p_file.ends_with(".lottie")) {
		REQUIRE(DotLottie::read(String(SAMPLES) + p_file, bytes, &info) == OK);
	} else {
		bytes = FileAccess::get_file_as_bytes(String(SAMPLES) + p_file);
	}
	REQUIRE(bytes.size() > 0);
	REQUIRE(player.load(bytes.ptr(), bytes.size(), 8192, p_with_fonts ? &info.fonts : nullptr) == OK);
	REQUIRE(player.get_texture(Vector2i(200, 80)).is_valid());
	return player.get_image();
}

TEST_CASE("[HtmlUI][Lottie][Fonts] text in a named, an embedded and a filed font matches dotlottie-web") {
	SKIP_WITHOUT_FONTS();
	CHECK(share_off(draw("text_named.json"), reference("text_named")) < 0.004);
	CHECK(share_off(draw("text_embedded.json"), reference("text_embedded")) < 0.004);
	CHECK(share_off(draw("font_file.lottie"), reference("font_file")) < 0.004);
}

TEST_CASE("[HtmlUI][Lottie][Fonts] the font comparison tells the fonts apart") {
	SKIP_WITHOUT_FONTS();
	// Each picture against another's reference is far off: a font that was not found, or found wrong, cannot pass the test above.
	CHECK(share_off(draw("text_named.json"), reference("text_embedded")) > 0.02);
	CHECK(share_off(draw("text_embedded.json"), reference("text_named")) > 0.02);
	// A dotLottie's font file that is not handed to the player is not found: the fallback font is drawn instead.
	CHECK(share_off(draw("font_file.lottie", false), reference("font_file")) > 0.02);
	CHECK(share_off(draw("font_file.lottie", false), reference("text_named")) < 1.0); // (drew something, did not fail)
}

// Malformed fonts (thirdparty/thorvg/patches/0008): ThorVG took the length of a name a garbled file left out.
TEST_CASE("[HtmlUI][Lottie][Fonts] text whose font has no name is drawn with the fallback font") {
	SKIP_WITHOUT_FONTS();
	ERR_PRINT_OFF;
	// text_named.json with the "f" key of its text document spelt "#": no font name to look for, as for a font that is not found.
	const Ref<Image> no_doc_name = draw("bad_text_font.json");
	// text_embedded.json with the font list's "fName" key spelt "#Name": the font cannot be found by the text's name.
	const Ref<Image> no_font_name = draw("bad_font_name.json");
	// text_embedded.json whose font data is no font: the text is drawn with the fallback font, and the data is freed.
	const Ref<Image> no_font_data = draw("bad_font_data.json");
	ERR_PRINT_ON;
	CHECK(share_off(no_doc_name, reference("text_named")) < 0.004);
	// Drawn, in the fallback font or in a font of that name that an earlier test registered.
	for (const Ref<Image> &img : { no_font_name, no_font_data }) {
		int inked = 0;
		for (int y = 0; y < img->get_height(); y++) {
			for (int x = 0; x < img->get_width(); x++) {
				inked += img->get_pixel(x, y).a > 0.5f ? 1 : 0;
			}
		}
		CHECK(inked > 50);
	}
}

// ---- Merge paths ----

// A group of two rectangles above a merge path of the given mode and a red fill: A (top of the list) spans x 10 to 60, B (the one
// nearest the merge path) x 40 to 90, both y 25 to 75, on a 100x100 picture.
static String merge_sample(int p_mode, bool p_single = false) {
	const String rect_a = "{\"ty\":\"rc\",\"d\":1,\"s\":{\"a\":0,\"k\":[50,50]},\"p\":{\"a\":0,\"k\":[35,50]},\"r\":{\"a\":0,\"k\":0}}";
	const String rect_b = "{\"ty\":\"rc\",\"d\":1,\"s\":{\"a\":0,\"k\":[50,50]},\"p\":{\"a\":0,\"k\":[65,50]},\"r\":{\"a\":0,\"k\":0}}";
	const String items = (p_single ? rect_a : rect_a + "," + rect_b) + ",{\"ty\":\"mm\",\"mm\":" + itos(p_mode) + ",\"nm\":\"Merge\"},{\"ty\":\"fl\",\"c\":{\"a\":0,\"k\":[1,0,0,1]},\"o\":{\"a\":0,\"k\":100},\"r\":1},"
																												  "{\"ty\":\"tr\",\"p\":{\"a\":0,\"k\":[0,0]},\"a\":{\"a\":0,\"k\":[0,0]},\"s\":{\"a\":0,\"k\":[100,100]},\"r\":{\"a\":0,\"k\":0},\"o\":{\"a\":0,\"k\":100}}";
	return "{\"v\":\"5.7.0\",\"fr\":30,\"ip\":0,\"op\":30,\"w\":100,\"h\":100,\"nm\":\"mm\",\"ddd\":0,\"assets\":[],\"layers\":[{\"ddd\":0,\"ind\":1,\"ty\":4,\"nm\":\"l\",\"sr\":1,\"ks\":{\"o\":{\"a\":0,\"k\":100},\"r\":{\"a\":0,\"k\":0},"
		   "\"p\":{\"a\":0,\"k\":[0,0,0]},\"a\":{\"a\":0,\"k\":[0,0,0]},\"s\":{\"a\":0,\"k\":[100,100,100]}},\"ao\":0,\"shapes\":[{\"ty\":\"gr\",\"it\":[" +
			items + "]}],\"ip\":0,\"op\":30,\"st\":0,\"bm\":0}]}";
}

// Whether the red of the fill is there at (x, 50): the pixel's alpha over half.
static String covered(int p_mode, bool p_single = false) {
	const String text = merge_sample(p_mode, p_single);
	LottiePlayer player;
	REQUIRE(player.load((const uint8_t *)text.utf8().get_data(), text.utf8().length()) == OK);
	REQUIRE(player.get_texture(Vector2i(100, 100)).is_valid());
	const Ref<Image> img = player.get_image();
	String out;
	for (const int x : { 25, 50, 75, 5, 95 }) { // A only, both, B only, neither side
		const Color c = img->get_pixel(x, 50);
		out += c.a > 0.5f ? "1" : "0";
		if (c.a > 0.5f) {
			CHECK(c.r > 0.9f);
		}
	}
	return out;
}

TEST_CASE("[HtmlUI][Lottie][MergePaths] add, subtract, intersect and exclude make the shapes their names say") {
	SKIP_WITHOUT_FONTS();
	// columns: A only, overlap, B only, left of both, right of both
	CHECK(covered(1) == "11100"); // merge: the paths together, as they are
	CHECK(covered(2) == "11100"); // add: the union
	CHECK(covered(3) == "10000"); // subtract: the nearest path (B) taken from the others (A)
	CHECK(covered(4) == "01000"); // intersect: only where they overlap
	CHECK(covered(5) == "10100"); // exclude intersections: not where they overlap
	// One path has nothing to merge with: it stays as it is, as lottie-web and dotlottie-web draw it.
	CHECK(covered(4, true) == "11000");
}

} // namespace TestHtmlUILottieFonts
