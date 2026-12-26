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

#include "../layout/font_stats.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "scene/resources/font.h"

namespace HtmlUI {

namespace {

// The font files that views read themselves (a sandboxed page's faces, and any file the resource loader does not know), by path: the
// next view of a page that names the same file takes the FontFile that was read instead of reading it again. Weak: a font nobody holds is
// gone, and an entry for it is dropped when found out. The file's modification time and length tell a file that changed since.
// A sandbox cannot reach a file through this that its own gate did not allow: add() is only called for a path the view's gate passed.
// (Task 708, TXT-12: 100 sandboxed views of one page held 100 copies of the file, each with its own face and glyph atlases.)
struct SharedFont {
	ObjectID font;
	uint32_t system_fonts = 0; // FontResolver::get_system_fonts_serial() when it was read: a face a page's text was set up for with the system fonts off is not reused after they are on
	uint64_t modified = 0;
	int64_t length = -1;
};

HashMap<String, SharedFont> &shared_fonts() {
	static HashMap<String, SharedFont> *c = memnew((HashMap<String, SharedFont>));
	return *c;
}

int64_t file_length(const String &p_path) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ);
	return f.is_valid() ? (int64_t)f->get_length() : -1;
}

Ref<FontFile> shared_font(const String &p_path) {
	HashMap<String, SharedFont>::Iterator it = shared_fonts().find(p_path);
	if (!it) {
		return Ref<FontFile>();
	}
	Ref<FontFile> font = Object::cast_to<FontFile>(ObjectDB::get_instance(it->value.font));
	if (font.is_null() || it->value.system_fonts != FontResolver::get_system_fonts_serial() || FileAccess::get_modified_time(p_path) != it->value.modified || file_length(p_path) != it->value.length) {
		shared_fonts().remove(it);
		return Ref<FontFile>();
	}
	return font;
}

void share_font(const String &p_path, const Ref<Font> &p_font) {
	const Ref<FontFile> file = p_font;
	if (file.is_null()) {
		return;
	}
	HashMap<String, SharedFont> &all = shared_fonts();
	if (all.size() >= 64) {
		LocalVector<String> gone;
		for (const KeyValue<String, SharedFont> &kv : all) {
			if (!ObjectDB::get_instance(kv.value.font)) {
				gone.push_back(kv.key);
			}
		}
		for (const String &path : gone) {
			all.erase(path);
		}
	}
	SharedFont entry;
	entry.font = file->get_instance_id();
	entry.system_fonts = FontResolver::get_system_fonts_serial();
	entry.modified = FileAccess::get_modified_time(p_path);
	entry.length = file_length(p_path);
	all[p_path] = entry;
}

} // namespace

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
				return OPTIONAL_DISPLAY;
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
		case OPTIONAL_DISPLAY:
			return BLOCK_SHORT;
		default:
			return BLOCK_LONG;
	}
}

bool FontDisplay::swaps_in(Display p_display, double p_seconds) {
	switch (p_display) {
		case FALLBACK:
			return p_seconds <= SWAP_LIMIT;
		case OPTIONAL_DISPLAY:
			return p_seconds <= BLOCK_SHORT; // it is only ever used if it was there by the end of the block period
		default:
			return true;
	}
}

double FontDisplay::get_load_delay() const {
	if (load_delay >= 0.0) {
		return load_delay;
	}
	return ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/debug/font_load_delay") ? (double)GLOBAL_GET("html_ui/debug/font_load_delay") / 1000.0 : 0.0;
}

static bool first_layout_waits_forced = false;

bool FontDisplay::first_layout_waits() {
	if (first_layout_waits_forced) {
		return true;
	}
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	// Asked once: every view asks at its first layout, and counting the processors is a system call (task 998).
	static const int processors = OS::get_singleton()->get_processor_count();
	return !pool || pool->get_thread_count() == 0 || processors < 2;
}

void FontDisplay::set_first_layout_waits(bool p_forced) {
	first_layout_waits_forced = p_forced;
}

void FontDisplay::_release(Pending &p) {
	if (p.job) {
		if (p.task >= 0) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(p.task); // (the job's memory is read by the task)
			p.task = -1;
		}
		memdelete(p.job);
		p.job = nullptr;
	}
}

void FontDisplay::begin() {
	for (Pending &p : pending) {
		if (p.blocked) {
			FontResolver::block_family(p.family, false);
		}
		_release(p);
	}
	pending.clear();
	elapsed = 0.0;
}

bool FontDisplay::has_unfinished() const {
	for (const Pending &p : pending) {
		if (!p.done) {
			return true;
		}
	}
	return false;
}

bool FontDisplay::is_loading() const {
	for (const Pending &p : pending) {
		if (p.arrival < 0.0 && !p.done) {
			return true;
		}
	}
	return false;
}

// FontFile::load_dynamic_font() says OK for a file that is not there and leaves the font empty: no data is a failure.
static Error load_font_file(const Ref<FontFile> &p_font, const String &p_path) {
	const Error error = p_font->load_dynamic_font(p_path);
	font_work_counters().font_files_read.increment();
	font_work_counters().font_file_bytes_read.add((int64_t)p_font->get_data().size());
	return error == OK && p_font->get_data().is_empty() ? ERR_FILE_CANT_READ : error;
}

void FontDisplay::_start(Pending &p) {
	if (!p.plain && ResourceLoader::exists(p.path)) {
		// An imported font (.fontdata) in an export, the import of a source file in a project: the resource loader's own threads.
		if (ResourceLoader::load_threaded_request(p.path, "FontFile", true) == OK) {
			p.as_resource = true;
			return;
		}
	}
	Job *job = memnew(Job);
	job->path = p.path;
	p.job = job;
	if (!WorkerThreadPool::get_singleton() || OS::get_singleton()->get_processor_count() < 2 || !WorkerThreadPool::get_singleton()->get_thread_count()) {
		Ref<FontFile> font;
		font.instantiate();
		job->error = load_font_file(font, job->path);
		job->font = font;
		return;
	}
	p.task = WorkerThreadPool::get_singleton()->add_native_task([](void *p_job) {
		Job *j = static_cast<Job *>(p_job);
		Ref<FontFile> font;
		font.instantiate();
		j->error = load_font_file(font, j->path);
		j->font = font;
	},
			job, false, "HtmlView @font-face");
}

bool FontDisplay::_poll(Pending &p, bool p_wait) {
	if (p.font.is_valid()) {
		return true;
	}
	if (p.as_resource) {
		if (!p_wait && ResourceLoader::load_threaded_get_status(p.path) == ResourceLoader::THREAD_LOAD_IN_PROGRESS) {
			return false;
		}
		Ref<Resource> r = ResourceLoader::load_threaded_get(p.path);
		p.font = r;
		p.as_resource = false;
		if (p.font.is_null()) {
			// (not a font the importer made: read the file as it is, on this thread; this only happens for a file with a wrong extension)
			Ref<FontFile> font;
			font.instantiate();
			if (load_font_file(font, p.path) == OK) {
				p.font = font;
			}
		}
		return true;
	}
	if (p.job) {
		if (p.task >= 0) {
			if (!p_wait && !WorkerThreadPool::get_singleton()->is_task_completed(p.task)) {
				return false;
			}
			WorkerThreadPool::get_singleton()->wait_for_task_completion(p.task);
			p.task = -1;
		}
		if (p.job->error == OK) {
			p.font = p.job->font;
			p.from_file = p.font.is_valid();
		}
		memdelete(p.job);
		p.job = nullptr;
		return true;
	}
	return true;
}

void FontDisplay::add(const String &p_family, int p_weight, FontStyle p_style, const String &p_path, const Vector<Vector2i> &p_ranges, Display p_display, const String &p_sheet, int p_line, bool p_plain) {
	const double delay = get_load_delay();
	HashMap<String, Ref<Font>>::Iterator known = loaded.find(p_path);
	if (known && delay <= 0.0) {
		FontResolver::register_font_face(p_family, p_weight, p_style, known->value, p_ranges);
		return;
	}
	if (!known && !p_plain && delay <= 0.0) {
		// Another view (or the game) holds it already: there is nothing to wait for, and its text is not hidden meanwhile.
		const Ref<Font> held = ResourceCache::get_ref(p_path);
		if (held.is_valid()) {
			loaded[p_path] = held;
			FontResolver::register_font_face(p_family, p_weight, p_style, held, p_ranges);
			return;
		}
	}
	if (!known && delay <= 0.0) {
		// Another view read this file already (a font nobody else holds, as a sandboxed page's: the resource cache does not know it).
		const Ref<FontFile> shared = shared_font(p_path);
		if (shared.is_valid()) {
			loaded[p_path] = shared;
			FontResolver::register_font_face(p_family, p_weight, p_style, shared, p_ranges);
			return;
		}
	}
	Pending p;
	p.family = p_family;
	p.path = p_path;
	p.weight = p_weight;
	p.style = p_style;
	p.ranges = p_ranges;
	p.display = p_display;
	p.sheet = p_sheet;
	p.line = p_line;
	p.plain = p_plain;
	p.delay = delay;
	if (known) {
		p.font = known->value;
		p.arrival = 0.0;
	} else {
		_start(p);
	}
	if (block_period(p_display) > 0.0) {
		p.blocked = true;
		FontResolver::block_family(p_family, true);
	}
	pending.push_back(p);
}

void FontDisplay::wait_all() {
	for (Pending &p : pending) {
		if (!p.done && p.arrival < 0.0) {
			_poll(p, true);
		}
	}
}

bool FontDisplay::tick(double p_delta, Vector<String> *r_families) {
	if (pending.is_empty()) {
		return false;
	}
	elapsed += p_delta;
	bool changed = false;
	const auto touch = [&](const String &p_family) {
		changed = true;
		if (r_families) {
			const String lower = p_family.to_lower();
			if (!r_families->has(lower)) {
				r_families->push_back(lower);
			}
		}
	};
	for (Pending &p : pending) {
		if (p.done) {
			continue;
		}
		// With a debug delay the font arrives when the delay says (the clock is the test's, not the thread's): at that time the load is
		// waited for, which is only a read of a file that has been on its way all the while.
		if (p.arrival < 0.0) {
			const bool timed = p.delay > 0.0;
			if (timed ? (elapsed >= p.delay && _poll(p, true)) : _poll(p, false)) {
				p.arrival = timed ? p.delay : elapsed;
				if (p.font.is_valid()) {
					loaded[p.path] = p.font;
					if (p.from_file) {
						share_font(p.path, p.font);
					}
				} else {
					const String text = vformat("@font-face '%s': could not load '%s'.", p.family, p.path);
					failures.push_back({ text, p.sheet, p.line });
				}
			}
		}
		// The block period ends when it runs out or the font arrives, whichever is first (with a delay the arrival is known).
		const bool known = p.arrival >= 0.0;
		const double expected = known ? p.arrival : (p.delay > 0.0 ? p.delay : -1.0);
		const double block_end = expected >= 0.0 ? MIN(block_period(p.display), expected) : block_period(p.display);
		if (p.blocked && elapsed >= block_end) {
			FontResolver::block_family(p.family, false);
			p.blocked = false;
			touch(p.family);
		}
		if (known && elapsed >= p.arrival) {
			p.done = true;
			if (p.font.is_valid() && swaps_in(p.display, p.arrival)) {
				FontResolver::register_font_face(p.family, p.weight, p.style, p.font, p.ranges);
				touch(p.family);
			} else if (p.font.is_null()) {
				touch(p.family); // (the block period of a face that failed is over)
			}
		}
	}
	// What is done is let go of: the loop above skipped it every frame for the life of the view, and it kept the face, its ranges and its names.
	uint32_t kept = 0;
	for (uint32_t i = 0; i < pending.size(); i++) {
		if (!pending[i].done) {
			if (kept != i) {
				pending[kept] = std::move(pending[i]);
			}
			kept++;
		}
	}
	pending.resize(kept);
	return changed;
}

} // namespace HtmlUI
