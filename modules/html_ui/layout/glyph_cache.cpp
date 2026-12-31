/**************************************************************************/
/*  glyph_cache.cpp                                                       */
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

#include "glyph_cache.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/compression.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/marshalls.h"
#include "core/object/callable_mp.h"
#include "core/object/object.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/font.h"
#include "servers/text/text_server.h"

namespace HtmlUI {

namespace {

constexpr uint32_t FILE_MAGIC = 0x31434748; // "HGC1"
constexpr uint32_t PARTS_MAGIC = 0x32434748; // "HGC2": the list of the part files (task 927)
constexpr uint32_t MAX_PARTS = 4096;
// The most steps a part waits for the browser's storage sync to finish, in case a game writes files without pause.
constexpr int MAX_SYNC_WAIT_STEPS = 120;
constexpr uint32_t MAX_RAW_BYTES = 64u * 1024u * 1024u;
constexpr int64_t MAX_DIR_BYTES = 64ll * 1024 * 1024;
constexpr const char *EXTENSION = "msdfcache";
constexpr const char *TEMP_SUFFIX = ".tmp";
constexpr double WRITE_DELAY_SEC = 1.5; // after the first drawn glyphs: new glyphs usually come in a burst
constexpr double IDLE_DELAY_SEC = 10.0; // when the last check found nothing new
// Task 806. A write is spread over frames, as compressing one page of glyphs costs a few ms in a browser: the pages are
// packed a chunk at a time (each a zstd frame of its own, which read back as one), for about this long a frame. Task 822: the
// text server hands the pages over without copying them, and each chunk goes to the file as it is packed, so no frame pays
// for a whole page or a whole file however many pages a face has.
constexpr uint64_t STEP_BUDGET_USEC = 1000;

struct Entry {
	ObjectID font;
	int cache = 0;
	String path;
	String key;
	int64_t known_glyphs = 0; // what the file (or the last write) holds
	bool writable = true;
};

// The file being written: the glyphs as they were when it was started, packed so far.
struct Write {
	bool active = false;
	ObjectID font;
	String path;
	String key;
	int64_t glyphs = 0;
	Vector<PackedByteArray> parts; // the payload, as msdf_cache_export() hands it out: the pages are not copies
	int64_t size = 0; // payload bytes
	int64_t taken = 0; // payload bytes packed
	int part = 0; // the part the next byte comes from,
	int64_t part_at = 0; // and where in it
	Vector<uint8_t> chunk; // the bytes being packed,
	Vector<uint8_t> packed; // and what zstd made of them
	Ref<FileAccess> out; // the file so far, under a name of its own (path + TEMP_SUFFIX) until it is whole
	// Task 927, when the file is split (part_bytes over 0; `out` is not used then).
	int64_t part_bytes = 0;
	Vector<uint8_t> buffer; // packed bytes not yet in a part file
	Vector<uint32_t> part_sizes; // the part files written
	uint32_t generation = 0; // in their names, so a new set never overwrites the one in use
	int64_t stored = 0; // bytes of them
	int waited = 0; // steps spent waiting for the storage sync
	// The set the finished file replaces.
	Vector<String> old_parts;
	int64_t old_bytes = 0;
};

struct State {
	Write write;
	uint32_t cursor = 0; // the next entry this round of writes looks at
	bool stepping = false; // connected to the tree's process_frame
	bool wrote = false;
	HashMap<ObjectID, int> seen; // font -> how many of its caches have been looked at
	LocalVector<Entry> entries;
	bool timer_armed = false;
	bool pruned = false;
	int64_t dir_bytes = 0; // what the folder holds, counted at the first write and kept up to date by the later ones
	int64_t max_dir_bytes = MAX_DIR_BYTES;
	bool use_override = false;
	String dir_override;
	int64_t part_bytes_override = -1;
	int sync_pending_override = -1;
	GlyphCache::Stats stats;
};

State &state() {
	static State s;
	return s;
}

TextServer *text_server() {
	TextServerManager *m = TextServerManager::get_singleton();
	TextServer *ts = m ? m->get_primary_interface().ptr() : nullptr;
	return ts && ts->has_method(SNAME("msdf_cache_key")) ? ts : nullptr;
}

// The glyphs of one variation of a font file. FontFile::get_rids() lists the first alone: synthetic bold, a synthetic slant and a variable
// font's axes each have a set of their own (task 1222).
RID variation_rid(const Ref<FontFile> &p_font, int p_cache) {
#ifdef HTML_UI_GDEXTENSION
	return p_font->find_variation(p_font->get_variation_coordinates(p_cache), p_font->get_face_index(p_cache), p_font->get_embolden(p_cache), p_font->get_transform(p_cache),
			p_font->get_extra_spacing(p_cache, TextServer::SPACING_TOP), p_font->get_extra_spacing(p_cache, TextServer::SPACING_BOTTOM),
			p_font->get_extra_spacing(p_cache, TextServer::SPACING_SPACE), p_font->get_extra_spacing(p_cache, TextServer::SPACING_GLYPH),
			p_font->get_extra_baseline_offset(p_cache)); // (not the palette: colour glyphs are never MSDF)
#else
	return p_font->get_cache_rid(p_cache); // (find_variation() opens the font to ask for its axes: every font of the chain, drawn or not)
#endif
}

String engine_prefix() {
	const String hash = String(Engine::get_singleton()->get_version_info().get("hash", String()));
	return (hash.is_empty() ? String("dev") : hash.substr(0, 10));
}

void arm_timer(double p_delay) {
	State &s = state();
	SceneTree *tree = SceneTree::get_singleton();
	if (s.timer_armed || !tree) {
		return;
	}
	s.timer_armed = true;
	Ref<SceneTreeTimer> timer = tree->create_timer(p_delay);
	timer->connect("timeout", callable_mp_static(&GlyphCache::write_in_pieces), Object::CONNECT_ONE_SHOT);
}

// What the file of a cache's name holds when it is split: the part files' generation and sizes.
struct PartList {
	uint32_t generation = 0;
	Vector<uint32_t> sizes;
};

String part_path(const String &p_path, uint32_t p_generation, int p_index) {
	// The extension stays, so the export filter `*.msdfcache` takes the parts too.
	return vformat("%s.%s-%d.%s", p_path.get_basename(), String::num_uint64(p_generation, 16), p_index, EXTENSION);
}

// Magic, size of the payload when unpacked and the key (to catch a name that two keys share), which both layouts start with.
bool read_header(const Ref<FileAccess> &p_file, uint32_t &r_magic, uint32_t &r_raw, String &r_key) {
	r_magic = p_file->get_32();
	if (r_magic != FILE_MAGIC && r_magic != PARTS_MAGIC) {
		return false;
	}
	r_raw = p_file->get_32();
	const uint32_t key_len = p_file->get_32();
	if (r_raw == 0 || r_raw > MAX_RAW_BYTES || key_len > 4096) {
		return false;
	}
	CharString key;
	key.resize_uninitialized(key_len + 1);
	if (p_file->get_buffer((uint8_t *)key.ptrw(), key_len) != key_len) {
		return false;
	}
	key[key_len] = 0;
	r_key = String::utf8(key.get_data());
	return true;
}

// The rest of a split file, after its header.
bool read_part_list(const Ref<FileAccess> &p_file, PartList &r_list) {
	r_list.generation = p_file->get_32();
	const uint32_t count = p_file->get_32();
	if (count == 0 || count > MAX_PARTS || p_file->get_length() - p_file->get_position() != uint64_t(count) * 4) {
		return false;
	}
	for (uint32_t i = 0; i < count; i++) {
		r_list.sizes.push_back(p_file->get_32());
	}
	return true;
}

// The part files the file at p_path lists (none for a single file, a damaged one or no file), and the bytes of the whole set.
int64_t file_set(const String &p_path, Vector<String> &r_parts) {
	Ref<FileAccess> fa = FileAccess::open(p_path, FileAccess::READ);
	if (fa.is_null()) {
		return 0;
	}
	int64_t total = (int64_t)fa->get_length();
	uint32_t magic = 0;
	uint32_t raw = 0;
	String key;
	PartList list;
	if (total >= 16 && read_header(fa, magic, raw, key) && magic == PARTS_MAGIC && read_part_list(fa, list)) {
		for (int i = 0; i < list.sizes.size(); i++) {
			const String part = part_path(p_path, list.generation, i);
			if (FileAccess::exists(part)) {
				r_parts.push_back(part);
				total += list.sizes[i];
			}
		}
	}
	return total;
}

// Files of other builds (the prefix is part of the name), writes that were never finished, and the folder's size.
int64_t prune_other_builds(const String &p_dir) {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return 0;
	}
	const String keep = engine_prefix() + "-";
	int64_t total = 0;
	LocalVector<String> doomed;
	LocalVector<String> parts; // part files of this build
	HashSet<String> listed; // and those a file lists
	da->list_dir_begin();
	for (String f = da->get_next(); !f.is_empty(); f = da->get_next()) {
		if (!da->current_is_dir() && f.ends_with(String(".") + EXTENSION + TEMP_SUFFIX)) {
			doomed.push_back(f); // a write that a closed tab or game never finished
			continue;
		}
		if (da->current_is_dir() || f.get_extension() != EXTENSION) {
			continue;
		}
		if (!f.begins_with(keep)) {
			doomed.push_back(f);
		} else if (!f.get_basename().get_extension().is_empty()) {
			parts.push_back(f);
		} else {
			Vector<String> set;
			total += file_set(p_dir.path_join(f), set);
			for (const String &part : set) {
				listed.insert(part.get_file());
			}
		}
	}
	da->list_dir_end();
	for (const String &f : parts) {
		if (!listed.has(f)) {
			doomed.push_back(f);
		}
	}
	for (const String &f : doomed) {
		da->remove(f);
	}
	return total;
}

// File: the header (see read_header()), then the payload packed with zstd; or, split, the list of the parts that hold it.
bool read_file(const String &p_path, const String &p_key, PackedByteArray &r_payload, int64_t &r_file_bytes) {
	Ref<FileAccess> fa = FileAccess::open(p_path, FileAccess::READ);
	if (fa.is_null()) {
		return false;
	}
	r_file_bytes = (int64_t)fa->get_length();
	if (r_file_bytes < 16 || r_file_bytes > MAX_RAW_BYTES) {
		return false;
	}
	uint32_t magic = 0;
	uint32_t raw = 0;
	String key;
	if (!read_header(fa, magic, raw, key) || key != p_key) {
		return false;
	}
	Vector<uint8_t> src;
	if (magic == FILE_MAGIC) {
		const int64_t packed = r_file_bytes - (int64_t)fa->get_position();
		if (packed <= 0) {
			return false;
		}
		src.resize(packed);
		if (fa->get_buffer(src.ptrw(), packed) != (uint64_t)packed) {
			return false;
		}
	} else {
		PartList list;
		if (!read_part_list(fa, list)) {
			return false;
		}
		for (int i = 0; i < list.sizes.size(); i++) {
			// A part that is missing or short (a write or a browser sync cut off) spoils the whole set.
			Ref<FileAccess> part = FileAccess::open(part_path(p_path, list.generation, i), FileAccess::READ);
			const int64_t size = list.sizes[i];
			if (part.is_null() || size <= 0 || (int64_t)part->get_length() != size || src.size() + size > MAX_RAW_BYTES) {
				return false;
			}
			const int64_t at = src.size();
			src.resize(at + size);
			if (part->get_buffer(src.ptrw() + at, size) != (uint64_t)size) {
				return false;
			}
			r_file_bytes += size;
		}
	}
	r_payload.resize(raw);
	return Compression::decompress(r_payload.ptrw(), raw, src.ptr(), src.size(), Compression::MODE_ZSTD) == (int)raw;
}

// The header (see read_header()); the packed chunks, or the list of parts, follow it.
Vector<uint8_t> file_header(uint32_t p_magic, const String &p_key, int64_t p_raw_size) {
	const CharString key = p_key.utf8();
	Vector<uint8_t> out;
	out.resize(12 + (int64_t)key.length());
	uint8_t *w = out.ptrw();
	encode_uint32(p_magic, w);
	encode_uint32((uint32_t)p_raw_size, w + 4);
	encode_uint32((uint32_t)key.length(), w + 8);
	memcpy(w + 12, key.get_data(), key.length());
	return out;
}

void remove_parts(const Write &p_write) {
	for (int i = 0; i < p_write.part_sizes.size(); i++) {
		DirAccess::remove_absolute(part_path(p_write.path, p_write.generation, i));
	}
}

// Task 927. The buffered bytes become a part file of their own, written and closed at once, so the browser's sync never sees
// half of one. False if it could not be stored or the folder is full.
bool store_part(Write &r_write) {
	const State &s = state();
	const int64_t size = r_write.buffer.size();
	if (s.dir_bytes - r_write.old_bytes + r_write.stored + size > s.max_dir_bytes) {
		return false;
	}
	const String path = part_path(r_write.path, r_write.generation, r_write.part_sizes.size());
	r_write.part_sizes.push_back((uint32_t)size); // (listed before it is made, so a failure removes it too)
	Ref<FileAccess> fa = FileAccess::open(path, FileAccess::WRITE);
	if (fa.is_null() || !fa->store_buffer(r_write.buffer.ptr(), size)) {
		return false;
	}
	r_write.stored += size;
	r_write.waited = 0;
	r_write.buffer.clear();
	return true;
}

// The payload is packed: what is left of a split file goes into its last part, and the file under the temporary name becomes
// the list of parts; a file that never filled a part is written whole, as an unsplit one.
bool store_tail(Write &r_write) {
	const bool split = !r_write.part_sizes.is_empty();
	if (split && !r_write.buffer.is_empty() && !store_part(r_write)) {
		return false;
	}
	r_write.out = FileAccess::open(r_write.path + TEMP_SUFFIX, FileAccess::WRITE);
	if (r_write.out.is_null()) {
		return false;
	}
	const Vector<uint8_t> header = file_header(split ? PARTS_MAGIC : FILE_MAGIC, r_write.key, r_write.size);
	bool ok = r_write.out->store_buffer(header.ptr(), header.size());
	if (!split) {
		return ok && r_write.out->store_buffer(r_write.buffer.ptr(), r_write.buffer.size());
	}
	ok = ok && r_write.out->store_32(r_write.generation) && r_write.out->store_32((uint32_t)r_write.part_sizes.size());
	for (const uint32_t size : r_write.part_sizes) {
		ok = ok && r_write.out->store_32(size);
	}
	return ok;
}

bool sync_pending() {
	const State &s = state();
	return s.sync_pending_override >= 0 ? s.sync_pending_override == 1 : OS::get_singleton()->is_userfs_sync_pending();
}

// Adds the next chunk of the write's payload to its file, packed. False if it could not be packed or stored.
bool pack_chunk(Write &r_write) {
	const int64_t n = MIN(GlyphCache::CHUNK_BYTES, r_write.size - r_write.taken);
	r_write.chunk.resize(n);
	uint8_t *chunk = r_write.chunk.ptrw();
	for (int64_t got = 0; got < n;) {
		const PackedByteArray &part = r_write.parts[r_write.part];
		const int64_t take = MIN(n - got, part.size() - r_write.part_at);
		memcpy(chunk + got, part.ptr() + r_write.part_at, take);
		got += take;
		r_write.part_at += take;
		if (r_write.part_at == part.size()) {
			r_write.part++;
			r_write.part_at = 0;
		}
	}
	r_write.packed.resize(Compression::get_max_compressed_buffer_size(n, Compression::MODE_ZSTD));
	const int64_t packed = Compression::compress(r_write.packed.ptrw(), chunk, n, Compression::MODE_ZSTD);
	if (packed <= 0) {
		return false;
	}
	if (r_write.part_bytes <= 0) {
		if (!r_write.out->store_buffer(r_write.packed.ptr(), packed)) {
			return false;
		}
	} else {
		const int64_t at = r_write.buffer.size();
		r_write.buffer.resize(at + packed);
		memcpy(r_write.buffer.ptrw() + at, r_write.packed.ptr(), packed);
	}
	r_write.taken += n;
	state().stats.raw_bytes_packed += n;
	return true;
}

// The entry whose glyphs the next file is made of, taken as they are now. False when nothing is left to write.
bool start_write() {
	State &s = state();
	TextServer *ts = text_server();
	const String dir = GlyphCache::get_dir();
	if (!ts || dir.is_empty()) {
		return false;
	}
	while (s.cursor < s.entries.size()) {
		Entry &e = s.entries[s.cursor];
		Ref<FontFile> font = Object::cast_to<FontFile>(ObjectDB::get_instance(e.font));
		if (font.is_null()) {
			s.entries.remove_at_unordered(s.cursor);
			continue;
		}
		s.cursor++;
		if (!e.writable || e.cache >= font->get_cache_count()) {
			continue;
		}
		const RID rid = variation_rid(font, e.cache);
		const int64_t n = ts->call(SNAME("msdf_cache_glyph_count"), rid);
		if (n <= e.known_glyphs) {
			continue;
		}
		const Array parts = ts->call(SNAME("msdf_cache_export"), rid);
		if (parts.is_empty()) {
			continue;
		}
		if (!s.pruned) {
			s.pruned = true;
			DirAccess::make_dir_recursive_absolute(dir);
			s.dir_bytes = prune_other_builds(dir);
		}
		s.write = Write();
		s.write.part_bytes = s.part_bytes_override >= 0 ? s.part_bytes_override : (OS::get_singleton()->has_feature("web") ? GlyphCache::PART_BYTES : 0);
		if (s.write.part_bytes <= 0) {
			s.write.out = FileAccess::open(e.path + TEMP_SUFFIX, FileAccess::WRITE);
			if (s.write.out.is_null()) {
				e.writable = false; // (a read-only res:// of an export, a browser without storage: stop trying)
				continue;
			}
		}
		s.write.generation = uint32_t(OS::get_singleton()->get_ticks_usec()) ^ uint32_t(uint64_t(OS::get_singleton()->get_unix_time() * 1000.0));
		s.write.old_bytes = file_set(e.path, s.write.old_parts);
		s.write.active = true;
		s.write.font = e.font;
		s.write.path = e.path;
		s.write.key = e.key;
		s.write.glyphs = n;
		for (const Variant &v : parts) {
			const PackedByteArray part = v;
			s.write.size += part.size();
			s.write.parts.push_back(part);
		}
		if (s.write.out.is_valid()) {
			const Vector<uint8_t> header = file_header(FILE_MAGIC, e.key, s.write.size);
			s.write.out->store_buffer(header.ptr(), header.size()); // (a failure shows again at the first chunk)
		}
		return true;
	}
	s.cursor = 0; // the round is over
	return false;
}

// Gives the finished file its name in the folder.
void finish_write(bool p_packed) {
	State &s = state();
	Write write = s.write;
	s.write = Write();
	const int64_t bytes = write.stored + (write.out.is_valid() ? (int64_t)write.out->get_position() : 0);
	write.out.unref(); // closed
	const int64_t old_bytes = write.old_bytes;
	// A file that would not fit leaves the folder as it is, and nothing more is added for this face.
	const String temp = write.path + TEMP_SUFFIX;
	const bool stored = p_packed && s.dir_bytes - old_bytes + bytes <= s.max_dir_bytes && DirAccess::rename_absolute(temp, write.path) == OK;
	if (!stored) {
		DirAccess::remove_absolute(temp);
		remove_parts(write);
	} else {
		// The set the new file replaced. Nothing lists it now.
		for (const String &part : write.old_parts) {
			DirAccess::remove_absolute(part);
		}
	}
	for (Entry &e : s.entries) {
		if (e.font == write.font && e.path == write.path) {
			if (stored) {
				e.known_glyphs = write.glyphs;
			} else {
				e.writable = false; // (a full folder, a read-only res:// of an export, a browser without storage: stop trying)
			}
		}
	}
	if (stored) {
		s.dir_bytes += bytes - old_bytes;
		s.stats.files_written++;
		s.stats.bytes_written += bytes;
		s.wrote = true;
		print_verbose(vformat("html_ui: %d MSDF glyphs kept in %s (%d bytes).", write.glyphs, write.path, bytes));
	}
}

} // namespace

String GlyphCache::get_dir() {
	const State &s = state();
	if (s.use_override) {
		return s.dir_override;
	}
	return String(GLOBAL_GET("html_ui/text/glyph_cache_folder")).strip_edges();
}

bool GlyphCache::is_enabled() {
	const State &s = state();
	return s.use_override ? !s.dir_override.is_empty() : !String(GLOBAL_GET("html_ui/text/glyph_cache_folder")).is_empty();
}

void GlyphCache::set_max_dir_bytes_override(int64_t p_bytes) {
	state().max_dir_bytes = p_bytes < 0 ? MAX_DIR_BYTES : p_bytes;
}

void GlyphCache::set_part_bytes_override(int64_t p_bytes) {
	state().part_bytes_override = p_bytes;
}

void GlyphCache::set_sync_pending_override(int p_pending) {
	state().sync_pending_override = p_pending;
}

void GlyphCache::set_dir_override(const String &p_dir, bool p_use) {
	State &s = state();
	s.dir_override = p_dir;
	s.use_override = p_use;
	stop_stepping();
	if (s.write.active) {
		s.write.out.unref();
		DirAccess::remove_absolute(s.write.path + TEMP_SUFFIX);
		remove_parts(s.write);
	}
	s.write = Write();
	s.cursor = 0;
	// A folder of another test or run: what was attached belongs to the one before.
	s.seen.clear();
	s.entries.clear();
	s.pruned = false;
}

GlyphCache::Stats GlyphCache::get_stats() {
	return state().stats;
}

void GlyphCache::reset_stats() {
	state().stats = Stats();
}

void GlyphCache::attach(const Ref<FontFile> &p_font) {
	if (p_font.is_null()) {
		return;
	}
	State &s = state();
	const int count = p_font->get_cache_count();
	int &seen = s.seen[p_font->get_instance_id()];
	if (seen >= count) {
		return;
	}
	const int from = seen;
	seen = count;
	if (!p_font->is_multichannel_signed_distance_field()) {
		return;
	}
	const String dir = get_dir();
	TextServer *ts = dir.is_empty() ? nullptr : text_server();
	if (!ts) {
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	for (int i = from; i < count; i++) {
		const RID rid = variation_rid(p_font, i);
		const String key = ts->call(SNAME("msdf_cache_key"), rid);
		if (key.is_empty()) {
			continue;
		}
		// Variations that differ in their spacing alone share their glyphs, and so a file.
		bool shared = false;
		for (const Entry &known : s.entries) {
			shared = shared || (known.font == p_font->get_instance_id() && known.key == key);
		}
		if (shared) {
			continue;
		}
		Entry e;
		e.font = p_font->get_instance_id();
		e.cache = i;
		e.key = key;
		e.path = dir.path_join(engine_prefix() + "-" + key.md5_text() + "." + EXTENSION);
		if (FileAccess::exists(e.path)) {
			PackedByteArray payload;
			int64_t file_bytes = 0;
			bool restored = false;
			if (ts->call(SNAME("msdf_cache_glyph_count"), rid).operator int64_t() == 0 && read_file(e.path, key, payload, file_bytes)) {
				const int64_t n = ts->call(SNAME("msdf_cache_import"), rid, payload);
				if (n > 0) {
					e.known_glyphs = n;
					s.stats.caches_restored++;
					s.stats.glyphs_restored += n;
					s.stats.bytes_read += file_bytes;
					restored = true;
					print_verbose(vformat("html_ui: %d MSDF glyphs put back from %s (%d bytes).", n, e.path, file_bytes));
				}
			}
			if (!restored) {
				// A file we could not use (damaged, made for another key) is made again from what this run draws, unless this font
				// has glyphs of its own already, when the file may be a good one that it cannot take.
				s.stats.files_rejected++;
				e.writable = ts->call(SNAME("msdf_cache_glyph_count"), rid).operator int64_t() == 0;
			}
		}
		s.entries.push_back(e);
	}
	s.stats.restore_usec += OS::get_singleton()->get_ticks_usec() - t0;
}

void GlyphCache::note_drawn() {
	State &s = state();
	if (s.timer_armed || s.stepping || s.entries.is_empty()) {
		return;
	}
	arm_timer(WRITE_DELAY_SEC);
}

bool GlyphCache::step(uint64_t p_budget_usec) {
	State &s = state();
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	bool more = true;
	if (!s.write.active) {
		// Taking a face's glyphs out of the text server is a step of its own: they must all be of one moment.
		more = start_write();
	} else if (s.write.part_bytes > 0 && p_budget_usec != UINT64_MAX && s.write.waited < MAX_SYNC_WAIT_STEPS && sync_pending()) {
		// Task 927. A file written now would go into the same browser task as the one being synced. flush() does not wait.
		s.write.waited++;
	} else {
		bool packed = true;
		bool part_stored = false;
		do {
			packed = pack_chunk(s.write);
			if (packed && s.write.part_bytes > 0 && s.write.buffer.size() >= s.write.part_bytes && s.write.taken < s.write.size) {
				packed = store_part(s.write);
				part_stored = true; // one part file a step, so that each has a sync of its own
			}
		} while (packed && !part_stored && s.write.taken < s.write.size && OS::get_singleton()->get_ticks_usec() - t0 < p_budget_usec);
		if (packed && s.write.taken == s.write.size && s.write.part_bytes > 0) {
			packed = store_tail(s.write);
		}
		if (!packed || s.write.taken == s.write.size) {
			finish_write(packed);
		}
	}
	s.stats.steps++;
	s.stats.save_usec += OS::get_singleton()->get_ticks_usec() - t0;
	return more;
}

void GlyphCache::stop_stepping() {
	State &s = state();
	SceneTree *tree = SceneTree::get_singleton();
	if (s.stepping && tree) {
		tree->disconnect(SNAME("process_frame"), callable_mp_static(&GlyphCache::next_step));
	}
	s.stepping = false;
}

void GlyphCache::next_step() {
	State &s = state();
	if (step(STEP_BUDGET_USEC)) {
		return;
	}
	stop_stepping();
	// Looked at again for as long as there are fonts to keep, less often when nothing was new.
	if (!s.entries.is_empty()) {
		arm_timer(s.wrote ? WRITE_DELAY_SEC : IDLE_DELAY_SEC);
	}
}

void GlyphCache::write_in_pieces() {
	State &s = state();
	s.timer_armed = false;
	SceneTree *tree = SceneTree::get_singleton();
	if (s.stepping || !tree) {
		return;
	}
	s.cursor = 0;
	s.wrote = false;
	s.stepping = true;
	tree->connect(SNAME("process_frame"), callable_mp_static(&GlyphCache::next_step));
	next_step();
}

void GlyphCache::flush() {
	State &s = state();
	stop_stepping();
	// What is half written first, then every face from the start.
	s.wrote = false;
	while (s.write.active) {
		step(UINT64_MAX);
	}
	s.cursor = 0;
	while (step(UINT64_MAX)) {
	}
	if (!s.entries.is_empty()) {
		arm_timer(s.wrote ? WRITE_DELAY_SEC : IDLE_DELAY_SEC);
	}
}

void GlyphCache::release_all() {
	flush();
	State &s = state();
	s.seen.clear();
	s.entries.clear();
}

} // namespace HtmlUI
