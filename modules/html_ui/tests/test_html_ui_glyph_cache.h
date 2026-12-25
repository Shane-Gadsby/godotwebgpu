/**************************************************************************/
/*  test_html_ui_glyph_cache.h                                            */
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
#include "core/os/os.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/font.h"
#include "servers/text/text_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/glyph_cache.h"
#include "modules/html_ui/layout/layout_tree.h"

// Task 799: the MSDF glyphs of a face are kept in a folder between runs (`html_ui/text/glyph_cache_folder`) and put back before the first
// draw. The cases check that what comes back is the bytes the text server made (the atlas pages and the glyph table), that a file of
// another font or a damaged one is never used, and that nothing is written while the setting is empty.

namespace TestHtmlUIGlyphCache {

using namespace HtmlUI;

static TextServer *msdf_server() {
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	return ts && ts->has_feature(TextServer::FEATURE_FONT_MSDF) && ts->has_method("msdf_cache_key") ? ts : nullptr;
}

static Ref<Font> load_face(const char *p_name) {
	Ref<FontFile> f;
	f.instantiate();
	REQUIRE_MESSAGE(f->load_dynamic_font(String("thirdparty/fonts/") + p_name) == OK, "cannot load the test font");
	return f;
}

static String fresh_dir() {
	return OS::get_singleton()->get_user_data_dir().path_join("glyph_cache_test_" + itos(OS::get_singleton()->get_ticks_usec()));
}

// What a style's MSDF twin is: registers a face, resolves the MSDF chain (which looks for a kept file) and returns the twin's RID.
static RID twin_rid_of(const Ref<Font> &p_face, const String &p_family) {
	FontResolver::register_font_face(p_family, 400, FONT_STYLE_NORMAL, p_face);
	ComputedStyle s;
	s.font_family.push_back(p_family);
	REQUIRE(FontResolver::resolve_msdf(s).is_valid());
	Ref<FontFile> twin = FontResolver::get_msdf_twin(p_face);
	REQUIRE(twin.is_valid());
	return twin->get_rids()[0];
}

static bool same_bytes(const PackedByteArray &p_a, const PackedByteArray &p_b) {
	return p_a.size() == p_b.size() && memcmp(p_a.ptr(), p_b.ptr(), p_a.size()) == 0;
}

// The export's parts joined: the bytes a file holds unpacked, and what msdf_cache_import() reads.
static PackedByteArray export_bytes(TextServer *p_ts, const RID &p_rid) {
	const Array parts = p_ts->call("msdf_cache_export", p_rid);
	PackedByteArray all;
	for (const Variant &part : parts) {
		all.append_array(part);
	}
	return all;
}

static void make_glyphs(TextServer *p_ts, const RID &p_rid, int64_t p_from, int64_t p_to) {
	p_ts->font_render_range(p_rid, Vector2i(FontResolver::MSDF_SOURCE_SIZE, 0), p_from, p_to);
}

TEST_CASE("[HtmlUI][GlyphCache] kept glyphs come back as the bytes the text server made, and are not made again") {
	TextServer *ts = msdf_server();
	if (!ts) {
		return;
	}
	const String dir = fresh_dir();
	GlyphCache::set_dir_override(dir, true);
	GlyphCache::reset_stats();
	FontResolver::clear_font_faces(true);

	// First run: the glyphs are made and written.
	Ref<Font> face = load_face("Inter_Regular.woff2");
	RID rid = twin_rid_of(face, "KeptA");
	CHECK(GlyphCache::get_stats().glyphs_restored == 0); // nothing kept yet
	make_glyphs(ts, rid, 'A', 'Z');
	const int64_t made = ts->call("msdf_cache_glyph_count", rid);
	CHECK(made > 20);
	const PackedByteArray fresh = export_bytes(ts, rid);
	REQUIRE(fresh.size() > 0);
	GlyphCache::flush();
	CHECK(GlyphCache::get_stats().files_written == 1);
	CHECK(GlyphCache::get_stats().bytes_written > 0);
	CHECK(GlyphCache::get_stats().bytes_written < fresh.size()); // (the pages are mostly white, so the file is far smaller)

	// Second run: a new face object of the same font. Its glyphs are there before anything is drawn, byte for byte.
	FontResolver::clear_font_faces(true);
	Ref<Font> face2 = load_face("Inter_Regular.woff2");
	RID rid2 = twin_rid_of(face2, "KeptA");
	CHECK(rid2 != rid);
	CHECK(GlyphCache::get_stats().caches_restored == 1);
	CHECK(GlyphCache::get_stats().glyphs_restored == made);
	CHECK((int64_t)ts->call("msdf_cache_glyph_count", rid2) == made);
	const PackedByteArray restored = export_bytes(ts, rid2);
	CHECK(same_bytes(restored, fresh));

	// The same glyphs asked for again are not made again: they stay what they were (made again they would equal this too, so the
	// next case changes a byte of the kept file and shows the change survive).
	make_glyphs(ts, rid2, 'A', 'Z');
	CHECK((int64_t)ts->call("msdf_cache_glyph_count", rid2) == made);
	CHECK(same_bytes(export_bytes(ts, rid2), fresh));

	// A glyph the file lacks is made as ever and joins the others; the earlier ones are untouched.
	make_glyphs(ts, rid2, 'a', 'f');
	CHECK((int64_t)ts->call("msdf_cache_glyph_count", rid2) > made);
	GlyphCache::flush();
	CHECK(GlyphCache::get_stats().files_written == 2);

	// What a run with no cache at all makes is the same bytes as what the cache gave back.
	GlyphCache::set_dir_override(String(), true);
	FontResolver::clear_font_faces(true);
	Ref<Font> face3 = load_face("Inter_Regular.woff2");
	RID rid3 = twin_rid_of(face3, "KeptA");
	make_glyphs(ts, rid3, 'A', 'Z');
	CHECK(same_bytes(export_bytes(ts, rid3), fresh));

	FontResolver::clear_font_faces(true);
	GlyphCache::set_dir_override(String(), false);
	Ref<DirAccess> da = DirAccess::open(dir);
	if (da.is_valid()) {
		da->erase_contents_recursive();
	}
	DirAccess::remove_absolute(dir);
}

TEST_CASE("[HtmlUI][GlyphCache] the glyphs of a kept file are the ones the file has, not made again") {
	TextServer *ts = msdf_server();
	if (!ts) {
		return;
	}
	GlyphCache::set_dir_override(String(), true);
	FontResolver::clear_font_faces(true);
	Ref<Font> face = load_face("Inter_Regular.woff2");
	RID rid = twin_rid_of(face, "Tamper");
	make_glyphs(ts, rid, 'A', 'F');
	PackedByteArray bytes = export_bytes(ts, rid);
	const PackedByteArray original = bytes;
	REQUIRE(bytes.size() > 100);
	// A pixel in the middle of the first glyph, in the first page (the page's bytes start at 28; its width is the first int of the page):
	// a pixel made again would be what it was, so a changed one that is still changed was taken from the file.
	const PackedInt32Array list = ts->font_get_glyph_list(rid, Vector2i(FontResolver::MSDF_SOURCE_SIZE, 0));
	REQUIRE(list.size() > 0);
	const Rect2 uv = ts->font_get_glyph_uv_rect(rid, Vector2i(FontResolver::MSDF_SOURCE_SIZE, 0), list[0]);
	REQUIRE(ts->font_get_glyph_texture_idx(rid, Vector2i(FontResolver::MSDF_SOURCE_SIZE, 0), list[0]) == 0);
	int page_w = 0;
	memcpy(&page_w, bytes.ptr() + 12, 4);
	const int at = 28 + ((int)(uv.position.y + uv.size.y / 2) * page_w + (int)(uv.position.x + uv.size.x / 2)) * 4;
	REQUIRE(at + 3 < bytes.size());
	const uint8_t was = bytes[at];
	bytes.write[at] = was ^ 0x55;

	FontResolver::clear_font_faces(true);
	Ref<Font> face2 = load_face("Inter_Regular.woff2");
	RID rid2 = twin_rid_of(face2, "Tamper");
	CHECK((int64_t)ts->call("msdf_cache_import", rid2, bytes) > 0);
	make_glyphs(ts, rid2, 'A', 'F');
	const PackedByteArray after = export_bytes(ts, rid2);
	CHECK(same_bytes(after, bytes)); // the changed byte is still there: the page was taken, not made again
	CHECK_FALSE(same_bytes(after, original));

	// A font that has made glyphs of its own takes nothing.
	CHECK((int64_t)ts->call("msdf_cache_import", rid2, bytes) == -1);
	// Damaged bytes are refused whole, and the font keeps what it had.
	FontResolver::clear_font_faces(true);
	Ref<Font> face3 = load_face("Inter_Regular.woff2");
	RID rid3 = twin_rid_of(face3, "Tamper");
	PackedByteArray cut = bytes.slice(0, bytes.size() - 5);
	CHECK((int64_t)ts->call("msdf_cache_import", rid3, cut) == -1);
	CHECK((int64_t)ts->call("msdf_cache_glyph_count", rid3) == 0);
	PackedByteArray junk;
	junk.resize(64);
	CHECK((int64_t)ts->call("msdf_cache_import", rid3, junk) == -1);
	FontResolver::clear_font_faces(true);
	GlyphCache::set_dir_override(String(), false);
}

TEST_CASE("[HtmlUI][GlyphCache] a file is only read by the font and settings it was made for, and a damaged file is made again") {
	TextServer *ts = msdf_server();
	if (!ts) {
		return;
	}
	const String dir = fresh_dir();
	GlyphCache::set_dir_override(dir, true);
	GlyphCache::reset_stats();
	FontResolver::clear_font_faces(true);

	Ref<Font> regular = load_face("Inter_Regular.woff2");
	RID rid = twin_rid_of(regular, "Keyed");
	const String key = ts->call("msdf_cache_key", rid);
	CHECK_FALSE(key.is_empty());
	make_glyphs(ts, rid, 'A', 'F');
	GlyphCache::flush();
	CHECK(GlyphCache::get_stats().files_written == 1);

	// Another font: another key, and it finds no file.
	Ref<Font> bold = load_face("Inter_Bold.woff2");
	RID bold_rid = twin_rid_of(bold, "KeyedBold");
	CHECK(String(ts->call("msdf_cache_key", bold_rid)) != key);
	CHECK(GlyphCache::get_stats().caches_restored == 0);
	// The same font with another MSDF range or size, another key.
	Ref<FontFile> twin = FontResolver::get_msdf_twin(regular);
	twin->set_msdf_pixel_range(FontResolver::MSDF_PIXEL_RANGE + 2);
	CHECK(String(ts->call("msdf_cache_key", rid)) != key);
	twin->set_msdf_pixel_range(FontResolver::MSDF_PIXEL_RANGE);
	CHECK(String(ts->call("msdf_cache_key", rid)) == key);
	// Another variation of a face is another cache of the twin, with its own key.
	twin->set_embolden(0, 0.4f);
	CHECK(String(ts->call("msdf_cache_key", rid)) != key);
	twin->set_embolden(0, 0.0f);

	// A damaged file: used by no one, and the next flush writes a good one over it.
	FontResolver::clear_font_faces(true);
	String file;
	{
		Ref<DirAccess> da = DirAccess::open(dir);
		REQUIRE(da.is_valid());
		da->list_dir_begin();
		for (String f = da->get_next(); !f.is_empty(); f = da->get_next()) {
			if (f.get_extension() == "msdfcache" && file.is_empty()) {
				file = dir.path_join(f);
			}
		}
		da->list_dir_end();
	}
	REQUIRE_FALSE(file.is_empty());
	{
		Ref<FileAccess> fa = FileAccess::open(file, FileAccess::READ_WRITE);
		REQUIRE(fa.is_valid());
		fa->seek(fa->get_length() - 3);
		fa->store_32(0xDEADBEEF);
	}
	GlyphCache::reset_stats();
	Ref<Font> again = load_face("Inter_Regular.woff2");
	RID again_rid = twin_rid_of(again, "Keyed");
	CHECK(GlyphCache::get_stats().caches_restored == 0);
	CHECK(GlyphCache::get_stats().files_rejected == 1);
	make_glyphs(ts, again_rid, 'A', 'F');
	GlyphCache::flush();
	CHECK(GlyphCache::get_stats().files_written == 1);
	FontResolver::clear_font_faces(true);
	GlyphCache::reset_stats();
	Ref<Font> third = load_face("Inter_Regular.woff2");
	twin_rid_of(third, "Keyed");
	CHECK(GlyphCache::get_stats().caches_restored == 1);

	FontResolver::clear_font_faces(true);
	GlyphCache::set_dir_override(String(), false);
	Ref<DirAccess> da = DirAccess::open(dir);
	if (da.is_valid()) {
		da->erase_contents_recursive();
	}
	DirAccess::remove_absolute(dir);
}

TEST_CASE("[HtmlUI][GlyphCache] with the setting empty nothing is read or written") {
	TextServer *ts = msdf_server();
	if (!ts) {
		return;
	}
	GlyphCache::set_dir_override(String(), true);
	GlyphCache::reset_stats();
	FontResolver::clear_font_faces(true);
	Ref<Font> face = load_face("Inter_Regular.woff2");
	RID rid = twin_rid_of(face, "Off");
	make_glyphs(ts, rid, 'A', 'F');
	GlyphCache::flush();
	const GlyphCache::Stats st = GlyphCache::get_stats();
	CHECK(st.files_written == 0);
	CHECK(st.caches_restored == 0);
	CHECK(st.files_rejected == 0);
	FontResolver::clear_font_faces(true);
	GlyphCache::set_dir_override(String(), false);
}

TEST_CASE("[HtmlUI][GlyphCache] a full folder takes no more files") {
	TextServer *ts = msdf_server();
	if (!ts) {
		return;
	}
	const String dir = fresh_dir();
	GlyphCache::set_dir_override(dir, true);
	GlyphCache::reset_stats();
	FontResolver::clear_font_faces(true);

	Ref<Font> regular = load_face("Inter_Regular.woff2");
	RID rid = twin_rid_of(regular, "Full");
	make_glyphs(ts, rid, 'A', 'F');
	GlyphCache::flush();
	REQUIRE(GlyphCache::get_stats().files_written == 1);
	// Room for what is there and nothing like another face's file.
	GlyphCache::set_max_dir_bytes_override(GlyphCache::get_stats().bytes_written + 16);
	Ref<Font> bold = load_face("Inter_Bold.woff2");
	RID bold_rid = twin_rid_of(bold, "FullBold");
	make_glyphs(ts, bold_rid, 'A', 'F');
	GlyphCache::flush();
	CHECK(GlyphCache::get_stats().files_written == 1);

	GlyphCache::set_max_dir_bytes_override(-1);
	FontResolver::clear_font_faces(true);
	GlyphCache::set_dir_override(String(), false);
	Ref<DirAccess> da = DirAccess::open(dir);
	if (da.is_valid()) {
		da->erase_contents_recursive();
	}
	DirAccess::remove_absolute(dir);
}

// The files that would be read: a write under way has a temporary name, which is not one.
static int64_t files_in(const String &p_dir) {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	int64_t n = 0;
	if (da.is_valid()) {
		for (const String &f : da->get_files()) {
			n += f.get_extension() == "msdfcache" ? 1 : 0;
		}
	}
	return n;
}

// Task 806: what the timer starts is done a frame at a time, and reads back the same.
TEST_CASE("[SceneTree][HtmlUI][GlyphCache] a write is spread over frames, and the file reads back as the same bytes") {
	TextServer *ts = msdf_server();
	if (!ts) {
		return;
	}
	const String dir = fresh_dir();
	GlyphCache::set_dir_override(dir, true);
	GlyphCache::reset_stats();
	FontResolver::clear_font_faces(true);

	Ref<Font> face = load_face("Inter_Regular.woff2");
	RID rid = twin_rid_of(face, "Sliced");
	make_glyphs(ts, rid, 'A', 'Z');
	PackedByteArray fresh = export_bytes(ts, rid);
	const int64_t chunk = GlyphCache::CHUNK_BYTES;
	const int64_t chunks = (fresh.size() + chunk - 1) / chunk;
	REQUIRE(chunks >= 4);

	// With no time to spare a step is one thing: the glyphs taken out, then a chunk each, the file in the folder after the last.
	REQUIRE(GlyphCache::step(0));
	CHECK(files_in(dir) == 0);
	for (int64_t i = 0; i < chunks; i++) {
		CHECK(GlyphCache::get_stats().files_written == 0);
		REQUIRE(GlyphCache::step(0));
	}
	CHECK(GlyphCache::get_stats().files_written == 1);
	CHECK(files_in(dir) == 1);
	CHECK_FALSE(GlyphCache::step(0));

	FontResolver::clear_font_faces(true);
	Ref<Font> face2 = load_face("Inter_Regular.woff2");
	RID rid2 = twin_rid_of(face2, "Sliced");
	CHECK(GlyphCache::get_stats().caches_restored == 1);
	CHECK(same_bytes(export_bytes(ts, rid2), fresh));

	// Glyphs made while a file is being written are not in it, and are written after it.
	GlyphCache::reset_stats();
	make_glyphs(ts, rid2, 'a', 'f');
	REQUIRE(GlyphCache::step(0)); // the cursor is past the only face: a new round
	REQUIRE(GlyphCache::get_stats().files_written == 0);
	make_glyphs(ts, rid2, 'g', 'k');
	fresh = export_bytes(ts, rid2);
	GlyphCache::flush();
	CHECK(GlyphCache::get_stats().files_written == 2);

	FontResolver::clear_font_faces(true);
	Ref<Font> face3 = load_face("Inter_Regular.woff2");
	RID rid3 = twin_rid_of(face3, "Sliced");
	CHECK(same_bytes(export_bytes(ts, rid3), fresh));

	// What the timer calls: nothing is written in the frame it starts in, and the file is there some frames later.
	GlyphCache::reset_stats();
	make_glyphs(ts, rid3, '0', '9');
	GlyphCache::write_in_pieces();
	int frames = 0;
	while (GlyphCache::get_stats().files_written == 0 && frames < 200) {
		SceneTree::get_singleton()->process(0.016);
		frames++;
	}
	CHECK(frames >= 1);
	CHECK(GlyphCache::get_stats().files_written == 1);
	CHECK(GlyphCache::get_stats().steps >= 2);

	FontResolver::clear_font_faces(true);
	GlyphCache::set_dir_override(String(), false);
	Ref<DirAccess> da = DirAccess::open(dir);
	if (da.is_valid()) {
		da->erase_contents_recursive();
	}
	DirAccess::remove_absolute(dir);
}

// Task 822: a face with several atlas pages. The export hands the pages over as they are, so taking the glyphs costs no copy
// of them and no step of a write works through more than a chunk of one.
TEST_CASE("[HtmlUI][GlyphCache] with several atlas pages no step of a write takes or packs a whole page") {
	TextServer *ts = msdf_server();
	if (!ts) {
		return;
	}
	const String dir = fresh_dir();
	GlyphCache::set_dir_override(dir, true);
	GlyphCache::reset_stats();
	FontResolver::clear_font_faces(true);

	const Vector2i size(FontResolver::MSDF_SOURCE_SIZE, 0);
	Ref<Font> face = load_face("DroidSansFallback.woff2");
	RID rid = twin_rid_of(face, "Pages");
	make_glyphs(ts, rid, 0x4E00, 0x4F30);
	const int64_t pages = ts->font_get_texture_count(rid, size);
	REQUIRE(pages >= 4);

	// The export's pages are the images' own bytes.
	const Array parts = ts->call("msdf_cache_export", rid);
	REQUIRE(parts.size() == pages * 2 + 1);
	for (int i = 0; i < pages; i++) {
		const Ref<Image> image = ts->font_get_texture_image(rid, size, i);
		REQUIRE(image.is_valid());
		CHECK(PackedByteArray(parts[i * 2 + 1]).ptr() == image->ptr());
		CHECK(image->get_data_size() > GlyphCache::CHUNK_BYTES);
	}

	const PackedByteArray fresh = export_bytes(ts, rid);
	const int64_t chunks = (fresh.size() + GlyphCache::CHUNK_BYTES - 1) / GlyphCache::CHUNK_BYTES;
	REQUIRE(GlyphCache::step(0));
	CHECK(GlyphCache::get_stats().raw_bytes_packed == 0); // taking the glyphs packs nothing
	int64_t steps = 0;
	while (GlyphCache::get_stats().files_written == 0 && steps <= chunks) {
		const int64_t before = GlyphCache::get_stats().raw_bytes_packed;
		REQUIRE(GlyphCache::step(0));
		CHECK(GlyphCache::get_stats().raw_bytes_packed - before <= GlyphCache::CHUNK_BYTES);
		if (++steps == 2) {
			// Glyphs drawn into a page while it is being written: the file holds the glyphs as they were taken.
			make_glyphs(ts, rid, 0x5000, 0x5010);
		}
	}
	CHECK(steps == chunks);
	CHECK(GlyphCache::get_stats().raw_bytes_packed == fresh.size());
	CHECK(files_in(dir) == 1);
	CHECK(Ref<DirAccess>(DirAccess::open(dir))->get_files().size() == 1); // the temporary name is gone
	CHECK_FALSE(same_bytes(export_bytes(ts, rid), fresh));

	GlyphCache::set_dir_override(dir, true); // (forgets what is attached, so the later glyphs are not written over the file)
	FontResolver::clear_font_faces(true);
	Ref<Font> again = load_face("DroidSansFallback.woff2");
	RID again_rid = twin_rid_of(again, "Pages");
	CHECK(same_bytes(export_bytes(ts, again_rid), fresh));

	FontResolver::clear_font_faces(true);
	GlyphCache::set_dir_override(String(), false);
	Ref<DirAccess> da = DirAccess::open(dir);
	if (da.is_valid()) {
		da->erase_contents_recursive();
	}
	DirAccess::remove_absolute(dir);
}

} // namespace TestHtmlUIGlyphCache
