/**************************************************************************/
/*  test_html_ui_msdf_specks.h                                            */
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

#include "core/os/os.h"
#include "scene/resources/font.h"
#include "servers/text/text_server.h"
#include "tests/test_macros.h"

// MSDF glyphs with no specks (task 581). Where a pixel is level with the tangent of a sharp corner's edge, the generator took the sign
// of its distance from rounding noise, so isolated pixels far outside the glyph read "inside" in the glyph's atlas rectangle and drew as
// specks around the letters (a Label with an MSDF import does the same, so the cause is the font module's generator, not the page).
// tests/fonts/TestSpikes.otf (make_test_spikes.py) has glyphs with that corner; the font module now corrects the sign of each pixel
// from the scanline fill of the shape. The check reads the atlas back: the pixels whose median says "inside" must be one blob per glyph.
// A font nobody ships a copy of (Megrath, licence unknown) is tried too when HTML_UI_MSDF_FONT names its file; without it that test SKIPs.
// Task 589: the same tip also left hairlines. Past the tip the extension of its edge keeps a channel, and so the median, near zero for tens of
// pixels: a ray of partial coverage on empty ground (through the bowl of Megrath's 'a', grey dots by its foot). The alpha channel holds the
// true distance, so a ray pixel is one the median draws with some coverage (at twice the source size, the shader's ramp) that the true
// distance puts more than a pixel and a half outside. TestSpikes F and G have a bar off to the tip's left to give the ray room to run (A to E show it too, in a few pixels).

namespace TestHtmlUIMsdfSpecks {

// Pixels of the glyph's atlas rectangle that read "inside" (median of r, g, b above one half) and are not in its largest blob (8-connected).
static int stray_inside_pixels(const Ref<Image> &p_atlas, const Rect2i &p_rect, int *r_blobs = nullptr) {
	const int w = p_rect.size.x, h = p_rect.size.y;
	Vector<uint8_t> inside, seen;
	inside.resize(w * h);
	seen.resize(w * h);
	inside.fill(0);
	seen.fill(0);
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			const Color c = p_atlas->get_pixel(p_rect.position.x + x, p_rect.position.y + y);
			const float median = MAX(MIN(c.r, c.g), MIN(MAX(c.r, c.g), c.b));
			inside.write[y * w + x] = median > 0.5f ? 1 : 0;
		}
	}
	int total = 0, largest = 0, blobs = 0;
	for (int start = 0; start < w * h; start++) {
		if (!inside[start] || seen[start]) {
			continue;
		}
		blobs++;
		int size = 0;
		Vector<int> stack;
		stack.push_back(start);
		seen.write[start] = 1;
		while (!stack.is_empty()) {
			const int at = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			size++;
			const int ax = at % w, ay = at / w;
			for (int dy = -1; dy <= 1; dy++) {
				for (int dx = -1; dx <= 1; dx++) {
					const int nx = ax + dx, ny = ay + dy;
					if (nx >= 0 && ny >= 0 && nx < w && ny < h && inside[ny * w + nx] && !seen[ny * w + nx]) {
						seen.write[ny * w + nx] = 1;
						stack.push_back(ny * w + nx);
					}
				}
			}
		}
		total += size;
		largest = MAX(largest, size);
	}
	if (r_blobs) {
		*r_blobs = blobs;
	}
	return total - largest;
}

// Renders p_chars from the MSDF font at its source size and returns the stray pixels of each glyph (-1 for a glyph with no bitmap).
static Vector<int> glyph_specks(const String &p_path, const String &p_chars) {
	Ref<FontFile> font;
	font.instantiate();
	Vector<int> result;
	if (font->load_dynamic_font(p_path) != OK) {
		return result;
	}
	font->set_multichannel_signed_distance_field(true);
	TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
	const RID rid = font->get_rids()[0];
	const Vector2i size(font->get_msdf_size(), 0);
	for (int i = 0; i < p_chars.length(); i++) {
		const int64_t glyph = ts->font_get_glyph_index(rid, size.x, p_chars[i], 0);
		ts->font_render_glyph(rid, size, glyph);
		const int idx = ts->font_get_glyph_texture_idx(rid, size, glyph);
		const Rect2i uv = Rect2i(ts->font_get_glyph_uv_rect(rid, size, glyph));
		Ref<Image> atlas = idx >= 0 ? ts->font_get_texture_image(rid, size, idx) : Ref<Image>();
		if (atlas.is_null() || uv.size.x <= 0) {
			result.push_back(-1);
			continue;
		}
		atlas->convert(Image::FORMAT_RGBA8);
		result.push_back(stray_inside_pixels(atlas, uv));
	}
	return result;
}

// Pixels of the glyph's atlas rectangle that the median draws as partly covered at twice the source size while the true distance (the alpha
// channel) says they are over a pixel and a half outside the glyph.
static int ray_pixels(const Ref<Image> &p_atlas, const Rect2i &p_rect, int p_pixel_range) {
	const float to_px = 2.0f * p_pixel_range;
	int count = 0;
	for (int y = 0; y < p_rect.size.y; y++) {
		for (int x = 0; x < p_rect.size.x; x++) {
			const Color c = p_atlas->get_pixel(p_rect.position.x + x, p_rect.position.y + y);
			const float median = MAX(MIN(c.r, c.g), MIN(MAX(c.r, c.g), c.b));
			const float coverage = CLAMP((median - 0.5f) * to_px * 2.0f / 4.0f + 0.5f, 0.0f, 1.0f);
			if ((c.a - 0.5f) * to_px < -1.5f && coverage > 0.1f) {
				count++;
			}
		}
	}
	return count;
}

// Renders p_chars from the MSDF font at its source size and returns the ray pixels of each glyph (-1 for a glyph with no bitmap).
static Vector<int> glyph_rays(const String &p_path, const String &p_chars) {
	Ref<FontFile> font;
	font.instantiate();
	Vector<int> result;
	if (font->load_dynamic_font(p_path) != OK) {
		return result;
	}
	font->set_multichannel_signed_distance_field(true);
	TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
	const RID rid = font->get_rids()[0];
	const Vector2i size(font->get_msdf_size(), 0);
	for (int i = 0; i < p_chars.length(); i++) {
		const int64_t glyph = ts->font_get_glyph_index(rid, size.x, p_chars[i], 0);
		ts->font_render_glyph(rid, size, glyph);
		const int idx = ts->font_get_glyph_texture_idx(rid, size, glyph);
		const Rect2i uv = Rect2i(ts->font_get_glyph_uv_rect(rid, size, glyph));
		Ref<Image> atlas = idx >= 0 ? ts->font_get_texture_image(rid, size, idx) : Ref<Image>();
		if (atlas.is_null() || uv.size.x <= 0) {
			result.push_back(-1);
			continue;
		}
		atlas->convert(Image::FORMAT_RGBA8);
		result.push_back(ray_pixels(atlas, uv, font->get_msdf_pixel_range()));
	}
	return result;
}

TEST_CASE("[HtmlUI][TextServer][MsdfSpecks] a glyph with a very sharp serif has no specks of inside around it") {
	const Vector<int> specks = glyph_specks("modules/html_ui/tests/fonts/TestSpikes.otf", "ABCDE");
	REQUIRE(specks.size() == 5);
	for (int i = 0; i < 5; i++) {
		CAPTURE(i);
		CHECK(specks[i] == 0);
	}
}

TEST_CASE("[HtmlUI][TextServer][MsdfSpecks] the extension of a very sharp serif's edge draws no hairline across empty ground") {
	const Vector<int> rays = glyph_rays("modules/html_ui/tests/fonts/TestSpikes.otf", "ABCDEFG");
	REQUIRE(rays.size() == 7);
	for (int i = 0; i < 7; i++) {
		CAPTURE(i);
		CHECK(rays[i] == 0);
	}
}

TEST_CASE("[HtmlUI][TextServer][MsdfSpecks] a font given by HTML_UI_MSDF_FONT has no specks of inside around its glyphs") {
	const String path = OS::get_singleton()->get_environment("HTML_UI_MSDF_FONT");
	if (path.is_empty()) {
		MESSAGE("SKIP: HTML_UI_MSDF_FONT is not set");
		return;
	}
	const String chars = "ESCAPEescapeTuckr0123";
	const Vector<int> specks = glyph_specks(path, chars);
	REQUIRE(specks.size() == chars.length());
	for (int i = 0; i < specks.size(); i++) {
		CAPTURE(String::chr(chars[i]));
		CHECK(specks[i] == 0);
	}
}

TEST_CASE("[HtmlUI][TextServer][MsdfSpecks] a font given by HTML_UI_MSDF_FONT has no hairlines across empty ground") {
	const String path = OS::get_singleton()->get_environment("HTML_UI_MSDF_FONT");
	if (path.is_empty()) {
		MESSAGE("SKIP: HTML_UI_MSDF_FONT is not set");
		return;
	}
	const String chars = "ESCAPEescapeTuckr0123";
	const Vector<int> rays = glyph_rays(path, chars);
	REQUIRE(rays.size() == chars.length());
	for (int i = 0; i < rays.size(); i++) {
		CAPTURE(String::chr(chars[i]));
		CHECK(rays[i] == 0);
	}
}

} // namespace TestHtmlUIMsdfSpecks
