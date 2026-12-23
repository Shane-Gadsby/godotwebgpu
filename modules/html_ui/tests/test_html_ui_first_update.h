/**************************************************************************/
/*  test_html_ui_first_update.h                                           */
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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "scene/resources/font.h"
#include "servers/text/text_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_internal.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/layout/paragraph_cache.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_font_display.h"
#include "modules/html_ui/view/html_view.h"

// What a page's first update costs (task 514): a font nothing has drawn with is copied, measured and given a RID without opening a face
// (a WOFF2 face is decompressed whole each time one is opened), the measurements that need a glyph wait until a style asks, and the first
// layout of a page waits for its local fonts instead of measuring and shaping in the fallback first.

namespace TestHtmlUIFirstUpdate {

using namespace HtmlUI;

static const String DIR = "user://html_ui_first_update";

static Ref<FontFile> load_font(const char *p_name) {
	Ref<FontFile> f;
	f.instantiate();
	REQUIRE_MESSAGE(f->load_dynamic_font(String("thirdparty/fonts/") + p_name) == OK, "cannot load the test font");
	return f;
}

static bool face_is_open(const Ref<FontFile> &p_font) {
	for (int i = 0; i < p_font->get_cache_count(); i++) {
		if (!p_font->get_size_cache_list(i).is_empty()) {
			return true;
		}
	}
	return false;
}

TEST_CASE("[HtmlUI][FirstUpdate] a font gets its RID without a face being opened") {
	Ref<FontFile> font = load_font("Inter_Regular.woff2");
	const RID rid = font->_get_rid();
	REQUIRE(rid.is_valid());
	CHECK_FALSE(face_is_open(font));
	// A real question opens it, and the answers are what the face says.
	CHECK(TS->font_get_ascent(rid, 100) > 0.0);
	CHECK(face_is_open(font));
	// Overrides are a different matter: they change what the face does, so they are applied (and the face opened) when there are any.
	Ref<FontFile> other = load_font("Inter_Regular.woff2");
	REQUIRE(other->_get_rid().is_valid());
	CHECK_FALSE(face_is_open(other));
	Dictionary overrides;
	overrides["kern"] = 0;
	other->set_opentype_feature_overrides(overrides);
	CHECK(other->get_opentype_feature_overrides().size() == 1);
	CHECK(face_is_open(other));
}

TEST_CASE("[HtmlUI][FirstUpdate] a paragraph's font key does not open the faces of a chain nothing has drawn with") {
	Ref<FontFile> a = load_font("Inter_Regular.woff2");
	Ref<FontFile> b = load_font("Inter_Bold.woff2");
	REQUIRE(a->_get_rid().is_valid());
	REQUIRE(b->_get_rid().is_valid());
	TypedArray<Font> fallbacks;
	fallbacks.push_back(b);
	a->set_fallbacks(fallbacks);
	CHECK(paragraph_font_key(a) != 0);
	CHECK_FALSE(face_is_open(a));
	CHECK_FALSE(face_is_open(b));
	// Two fonts with different data still get different keys.
	CHECK(paragraph_font_key(a) != paragraph_font_key(b));
}

TEST_CASE("[HtmlUI][FirstUpdate] the MSDF twin of a font nothing has drawn with opens no face, and is the same font") {
	FontResolver::clear_font_faces(true);
	Ref<FontFile> regular = load_font("Inter_Regular.woff2");
	regular->set_hinting(TextServer::HINTING_NONE);
	regular->set_subpixel_positioning(TextServer::SUBPIXEL_POSITIONING_ONE_HALF);
	regular->set_allow_system_fallback(false);
	Ref<FontFile> twin = FontResolver::get_msdf_twin(regular);
	REQUIRE(twin.is_valid());
	REQUIRE(twin != regular);
	CHECK_FALSE(face_is_open(regular));
	CHECK_FALSE(face_is_open(twin));
	CHECK(twin->get_data() == regular->get_data());
	CHECK(twin->get_hinting() == TextServer::HINTING_NONE);
	CHECK(twin->get_subpixel_positioning() == TextServer::SUBPIXEL_POSITIONING_ONE_HALF);
	CHECK_FALSE(twin->is_allow_system_fallback());
	CHECK(twin->is_multichannel_signed_distance_field());
	// What the face says is what the source's face says.
	CHECK(twin->get_font_name() == regular->get_font_name());
	CHECK(twin->get_font_weight() == regular->get_font_weight());
	FontResolver::clear_font_faces(true);

	// A font that has been drawn with is copied as before, name and style included.
	Ref<FontFile> used = load_font("Inter_Bold.woff2");
	used->set_font_name("Renamed");
	REQUIRE(face_is_open(used));
	Ref<FontFile> used_twin = FontResolver::get_msdf_twin(used);
	REQUIRE(used_twin.is_valid());
	CHECK(used_twin->get_data() == used->get_data());
	CHECK(used_twin->get_font_weight() == used->get_font_weight());
	CHECK(face_is_open(used_twin)); // (the whole of Resource::duplicate(): the properties a face answers were set on it)
	FontResolver::clear_font_faces(true);
}

TEST_CASE("[HtmlUI][FirstUpdate] a font's glyph measurements wait until a style asks for them") {
	FontResolver::clear_font_faces(true);
	Ref<FontFile> regular = load_font("Inter_Regular.woff2");
	FontResolver::register_font_face("FirstUpdate", 400, FONT_STYLE_NORMAL, regular);
	ComputedStyle s;
	s.font_family.push_back("FirstUpdate");
	s.font_size = 16.0f;
	const FontMetricsPx fm = measure_font_metrics(s);
	CHECK(fm.ascent > 0.0f);
	CHECK(fm.descent > 0.0f);
	REQUIRE(fm.font.is_valid());
	const TypedArray<RID> rids = fm.font->get_rids();
	REQUIRE(rids.size() >= 1);
	const RID primary = rids[0];
	// The line's own measurements asked no glyph of the face: none is cached at the measuring size.
	CHECK(TS->font_get_glyph_list(primary, Vector2i(1000, 0)).is_empty());
	const float zero = measure_zero_advance(s);
	CHECK(zero > 0.0f);
	// The "0" is measured at the em of the font over a power of two (a glyph of a few KiB, not one of 2 to 4 MiB at 1000 px: task 708).
	CHECK(TS->font_get_glyph_list(primary, Vector2i(1000, 0)).is_empty());
	bool asked = false;
	const TypedArray<Vector2i> sizes = TS->font_get_size_cache_list(primary);
	for (int i = 0; i < sizes.size(); i++) {
		asked = asked || !TS->font_get_glyph_list(primary, sizes[i]).is_empty();
	}
	CHECK(asked);
	// The numbers are the ones a Chrome parity page measured (test_html_ui_parity.h), and linear in the size.
	const float x_height = measure_x_height(s);
	const float cap_height = measure_cap_height(s);
	CHECK(x_height > 0.0f);
	CHECK(cap_height > x_height);
	ComputedStyle big = s;
	big.font_size = 32.0f;
	CHECK(measure_x_height(big) == doctest::Approx(x_height * 2.0f).epsilon(0.001));
	CHECK(measure_cap_height(big) == doctest::Approx(cap_height * 2.0f).epsilon(0.001));
	// The style engine's lengths ask for them by unit.
	FontMetrics only_lines = css_get_font_metrics(s, 0);
	CHECK(only_lines.ascent == fm.ascent);
	CHECK(only_lines.x_height == 0.0f);
	FontMetrics all = css_get_font_metrics(s);
	CHECK(all.x_height == x_height);
	CHECK(all.cap_height == cap_height);
	CHECK(all.zero_advance == zero);
	FontResolver::clear_font_faces(true);
}

static Ref<FontFile> shaped_font_of_first_text(HtmlView *p_view, const String &p_id) {
	const NodeId text = p_view->get_dom().get(p_view->get_element_by_id(p_id)->get_node()).first_child;
	const LayoutTree &t = p_view->get_layout_tree();
	REQUIRE(t.node_to_box.has(text));
	const Box &box = t.boxes[t.node_to_box[text]];
	REQUIRE(box.text_fragments.size() >= 1);
	const Glyph *g = TS->shaped_text_get_glyphs(box.text_fragments[0].shaped);
	REQUIRE(TS->shaped_text_get_glyph_count(box.text_fragments[0].shaped) >= 1);
	Ref<FontFile> out;
	out.instantiate();
	// (its name, which is all a caller of this needs)
	out->set_font_name(TS->font_get_name(g[0].font_rid));
	return out;
}

TEST_CASE("[HtmlUI][FirstUpdate] where the first layout waits for the faces, a page's first frame is in its own font, once") {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(DIR));
	{
		Ref<FileAccess> in = FileAccess::open("thirdparty/fonts/Inter_Regular.woff2", FileAccess::READ);
		REQUIRE(in.is_valid());
		const Vector<uint8_t> bytes = in->get_buffer(in->get_length());
		Ref<FileAccess> out = FileAccess::open(DIR.path_join("first.woff2"), FileAccess::WRITE);
		REQUIRE(out.is_valid());
		out->store_buffer(bytes.ptr(), bytes.size());
	}
	const String inter_name = load_font("Inter_Regular.woff2")->get_font_name();
	REQUIRE_FALSE(inter_name.is_empty());
	FontResolver::clear_font_faces(true);

	// (a build with worker threads goes on with the first frame, which test_html_ui_media298.h holds; a web export without them waits)
	FontDisplay::set_first_layout_waits(true);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 200));
	view->set_manual_clock(true);
	view->set_font_load_delay(0.0f);
	PackedStringArray roots;
	roots.push_back("user://");
	view->set_allowed_roots(roots);
	view->load_html_string("<style>@font-face { font-family: First; src: url('" + DIR.path_join("first.woff2") + "') } body { font-family: First, serif; margin: 0 }</style><body><p id='t'>Hello first frame</p></body>", DIR.path_join("first.html"));
	view->process_frame_for_test(0.0); // the page's first frame, not update_now()
	// Already in its own font, not the fallback's...
	CHECK(shaped_font_of_first_text(view, "t")->get_font_name() == inter_name);
	// ...and a few more frames lay nothing out again for the face's arrival.
	const uint32_t layouts = view->get_layout_tree().full_layouts + view->get_layout_tree().incremental_layouts;
	CHECK(layouts == 1);
	for (int i = 0; i < 5; i++) {
		view->process_frame_for_test(1.0 / 60.0);
	}
	CHECK(view->get_layout_tree().full_layouts + view->get_layout_tree().incremental_layouts == layouts);
	memdelete(view);
	FontDisplay::set_first_layout_waits(false);
	FontResolver::clear_font_faces(true);
}

} // namespace TestHtmlUIFirstUpdate
