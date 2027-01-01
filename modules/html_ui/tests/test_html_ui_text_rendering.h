/**************************************************************************/
/*  test_html_ui_text_rendering.h                                         */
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

#include "scene/resources/font.h"
#include "servers/text/text_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/paint/text_rendering.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/html_view.h"

// MSDF text (paint/text_rendering.h): the mode decision, the `-godot-text-rendering` property, which elements the style engine
// reports as animating font-size, what the display list marks for each mode, the font twins layout never sees, and that layout
// is the same in every mode.

namespace TestHtmlUITextRendering {

using namespace HtmlUI;

static bool text_server_has_msdf() {
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	return ts && ts->has_feature(TextServer::FEATURE_FONT_MSDF);
}

static HtmlView *make_view(const String &p_html, HtmlView::TextRendering p_mode = HtmlView::TEXT_RENDERING_AUTO) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_text_rendering(p_mode);
	view->set_size(Size2(600, 400));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

// The text_msdf of every PAINT_TEXT op, in paint order.
static Vector<bool> text_msdf_flags(HtmlView *p_view) {
	Vector<bool> flags;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		if (op.type == PAINT_TEXT) {
			flags.push_back(op.text_msdf);
		}
	}
	return flags;
}

static Ref<Font> load_font(const char *p_name) {
	Ref<FontFile> f;
	f.instantiate();
	REQUIRE_MESSAGE(f->load_dynamic_font(String("thirdparty/fonts/") + p_name) == OK, "cannot load the test font");
	return f;
}

TEST_CASE("[HtmlUI][TextRendering] the mode decision") {
	TextRenderingSettings s;
	s.msdf_min_size = 64.0f;
	TextRenderingFacts f;
	f.font_size = 16.0f;

	// AUTO: small, unscaled text is bitmap.
	CHECK_FALSE(text_uses_msdf(s, f));
	// A translation alone does not change that.
	f.layer_transform = Transform2D().translated(Vector2(30, 40));
	CHECK_FALSE(text_uses_msdf(s, f));
	// A scale, a rotation, a skew: MSDF, even though the text is small.
	f.layer_transform = Transform2D().scaled(Vector2(1.05f, 1.05f));
	CHECK(text_uses_msdf(s, f));
	f.layer_transform = Transform2D(Math::deg_to_rad(2.0f), Vector2());
	CHECK(text_uses_msdf(s, f));
	f.layer_transform = Transform2D(1.0f, 0.0f, 0.2f, 1.0f, 0.0f, 0.0f);
	CHECK(text_uses_msdf(s, f));
	f.layer_transform = Transform2D();
	// An animated font-size.
	f.font_size_animating = true;
	CHECK(text_uses_msdf(s, f));
	f.font_size_animating = false;
	// Large text: on its own, and through the scale above it.
	f.font_size = 64.0f;
	CHECK(text_uses_msdf(s, f));
	f.font_size = 63.0f;
	CHECK_FALSE(text_uses_msdf(s, f));
	s.msdf_min_size = 32.0f;
	CHECK(text_uses_msdf(s, f));
	s.msdf_min_size = 64.0f;

	// BITMAP and MSDF are final, whatever the facts say.
	f.layer_transform = Transform2D().scaled(Vector2(4, 4));
	f.font_size_animating = true;
	s.mode = TEXT_RENDERING_BITMAP;
	CHECK_FALSE(text_uses_msdf(s, f));
	f.layer_transform = Transform2D();
	f.font_size_animating = false;
	f.font_size = 12.0f;
	s.mode = TEXT_RENDERING_MSDF;
	CHECK(text_uses_msdf(s, f));

	// The element's own keyword beats the view's mode; `auto` on the element defers.
	f.element_mode = TEXT_RENDERING_BITMAP;
	CHECK_FALSE(text_uses_msdf(s, f));
	s.mode = TEXT_RENDERING_BITMAP;
	f.element_mode = TEXT_RENDERING_MSDF;
	CHECK(text_uses_msdf(s, f));
	f.element_mode = TEXT_RENDERING_AUTO;
	CHECK_FALSE(text_uses_msdf(s, f));
	s.mode = TEXT_RENDERING_AUTO;
	f.element_mode = TEXT_RENDERING_MSDF;
	CHECK(text_uses_msdf(s, f));
}

struct Page {
	Dom dom;
	StyleEngine engine;
	StyleResult result;
	CssStyleSheetData sheet;

	Page(const String &p_html, const String &p_css) {
		html_parse_document(p_html, dom);
		css_parse_stylesheet(p_css, sheet);
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry e;
		e.sheet = &sheet;
		sheets.push_back(e);
		engine.set_sheets(sheets);
		engine.update(dom, result, true);
	}
	NodeId id(const String &p_id) { return dom.get_element_by_id(StringName(p_id)); }
	uint8_t mode(const String &p_id) {
		const ComputedStyle *s = result.get(dom, id(p_id));
		REQUIRE(s != nullptr);
		return s->text_rendering;
	}
	String computed(const String &p_id) { return engine.get_computed_value_text(dom, result, id(p_id), StringName("-godot-text-rendering")); }
	void set_class(const String &p_id, const String &p_class) {
		dom.set_attribute(id(p_id), StringName("class"), p_class);
		engine.update(dom, result);
	}
};

TEST_CASE("[HtmlUI][TextRendering] -godot-text-rendering parses, inherits and serialises") {
	Page p("<div id=a><span id=b>x</span></div><div id=c>y</div>", "#a { -godot-text-rendering: msdf } #b.off { -godot-text-rendering: bitmap } #c { -godot-text-rendering: sideways }");
	CHECK(p.mode("a") == TEXT_RENDERING_MSDF);
	CHECK(p.mode("b") == TEXT_RENDERING_MSDF); // inherited
	CHECK(p.computed("a") == "msdf");
	CHECK(p.computed("b") == "msdf");
	// An unknown keyword drops the declaration, leaving the initial value.
	CHECK(p.mode("c") == TEXT_RENDERING_AUTO);
	CHECK(p.computed("c") == "auto");
	p.set_class("b", "off");
	CHECK(p.mode("b") == TEXT_RENDERING_BITMAP);
	CHECK(p.computed("b") == "bitmap");
	CHECK(css_is_supported_property(StringName("-godot-text-rendering")));
}

TEST_CASE("[HtmlUI][TextRendering] the style engine reports the elements whose font-size is animating") {
	Page p("<div id=a>text</div><div id=b>text</div>", "#a { font-size: 16px; transition: font-size 1s linear } #a.big { font-size: 48px } #b { color: #000; transition: color 1s linear } #b.on { color: #fff }");
	HashSet<NodeId> animating;
	p.engine.animate(p.dom, p.result, 0.0);
	p.engine.get_font_size_animating(animating);
	CHECK(animating.is_empty());
	p.set_class("a", "big");
	p.set_class("b", "on");
	p.engine.animate(p.dom, p.result, 0.5);
	p.engine.get_font_size_animating(animating);
	CHECK(animating.size() == 1);
	CHECK(animating.has(p.id("a"))); // the colour transition on b does not count
	p.engine.animate(p.dom, p.result, 2.0);
	p.engine.animate(p.dom, p.result, 3.0);
	p.engine.get_font_size_animating(animating);
	CHECK(animating.is_empty());

	// A keyframe animation of font-size counts while it runs, and not once it has ended.
	Page q("<div id=a>text</div>", "@keyframes grow { from { font-size: 10px } to { font-size: 40px } } #a { animation: grow 1s linear 1 }");
	q.engine.animate(q.dom, q.result, 0.0);
	q.engine.animate(q.dom, q.result, 0.4);
	q.engine.get_font_size_animating(animating);
	CHECK(animating.has(q.id("a")));
	q.engine.animate(q.dom, q.result, 1.5);
	q.engine.animate(q.dom, q.result, 2.0);
	q.engine.get_font_size_animating(animating);
	CHECK(animating.is_empty());
}

// Whether the text op that draws p_text (the start of a box's text) is marked for MSDF.
static bool msdf_of(HtmlView *p_view, const String &p_text) {
	for (const PaintOp &op : p_view->get_display_list().ops) {
		if (op.type == PAINT_TEXT && p_view->get_layout_tree().boxes[op.box].text.begins_with(p_text)) {
			return op.text_msdf;
		}
	}
	ERR_PRINT("no text op for " + p_text);
	return false;
}

TEST_CASE("[HtmlUI][TextRendering] the display list marks the text for each mode") {
	const String page = "<p>small text</p>"
						"<p style='font-size:80px'>big</p>"
						"<div style='transform:scale(2)'><p>scaled</p></div>"
						"<div style='transform:translate(10px,10px)'><p>moved</p></div>"
						"<div style='opacity:0.5'><p>faded</p></div>"
						"<p style='-godot-text-rendering:msdf'>forced</p>";
	const char *names[] = { "small", "big", "scaled", "moved", "faded", "forced" };
	const bool auto_expected[] = { false, true, true, false, false, true };
	const bool bitmap_expected[] = { false, false, false, false, false, true };
	{
		HtmlView *view = make_view(page, HtmlView::TEXT_RENDERING_AUTO);
		CHECK(text_msdf_flags(view).size() == 6);
		for (int i = 0; i < 6; i++) {
			CHECK_MESSAGE(msdf_of(view, names[i]) == auto_expected[i], "auto: ", names[i]);
		}
		memdelete(view);
	}
	{
		HtmlView *view = make_view(page, HtmlView::TEXT_RENDERING_BITMAP);
		for (int i = 0; i < 6; i++) {
			CHECK_MESSAGE(msdf_of(view, names[i]) == bitmap_expected[i], "bitmap (only the element's own keyword wins): ", names[i]);
		}
		memdelete(view);
	}
	{
		HtmlView *view = make_view(page, HtmlView::TEXT_RENDERING_MSDF);
		for (int i = 0; i < 6; i++) {
			CHECK_MESSAGE(msdf_of(view, names[i]), "msdf: ", names[i]);
		}
		// Switching the property repaints without a layout.
		view->set_text_rendering(HtmlView::TEXT_RENDERING_BITMAP);
		view->update_now();
		CHECK_FALSE(msdf_of(view, "small"));
		memdelete(view);
	}
	{
		// The threshold is the view's.
		HtmlView *view = make_view("<p style='font-size:30px'>text</p>");
		CHECK_FALSE(msdf_of(view, "text"));
		view->set_msdf_min_size(24.0f);
		view->update_now();
		CHECK(msdf_of(view, "text"));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][TextRendering] text under an animated font-size is marked, and unmarked when it ends") {
	HtmlView *view = make_view("<div id=a style='font-size:16px'>animated <span>child</span></div><div>other</div>");
	REQUIRE(view->get_layout_tree().boxes.size() > 2);
	NodeId a = INVALID_NODE;
	for (const Box &b : view->get_layout_tree().boxes) {
		if (b.type == BOX_TEXT && b.text.begins_with("animated")) {
			a = b.node;
		}
	}
	REQUIRE(a != INVALID_NODE);
	const NodeId element = view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[a]].parent != INVALID_BOX ? view->get_layout_tree().boxes[view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[a]].parent].node : INVALID_NODE;
	REQUIRE(element != INVALID_NODE);
	HashSet<NodeId> animating;
	animating.insert(element);
	DisplayListContext ctx;
	ctx.text_rendering.mode = TEXT_RENDERING_AUTO;
	ctx.font_size_animating = &animating;
	DisplayList list;
	build_display_list(view->get_layout_tree(), ctx, list);
	Vector<bool> flags;
	for (const PaintOp &op : list.ops) {
		if (op.type == PAINT_TEXT) {
			flags.push_back(op.text_msdf);
		}
	}
	REQUIRE(flags.size() == 3); // "animated ", "child", "other"
	CHECK(flags[0]);
	CHECK(flags[1]); // a descendant of the animated element animates with it
	CHECK_FALSE(flags[2]);
	animating.clear();
	build_display_list(view->get_layout_tree(), ctx, list);
	flags.clear();
	for (const PaintOp &op : list.ops) {
		if (op.type == PAINT_TEXT) {
			flags.push_back(op.text_msdf);
		}
	}
	for (int i = 0; i < flags.size(); i++) {
		CHECK_FALSE(flags[i]);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][TextRendering] the painter records the mode, so a change repaints the text") {
	if (!text_server_has_msdf()) {
		return;
	}
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->get_painter().set_record_digest(true);
	view->set_text_rendering(HtmlView::TEXT_RENDERING_BITMAP);
	view->set_size(Size2(300, 100));
	view->load_html_string("<p>some text to draw</p>");
	view->update_now();
	const uint64_t bitmap = view->get_painter().get_recorded_digest();
	view->set_text_rendering(HtmlView::TEXT_RENDERING_MSDF);
	view->update_now();
	const uint64_t msdf = view->get_painter().get_recorded_digest();
	view->set_text_rendering(HtmlView::TEXT_RENDERING_BITMAP);
	view->update_now();
	CHECK(bitmap != 0);
	CHECK(bitmap != msdf);
	CHECK(view->get_painter().get_recorded_digest() == bitmap);
	memdelete(view);
}

TEST_CASE("[HtmlUI][TextRendering] every face has one MSDF twin, made once") {
	if (!text_server_has_msdf()) {
		return;
	}
	FontResolver::clear_font_faces(true);
	Ref<Font> regular = load_font("Inter_Regular.woff2");
	Ref<Font> bold = load_font("Inter_Bold.woff2");
	FontResolver::register_font_face("Twins", 400, FONT_STYLE_NORMAL, regular);
	FontResolver::register_font_face("Twins", 700, FONT_STYLE_NORMAL, bold);
	CHECK(FontResolver::get_msdf_twin_count() == 0);

	ComputedStyle s;
	s.font_family.push_back("Twins");
	s.font_weight = 400;
	Ref<Font> bitmap_chain = FontResolver::resolve(s);
	CHECK(FontResolver::get_msdf_twin_count() == 0); // layout alone never makes twins
	Ref<Font> msdf_chain = FontResolver::resolve_msdf(s);
	REQUIRE(msdf_chain.is_valid());
	CHECK(msdf_chain != bitmap_chain);
	const int after_first = FontResolver::get_msdf_twin_count();
	CHECK(after_first >= 1);
	// The same style, and another style of the same face (a second family list ending the same way), make no new twin.
	CHECK(FontResolver::resolve_msdf(s) == msdf_chain);
	ComputedStyle s2 = s;
	s2.font_family.clear();
	s2.font_family.push_back("Twins");
	s2.font_family.push_back("no-such-family");
	FontResolver::resolve_msdf(s2);
	CHECK(FontResolver::get_msdf_twin_count() == after_first);
	// The bold face gets its own.
	s.font_weight = 700;
	FontResolver::resolve_msdf(s);
	CHECK(FontResolver::get_msdf_twin_count() == after_first + 1);

	// The twin is a different font with MSDF on; the face layout measures with is untouched.
	Ref<FontFile> twin = FontResolver::get_msdf_twin(regular);
	REQUIRE(twin.is_valid());
	CHECK(twin != regular);
	CHECK(twin->is_multichannel_signed_distance_field());
	CHECK(twin->get_msdf_size() == FontResolver::MSDF_SOURCE_SIZE);
	CHECK(twin->get_msdf_pixel_range() == FontResolver::MSDF_PIXEL_RANGE);
	CHECK(twin->get_data() == Ref<FontFile>(regular)->get_data());
	CHECK_FALSE(Ref<FontFile>(regular)->is_multichannel_signed_distance_field());
	CHECK(FontResolver::get_msdf_twin(regular) == twin);

	// Every RID of the bitmap chain has a twin RID in the MSDF chain, and the TextServer agrees which is which.
	s.font_weight = 400;
	bitmap_chain = FontResolver::resolve(s);
	msdf_chain = FontResolver::resolve_msdf(s);
	TypedArray<RID> from = bitmap_chain->get_rids();
	TypedArray<RID> to = msdf_chain->get_rids();
	REQUIRE(from.size() == to.size());
	REQUIRE(from.size() >= 1);
	for (int i = 0; i < from.size(); i++) {
		const RID twin_rid = FontResolver::msdf_twin_rid(from[i]);
		CHECK(twin_rid == (RID)to[i]);
		CHECK(TS->font_is_multichannel_signed_distance_field(twin_rid));
		CHECK_FALSE(TS->font_is_multichannel_signed_distance_field(from[i]));
	}
	CHECK_FALSE(FontResolver::msdf_twin_rid(RID()).is_valid());

	FontResolver::clear_font_faces(true);
	CHECK(FontResolver::get_msdf_twin_count() == 0);
	CHECK_FALSE(FontResolver::msdf_twin_rid(from[0]).is_valid());
}

TEST_CASE("[HtmlUI][TextRendering] registering fonts again keeps the twins of the faces that are alive, and drops those of faces that are gone") {
	if (!text_server_has_msdf()) {
		return;
	}
	FontResolver::clear_font_faces(true);
	Ref<Font> regular = load_font("Inter_Regular.woff2");
	FontResolver::register_font_face("Kept", 400, FONT_STYLE_NORMAL, regular);
	ComputedStyle s;
	s.font_family.push_back("Kept");
	REQUIRE(FontResolver::resolve_msdf(s).is_valid());
	Ref<FontFile> twin = FontResolver::get_msdf_twin(regular);
	REQUIRE(twin.is_valid());
	const RID twin_rid = twin->get_rids()[0];
	const int count = FontResolver::get_msdf_twin_count();
	CHECK(count >= 1);

	// Every view that registers its @font-face rules clears the faces first. Canvas items another view drew from this twin name its
	// glyph pages by RID and are not redrawn, so the twin (which owns the pages) must be the very same one afterwards, not a new copy
	// that leaves the old one to be freed with the textures under those items.
	twin.unref();
	FontResolver::clear_font_faces();
	CHECK(FontResolver::get_msdf_twin_count() == count);
	CHECK(TS->font_is_multichannel_signed_distance_field(twin_rid));
	Ref<FontFile> again = FontResolver::get_msdf_twin(regular);
	CHECK(again->get_rids()[0] == twin_rid);
	again.unref();

	// A face nobody has any more takes its twin with it.
	regular.unref();
	FontResolver::clear_font_faces();
	CHECK(FontResolver::get_msdf_twin_count() < count);
	FontResolver::clear_font_faces(true);
}

TEST_CASE("[HtmlUI][TextRendering] the MSDF twin has the same glyphs and advances as the bitmap font") {
	if (!text_server_has_msdf()) {
		return;
	}
	FontResolver::clear_font_faces();
	FontResolver::register_font_face("Adv", 400, FONT_STYLE_NORMAL, load_font("Inter_Regular.woff2"));
	ComputedStyle s;
	s.font_family.push_back("Adv");
	Ref<Font> bitmap = FontResolver::resolve(s);
	Ref<Font> msdf = FontResolver::resolve_msdf(s);
	REQUIRE(bitmap.is_valid());
	REQUIRE(msdf.is_valid());
	const String text = "The quick brown fox jumps over the lazy dog. 0123456789 Wave Type AV To";
	double worst = 0.0;
	for (int size : { 10, 12, 14, 16, 18, 24, 32, 48, 64, 96 }) {
		RID a = TS->create_shaped_text();
		RID b = TS->create_shaped_text();
		TS->shaped_text_add_string(a, text, bitmap->get_rids(), size);
		TS->shaped_text_add_string(b, text, msdf->get_rids(), size);
		REQUIRE(TS->shaped_text_get_glyph_count(a) == TS->shaped_text_get_glyph_count(b));
		const Glyph *ga = TS->shaped_text_get_glyphs(a);
		const Glyph *gb = TS->shaped_text_get_glyphs(b);
		for (int i = 0; i < TS->shaped_text_get_glyph_count(a); i++) {
			CHECK(ga[i].index == gb[i].index);
		}
		const double wa = TS->shaped_text_get_size(a).x;
		const double wb = TS->shaped_text_get_size(b).x;
		worst = MAX(worst, Math::abs(wa - wb));
		MESSAGE("size ", size, ": bitmap width ", wa, ", msdf width ", wb);
		TS->free_rid(a);
		TS->free_rid(b);
	}
	MESSAGE("largest difference in the width of a 71 character line: ", worst, " px");
	CHECK(worst < 2.0);
	FontResolver::clear_font_faces();
}

TEST_CASE("[HtmlUI][TextRendering] layout is the same in every mode") {
	const String page = "<style>body{margin:0;font-family:sans-serif}h1{font-size:72px}p{width:200px;font-size:15.5px;letter-spacing:0.5px}</style>"
						"<h1>Heading</h1><p>The quick brown fox jumps over the lazy dog and keeps running until the line wraps a few times.</p>"
						"<div style='transform:scale(3)'>scaled</div><p style='-godot-text-rendering:msdf;text-decoration:underline'>msdf <b>bold</b> text</p>";
	HtmlView *bitmap = make_view(page, HtmlView::TEXT_RENDERING_BITMAP);
	const Dictionary expected = bitmap->dump_layout();
	REQUIRE(expected.size() > 0);
	for (HtmlView::TextRendering mode : { HtmlView::TEXT_RENDERING_AUTO, HtmlView::TEXT_RENDERING_MSDF }) {
		HtmlView *view = make_view(page, mode);
		CHECK_MESSAGE(view->dump_layout().recursive_equal(expected, 0), "mode ", (int)mode);
		memdelete(view);
	}
	memdelete(bitmap);
}

// Vertical text did not register the MSDF fonts its glyphs look up, so it drew with a twin only when another text had made it (task 677).
TEST_CASE("[HtmlUI][TextRendering] vertical text that effects turn or scale is drawn with its font's MSDF twin, whatever was drawn before") {
	if (!text_server_has_msdf()) {
		return;
	}
	TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
	// No twin made yet: nothing else has drawn text in this font.
	FontResolver::clear_font_faces(true);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(200, 200));
	view->set_manual_clock(true);
	view->load_html_string("<style>body{margin:0;font:22px sans-serif} #a{writing-mode:vertical-rl;-godot-text-effect:transform(scale(1.7))}</style><div id='a'>Scaled</div>");
	view->update_now();
	view->process_frame_for_test(0.05);
	RID font;
	const DisplayList &list = view->get_display_list();
	const LayoutTree &tree = view->get_layout_tree();
	for (const PaintOp &op : list.ops) {
		if (op.type == PAINT_TEXT) {
			REQUIRE(op.text_msdf);
			const TextFragment &frag = tree.boxes[op.box].text_fragments[op.text_fragment];
			REQUIRE(ts->shaped_text_get_glyph_count(frag.shaped) > 0);
			font = ts->shaped_text_get_glyphs(frag.shaped)[0].font_rid;
			break;
		}
	}
	REQUIRE(font.is_valid());
	CHECK(FontResolver::msdf_twin_rid(font).is_valid());
	memdelete(view);
}

TEST_CASE("[HtmlUI][TextRendering] the first replay has the glyphs of all its MSDF text made together") {
	TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
	if (!text_server_has_msdf() || !ts->has_method("msdf_make_glyphs")) {
		return;
	}
	FontResolver::clear_font_faces(true); // no glyph made yet
	FontResolver::register_font_face("Batch", 400, FONT_STYLE_NORMAL, load_font("Inter_Regular.woff2"));
	HtmlView *view = make_view("<style>body{font:20px Batch}</style><p>abc</p><p>cde</p><p id='v' style='writing-mode:vertical-rl'>fg</p><p id='t'>a</p>", HtmlView::TEXT_RENDERING_MSDF);
	CHECK(view->get_painter().get_stats().msdf_batched == 7); // a to g, once each
	CHECK(view->get_painter().get_stats().msdf_batches == 1); // of every text, not one for each
	// A text with a glyph that is new: that one alone. With none: nothing is asked for.
	view->get_element_by_id("t")->set_text_content("ah");
	view->update_now();
	CHECK(view->get_painter().get_stats().texts > 0);
	CHECK(view->get_painter().get_stats().msdf_batched == 1);
	view->get_element_by_id("t")->set_text_content("ha");
	view->update_now();
	CHECK(view->get_painter().get_stats().texts > 0);
	CHECK(view->get_painter().get_stats().msdf_batched == 0);
	CHECK(view->get_painter().get_stats().msdf_batches == 0);
	memdelete(view);
	FontResolver::clear_font_faces(true);
}

} // namespace TestHtmlUITextRendering
