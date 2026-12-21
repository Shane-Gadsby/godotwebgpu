/**************************************************************************/
/*  test_html_ui_paragraph_cache.h                                        */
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
#include "core/math/random_number_generator.h"
#include "core/os/os.h"
#include "scene/resources/font.h"
#include "scene/theme/theme_db.h"
#include "servers/text/text_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_internal.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/layout/paragraph_cache.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The paragraph cache (layout/paragraph_cache.h): views of one page share shaped paragraphs even though each loaded its own copy of the
// font, a font that is not what it was is never trusted, and the fonts of a paragraph outlive the view that made them.

namespace TestHtmlUIParagraphCache {

using namespace HtmlUI;

static const String DIR = "user://html_ui_paragraph_cache";

static String copy_font(const char *p_name, const char *p_as) {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(DIR));
	const String from = String("thirdparty/fonts/") + p_name;
	const String to = DIR.path_join(p_as);
	Ref<FileAccess> in = FileAccess::open(from, FileAccess::READ);
	REQUIRE_MESSAGE(in.is_valid(), "cannot read the test font");
	const Vector<uint8_t> bytes = in->get_buffer(in->get_length());
	Ref<FileAccess> out = FileAccess::open(to, FileAccess::WRITE);
	REQUIRE(out.is_valid());
	out->store_buffer(bytes.ptr(), bytes.size());
	return to;
}

static String page(const String &p_font_url, int p_paragraphs) {
	String body;
	for (int i = 0; i < p_paragraphs; i++) {
		body += vformat("<p>Paragraph %d: the quick brown fox jumps over the lazy dog, again and again, until the line has to wrap somewhere in this narrow view.</p>", i);
	}
	return "<style>@font-face { font-family: Shared; src: url('" + p_font_url + "') } body { font-family: Shared, serif; margin: 0 } p { margin: 4px }</style><body>" + body + "</body>";
}

static HtmlView *make_view(const String &p_html, const String &p_doc) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 600));
	view->set_content_minimum_size(false);
	view->set_manual_clock(true);
	view->set_font_load_delay(0.0f);
	PackedStringArray roots;
	roots.push_back("user://");
	view->set_allowed_roots(roots);
	view->load_html_string(p_html, p_doc);
	view->update_now();
	view->process_frame_for_test(0.0);
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][ParagraphCache] two views of one page share paragraphs, each with its own copy of the font") {
	const String font = copy_font("Inter_Regular.woff2", "shared.woff2");
	const String doc = DIR.path_join("page.html");
	const String html = page(font, 40);
	FontResolver::clear_font_faces();
	paragraph_cache_clear();
	paragraph_cache_reset_stats();

	HtmlView *a = make_view(html, doc);
	const ParagraphCacheStats first = paragraph_cache_stats();
	CHECK(first.misses > 0); // the first view shapes everything itself
	paragraph_cache_reset_stats();

	HtmlView *b = make_view(html, doc);
	const ParagraphCacheStats second = paragraph_cache_stats();
	// The second view loaded its own FontFile from the same file: another instance, the same font. While the first still holds its
	// paragraphs, the second takes them too.
	CHECK(second.hits > 0);
	CHECK(second.shared_hits == second.hits);
	CHECK(second.misses == 0);
	memdelete(b);
	memdelete(a);
	paragraph_cache_clear();
	FontResolver::clear_font_faces();
}

// The gain, measured: the second of two views of one page (a long page, the median of five loads), with the cache and without it.
// Printed, not asserted: a timing is not a test.
TEST_CASE("[HtmlUI][ParagraphCache][.measure] what two views of one page cost with and without the cache") {
	const String font = copy_font("Inter_Regular.woff2", "measure.woff2");
	const String doc = DIR.path_join("measure.html");
	const String html = page(font, 300);
	auto median_second_view = [&](bool p_enabled) {
		Vector<uint64_t> times;
		for (int run = 0; run < 5; run++) {
			FontResolver::clear_font_faces();
			paragraph_cache_clear();
			paragraph_cache_set_enabled(p_enabled);
			HtmlView *a = make_view(html, doc);
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			HtmlView *b = make_view(html, doc);
			times.push_back(OS::get_singleton()->get_ticks_usec() - t0);
			memdelete(b);
			memdelete(a);
		}
		paragraph_cache_set_enabled(true);
		times.sort();
		return times[2];
	};
	const uint64_t without = median_second_view(false);
	const uint64_t with = median_second_view(true);
	print_line(vformat("HtmlUI paragraph cache: second view of a 300 paragraph page, median of 5: %d us without the cache, %d us with it (the first view alive in both)", (int64_t)without, (int64_t)with));
	FontResolver::clear_font_faces();
	paragraph_cache_clear();
}

TEST_CASE("[HtmlUI][ParagraphCache] a different font under the same family name is not shared") {
	const String regular = copy_font("Inter_Regular.woff2", "same_name_a.woff2");
	const String mono = copy_font("JetBrainsMono_Regular.woff2", "same_name_b.woff2");
	const String doc = DIR.path_join("page2.html");
	FontResolver::clear_font_faces();
	paragraph_cache_clear();
	paragraph_cache_reset_stats();
	const String html_a = page(regular, 6);
	const String html_b = page(mono, 6);
	HtmlView *a = make_view(html_a, doc);
	paragraph_cache_reset_stats();
	HtmlView *b = make_view(html_b, doc);
	const ParagraphCacheStats s = paragraph_cache_stats();
	CHECK(s.shared_hits == 0);
	CHECK(s.misses > 0);
	memdelete(b);
	memdelete(a);
	paragraph_cache_clear();
	FontResolver::clear_font_faces();
}

static Ref<FontFile> load_inter() {
	Ref<FontFile> f;
	f.instantiate();
	REQUIRE(f->load_dynamic_font("thirdparty/fonts/Inter_Regular.woff2") == OK);
	return f;
}

static RID shaped_with(const Ref<Font> &p_font) {
	TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
	RID para = ts->create_shaped_text();
	ts->shaped_text_add_string(para, "Cache me if you can", p_font->get_rids(), 16);
	ts->shaped_text_get_glyph_count(para);
	return para;
}

TEST_CASE("[HtmlUI][ParagraphCache] a font's key follows every byte of its data, whatever the length of the file") {
	// The key hashes the file in 16 byte steps and then a tail of single bytes: a byte changed in the first block, the middle, the last
	// whole block or the tail must each change it, and the same bytes must not.
	const PackedByteArray data = load_inter()->get_data();
	REQUIRE(data.size() > 64);
	Ref<FontFile> reference;
	reference.instantiate();
	reference->set_data(data);
	const uint64_t key = paragraph_font_key(reference);
	const int64_t size = data.size();
	LocalVector<int64_t> positions;
	positions.push_back(0);
	positions.push_back(size / 2);
	positions.push_back(size - 1); // the last byte, in the tail unless the size is a multiple of 16
	positions.push_back(size - (size % 16) - 1); // the last byte of the last whole block
	for (const int64_t at : positions) {
		Ref<FontFile> copy;
		copy.instantiate();
		copy->set_data(data);
		CHECK(paragraph_font_key(copy) == key);
		PackedByteArray changed = data;
		changed.write[at] = changed[at] ^ 0x01;
		Ref<FontFile> other;
		other.instantiate();
		other->set_data(changed);
		CHECK_MESSAGE(paragraph_font_key(other) != key, "a byte changed at ", at, " of ", size);
	}
	// Two files of different lengths with the same start (a file and its own prefix) are different fonts.
	Ref<FontFile> prefix;
	prefix.instantiate();
	prefix->set_data(data.slice(0, size - 3));
	CHECK(paragraph_font_key(prefix) != key);
	paragraph_cache_clear();
}

TEST_CASE("[HtmlUI][ParagraphCache] fonts are told apart by what they are, and an entry is shared by count") {
	Ref<FontFile> a = load_inter();
	Ref<FontFile> b = load_inter();
	CHECK(a->get_instance_id() != b->get_instance_id());
	CHECK(paragraph_font_key(a) == paragraph_font_key(b));
	b->set_hinting(TextServer::HINTING_NONE == a->get_hinting() ? TextServer::HINTING_LIGHT : TextServer::HINTING_NONE);
	CHECK(paragraph_font_key(a) != paragraph_font_key(b)); // a setting that changes the glyphs
	b->set_hinting(a->get_hinting());
	CHECK(paragraph_font_key(a) == paragraph_font_key(b)); // and back: the key follows the font as it changes
	Ref<FontFile> mono;
	mono.instantiate();
	REQUIRE(mono->load_dynamic_font("thirdparty/fonts/JetBrainsMono_Regular.woff2") == OK);
	CHECK(paragraph_font_key(a) != paragraph_font_key(mono));

	paragraph_cache_clear();
	paragraph_cache_reset_stats();
	const ParagraphCacheStats base = paragraph_cache_stats(); // other tests' views may still hold paragraphs
	Vector<Ref<Font>> fonts;
	fonts.push_back(a);
	RID p = shaped_with(a);
	paragraph_cache_register(p, 777, fonts);
	RID again = paragraph_cache_acquire(777); // while the shaper still holds it
	CHECK(again == p);
	CHECK(paragraph_cache_stats().shared_hits == 1);
	paragraph_cache_release(again);
	paragraph_cache_release(p); // the last hold: it stays, nobody holds it
	CHECK(paragraph_cache_stats().held == base.held);
	RID third = paragraph_cache_acquire(777);
	CHECK(third == p);
	paragraph_cache_release(third);
	paragraph_cache_clear();
	CHECK(paragraph_cache_stats().entries == base.entries);
}

TEST_CASE("[HtmlUI][ParagraphCache] an entry whose font changed is never handed out, and its fonts outlive their owner") {
	TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
	paragraph_cache_clear();
	paragraph_cache_reset_stats();
	const int32_t entries_before = paragraph_cache_stats().entries;
	RID held;
	{
		Ref<FontFile> f = load_inter();
		Vector<Ref<Font>> fonts;
		fonts.push_back(f);
		held = shaped_with(f);
		paragraph_cache_register(held, 4242, fonts);
		// The font changes while the paragraph is held: new lookups miss, the holder keeps what it has.
		f->set_antialiasing(f->get_antialiasing() == TextServer::FONT_ANTIALIASING_NONE ? TextServer::FONT_ANTIALIASING_GRAY : TextServer::FONT_ANTIALIASING_NONE);
		CHECK_FALSE(paragraph_cache_acquire(4242).is_valid());
		paragraph_cache_release(held); // not handed out any more: freed
		CHECK(paragraph_cache_stats().entries == entries_before);
	}
	// The entry keeps its font: after the last other reference is gone, the glyphs still name a live face.
	RID kept;
	{
		Ref<FontFile> f = load_inter();
		Vector<Ref<Font>> fonts;
		fonts.push_back(f);
		kept = shaped_with(f);
		paragraph_cache_register(kept, 31337, fonts);
		paragraph_cache_release(kept);
	}
	RID got = paragraph_cache_acquire(31337);
	REQUIRE(got.is_valid());
	const Glyph *g = ts->shaped_text_get_glyphs(got);
	REQUIRE(ts->shaped_text_get_glyph_count(got) > 0);
	CHECK(ts->font_get_name(g[0].font_rid) != String());
	paragraph_cache_release(got);
	paragraph_cache_clear();
}

// A run that has made thousands of fonts (a long session of tests, a page that loads fonts as it goes) keeps answering a font's key from
// what it knows: the table of keys forgets the fonts that are gone, it does not hash a live font's bytes again on every lookup.
TEST_CASE("[HtmlUI][ParagraphCache] the font keys of thousands of dead fonts do not make the live ones hash their data again") {
	Ref<FontFile> live;
	live.instantiate();
	{
		LocalVector<Ref<FontFile>> many;
		for (int i = 0; i < 4300; i++) {
			Ref<FontFile> f;
			f.instantiate();
			(void)paragraph_font_key(f);
			many.push_back(f);
		}
	}
	(void)paragraph_font_key(live);
	paragraph_cache_reset_stats();
	for (int i = 0; i < 20; i++) {
		(void)paragraph_font_key(live);
	}
	CHECK_MESSAGE(paragraph_cache_stats().font_keys_computed == 0, "a live font's key was hashed again by lookups after thousands of fonts were made");
}

TEST_CASE("[HtmlUI][ParagraphCache] texts nobody uses go a few at a time, the ones let go of longest ago first") {
	Ref<TextServer> ts = TS;
	paragraph_cache_clear();
	const int32_t before = paragraph_cache_stats().entries;
	auto show = [&](uint64_t p_signature) { // a text is shown for a frame; true when it was shaped before
		RID p = paragraph_cache_acquire(p_signature);
		const bool known = p.is_valid();
		if (!known) {
			p = ts->create_shaped_text();
			paragraph_cache_register(p, p_signature, Vector<Ref<Font>>());
		}
		paragraph_cache_release(p);
		return known;
	};
	const uint64_t BASE = 0x7E57000000000000ull;
	int32_t last = before, most = 0, largest_drop = 0;
	int forgotten = 0;
	for (int i = 0; i < 9000; i++) {
		show(BASE + 1 + i);
		if (i % 500 == 0 && !show(BASE) && i > 0) {
			forgotten++; // (a text that comes back now and then is kept)
		}
		if (i > 4000) {
			const int32_t now = paragraph_cache_stats().entries;
			largest_drop = MAX(largest_drop, last - now);
			most = MAX(most, now);
			last = now;
		}
	}
	CHECK_MESSAGE(largest_drop <= 2, "freed at once: ", largest_drop);
	// Room for 2 MiB of estimated cost, 1,536 B for a paragraph with no text: 1,365 of these (task 526: it was 4,096 texts, whatever they weighed).
	CHECK_MESSAGE(most - before <= 1366, "kept: ", most);
	CHECK(most - before >= 1360);
	CHECK(forgotten == 0);
	CHECK(show(BASE + 9000)); // the newest is there
	CHECK_FALSE(show(BASE + 1)); // the oldest is not
	// Many held at once: room for twice as many, which goes back as texts go.
	LocalVector<RID> held;
	for (int i = 0; i < 5000; i++) {
		RID p = ts->create_shaped_text();
		paragraph_cache_register(p, BASE + 100000 + i, Vector<Ref<Font>>());
		held.push_back(p);
	}
	for (const RID &p : held) {
		paragraph_cache_release(p);
	}
	int found = 0;
	for (int i = 0; i < 5000; i++) {
		found += show(BASE + 100000 + i) ? 1 : 0;
	}
	CHECK_MESSAGE(found == 5000, "found again: ", found);
	for (int i = 0; i < 20000; i++) {
		show(BASE + 200000 + i);
	}
	CHECK_MESSAGE(paragraph_cache_stats().entries - before <= 1366, "room given back: ", paragraph_cache_stats().entries);
	paragraph_cache_clear();
	CHECK(paragraph_cache_stats().entries == before);
}

TEST_CASE("[HtmlUI][ParagraphCache] texts nobody uses are kept by what they weigh, a long one counting for many short ones") {
	Ref<TextServer> ts = TS;
	const Ref<Font> font = load_inter();
	paragraph_cache_clear();
	const int32_t before = paragraph_cache_stats().entries;
	Vector<Ref<Font>> fonts;
	fonts.push_back(font);
	const String text = String("x").repeat(2000); // about 256 KB by the cache's estimate
	const uint64_t BASE = 0x7E58000000000000ull;
	for (int i = 0; i < 100; i++) {
		RID p = ts->create_shaped_text();
		ts->shaped_text_add_string(p, text, font->get_rids(), 16);
		paragraph_cache_register(p, BASE + i, fonts);
		paragraph_cache_release(p);
	}
	// 100 texts nobody holds, 25 MB of them by the estimate: the room is 2 MiB, so a few stay (and never none: the newest is there).
	const int32_t kept = paragraph_cache_stats().entries - before;
	CHECK_MESSAGE(kept <= 12, "kept: ", kept);
	CHECK(kept >= 1);
	const RID newest = paragraph_cache_acquire(BASE + 99);
	CHECK(newest.is_valid());
	paragraph_cache_release(newest);
	paragraph_cache_clear();
	CHECK(paragraph_cache_stats().entries == before);
}

TEST_CASE("[SceneTree][HtmlUI][Layout] A single plain word has no opportunity to break a line, in any language") {
	for (const char *word : { "Score", "0", "1,234", "1,234,567.89", "12:34:56", "50/100", "75%", "x2", "Level9", "", "$5", "$1043", "$1,234.50" }) {
		CHECK_MESSAGE(is_single_plain_word(word), word);
	}
	for (const char *other : { "a b", " a", "a ", "a-b", "-5", "a/b", "a,b", "1,", ",1", "1,,2", "5% a", "50%1", "$", "$a", "5$", "$-5", "$$5", "a\tb", "1\n2" }) {
		CHECK_FALSE_MESSAGE(is_single_plain_word(other), other);
	}
	CHECK_FALSE(is_single_plain_word(String::utf8("\u6f22\u5b57")));
	CHECK_FALSE(is_single_plain_word(String::utf8("1\u00ad2")));

	// Whatever it accepts, the TextServer finds nothing in.
	Ref<Font> font = ThemeDB::get_singleton()->get_fallback_font();
	REQUIRE(font.is_valid());
	const String alphabet = "aZeb0123456789,.:/%-$ ";
	RandomNumberGenerator rng;
	rng.set_seed(203);
	int accepted = 0;
	int wrong = 0;
	int broken = 0; // of those it does not accept, the ones with an opportunity: the comparison can tell
	for (int i = 0; i < 20000; i++) {
		String text;
		const int length = rng.randi_range(1, 7);
		for (int k = 0; k < length; k++) {
			text += alphabet[rng.randi_range(0, alphabet.length() - 1)];
		}
		const bool plain = is_single_plain_word(text);
		if (!plain && i % 10 != 0) {
			continue;
		}
		const char *languages[] = { "en", "ja", "zh", "ko", "th", "fi", "de", "fr", "ar" };
		RID shaped = TS->create_shaped_text();
		TS->shaped_text_add_string(shaped, text, font->get_rids(), 16, Dictionary(), languages[i % std_size(languages)]);
		TS->shaped_text_update_breaks(shaped);
		bool breaks = false;
		const Glyph *glyphs = TS->shaped_text_get_glyphs(shaped);
		for (int g = 0; g < TS->shaped_text_get_glyph_count(shaped); g++) {
			breaks = breaks || (glyphs[g].flags & (TextServer::GRAPHEME_IS_BREAK_SOFT | TextServer::GRAPHEME_IS_BREAK_HARD | TextServer::GRAPHEME_IS_VIRTUAL | TextServer::GRAPHEME_IS_SPACE));
		}
		TS->free_rid(shaped);
		accepted += plain ? 1 : 0;
		broken += !plain && breaks ? 1 : 0;
		if (plain && breaks) {
			wrong++;
			MESSAGE("has a break: ", text);
		}
	}
	CHECK(wrong == 0);
	CHECK_MESSAGE(accepted > 2000, "accepted: ", accepted);
	CHECK_MESSAGE(broken > 100, "broken: ", broken);
}

TEST_CASE("[SceneTree][HtmlUI][Layout] Plain words break a line after each space and nowhere else, in any language") {
	for (const char *text : { "Wave 12", "Find 3/12 herbs", "Time 12:34", "Hull 75% ok", "Quest: go home.", "a b c", "Cost $5", "$5 x", "$5 or $10", "Price: $1,234.50 now" }) {
		CHECK_MESSAGE(is_plain_words(text), text);
	}
	for (const char *other : { " a", "a ", "a  b", "a - b", "a-b c", "(a) b", "a 'b'", "a\tb", "a\nb", "x %5", "a.. b", "a/b c", "a$5", "$ 5", "$a", "5 $", "$$5 x" }) {
		CHECK_FALSE_MESSAGE(is_plain_words(other), other);
	}
	Ref<Font> font = ThemeDB::get_singleton()->get_fallback_font();
	REQUIRE(font.is_valid());
	const String alphabet = "aZeb0123  456789,.:/%-!?($";
	RandomNumberGenerator rng;
	rng.set_seed(2033);
	int accepted = 0, with_space = 0, wrong = 0, other_breaks = 0;
	for (int i = 0; i < 60000; i++) {
		String text;
		const int length = rng.randi_range(2, 9);
		for (int k = 0; k < length; k++) {
			text += alphabet[rng.randi_range(0, alphabet.length() - 1)];
		}
		const bool plain = is_plain_words(text);
		if (!plain && i % 20 != 0) {
			continue;
		}
		const char *languages[] = { "en", "ja", "zh", "ko", "th", "fi", "de", "fr", "ar" };
		RID shaped = TS->create_shaped_text();
		TS->shaped_text_add_string(shaped, text, font->get_rids(), 16, Dictionary(), languages[i % std_size(languages)]);
		TS->shaped_text_update_breaks(shaped);
		LocalVector<uint8_t> found;
		found.resize_initialized(length + 1);
		bool extra = false; // a glyph the marks added, or a forced break
		const Glyph *glyphs = TS->shaped_text_get_glyphs(shaped);
		for (int g = 0; g < TS->shaped_text_get_glyph_count(shaped); g++) {
			extra = extra || (glyphs[g].flags & (TextServer::GRAPHEME_IS_BREAK_HARD | TextServer::GRAPHEME_IS_VIRTUAL));
			if (glyphs[g].flags & TextServer::GRAPHEME_IS_BREAK_SOFT) {
				found[glyphs[g].end] = 1;
			}
		}
		TS->free_rid(shaped);
		bool same = !extra;
		for (int k = 1; k <= length; k++) {
			same = same && (found[k] != 0) == (text[k - 1] == ' ');
		}
		accepted += plain ? 1 : 0;
		with_space += plain && text.contains(" ") ? 1 : 0;
		other_breaks += !plain && !same ? 1 : 0;
		if (plain && !same) {
			wrong++;
			if (wrong < 20) {
				MESSAGE("breaks elsewhere: '", text, "'");
			}
		}
	}
	CHECK(wrong == 0);
	CHECK_MESSAGE(with_space > 1000, "with a space: ", with_space, " of ", accepted);
	CHECK_MESSAGE(other_breaks > 100, "other: ", other_breaks);
}

TEST_CASE("[SceneTree][HtmlUI][Layout] Words whose paragraph was shaped without marks are still spaced and justified") {
	// The same text four times: plain first, so the shared paragraph has no marks when the others want them.
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 400));
	view->load_html_string("<style>p{margin:0;width:150px;font-size:16px} span{display:inline-block}</style><p id=a>one two three four five six</p><p id=b style='text-align:justify'>one two three four five six</p><span id=c>one two three</span><br><span id=d style='word-spacing:10px'>one two three</span>");
	view->update_now();
	const float plain_w = view->get_element_by_id("c")->get_bounding_rect().size.x;
	const float spaced_w = view->get_element_by_id("d")->get_bounding_rect().size.x;
	CHECK_MESSAGE(Math::abs(spaced_w - plain_w - 20.0f) < 0.1f, plain_w, " ", spaced_w);
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.y == view->get_element_by_id("b")->get_bounding_rect().size.y);
	const LayoutTree &tree = view->get_layout_tree();
	float widths[2] = {};
	for (const Box &box : tree.boxes) {
		for (int i = 0; i < box.text_fragments.size() && i < 1; i++) {
			const String parent = box.node == INVALID_NODE ? String() : view->get_dom().get_attribute(view->get_dom().get(box.node).parent, "id") ? *view->get_dom().get_attribute(view->get_dom().get(box.node).parent, "id")
																																				  : String();
			if (parent == "a" || parent == "b") {
				widths[parent == "b"] = TS->shaped_text_get_width(box.text_fragments[i].shaped);
			}
		}
	}
	CHECK(widths[0] > 0.0f);
	CHECK_MESSAGE(widths[1] > widths[0] + 2.0f, widths[0], " ", widths[1]); // the first line of b reaches the right edge
	memdelete(view);
}

} // namespace TestHtmlUIParagraphCache
