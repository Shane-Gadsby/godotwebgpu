/**************************************************************************/
/*  css_style_sheet.cpp                                                   */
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

#include "css_style_sheet.h"

#include "../style/style_engine.h"

#include "core/object/class_db.h"
#include "core/templates/safe_refcount.h"

static SafeNumeric<uint64_t> sheet_revision_counter;

// The parses that sheets can share, by the text and the caps it was parsed under. The pointers are weak: the last sheet that lets a
// parse go takes it out (Parsed::~Parsed()).
struct SharedParse {
	void *parsed = nullptr;
	const String *source = nullptr;
	int max_bytes = 0;
	int max_complexity = 0;
	int max_rules = 0;
};
static Mutex shared_parse_mutex;
static HashMap<uint32_t, LocalVector<SharedParse>> shared_parses;

CssStyleSheet::Parsed::~Parsed() {
	if (shared) {
		MutexLock lock(shared_parse_mutex);
		LocalVector<SharedParse> *list = shared_parses.getptr(shared_hash);
		for (uint32_t i = 0; list && i < list->size(); i++) {
			if ((*list)[i].parsed == this) {
				list->remove_at_unordered(i);
				break;
			}
		}
		if (list && list->is_empty()) {
			shared_parses.erase(shared_hash);
		}
	}
	HtmlUI::StyleEngine::forget_sheet_expansions(&data);
}

CssStyleSheet::~CssStyleSheet() {
}

static SafeNumeric<uint64_t> sheet_parse_counter;

uint64_t CssStyleSheet::get_parse_count_for_test() {
	return sheet_parse_counter.get();
}

// A copy of the parse (the rules are shared until one is written, which nothing does) that only this sheet reads.
Ref<CssStyleSheet::Parsed> CssStyleSheet::_own_parse() const {
	Ref<Parsed> own;
	own.instantiate();
	own->data = parsed->data;
	own->data.shared_text = false;
	own->data.revision = sheet_revision_counter.increment();
	return own;
}

void CssStyleSheet::unshare() {
	if (data_valid && parsed->shared) {
		retired = parsed;
		parsed = _own_parse();
	}
}

void CssStyleSheet::_parse() const {
	const String path = get_path();
	// Shared: a first parse of a text a view made a sheet of. A file that is a resource is shared by the ResourceLoader, and a sheet
	// that is parsed again keeps the rules it replaces, which are its own.
	const bool share = has_limits && !data_valid && parsed.is_null() && path.is_empty();
	uint32_t hash = 0;
	if (share) {
		hash = source.hash();
		MutexLock lock(shared_parse_mutex);
		const LocalVector<SharedParse> *list = shared_parses.getptr(hash);
		for (uint32_t i = 0; list && i < list->size(); i++) {
			const SharedParse &e = (*list)[i];
			if (e.max_bytes == limits.max_stylesheet_bytes && e.max_complexity == limits.max_selector_complexity && e.max_rules == limits.max_style_rules && *e.source == source) {
				parsed = Ref<Parsed>(static_cast<Parsed *>(e.parsed)); // (null when that parse is being freed)
				if (parsed.is_valid()) {
					const_cast<CssStyleSheet *>(this)->source = parsed->data.source; // one copy of the text
					data_valid = true;
					return;
				}
			}
		}
	}
	sheet_parse_counter.increment();
	// The rules of a parsed sheet that is parsed again stay for one generation: the views that use it compare them with the new ones.
	Ref<HtmlUI::CssPreviousSheet> previous;
	if (data_valid && keep_previous) {
		previous.instantiate();
		*previous->data = parsed->data; // (the vectors are shared, not copied)
		previous->data->previous.unref();
		previous->data->shared_text = false;
	}
	if (parsed.is_null() || parsed->shared) {
		if (parsed.is_valid()) {
			const_cast<CssStyleSheet *>(this)->retired = parsed;
		}
		parsed.instantiate();
	}
	HtmlUI::CssStyleSheetData &data = parsed->data;
	data = HtmlUI::CssStyleSheetData();
	data.previous = previous;
	data.revision = sheet_revision_counter.increment();
	data.source = source;
	data.shared_text = share;
	HtmlUI::css_parse_stylesheet(source, data, has_limits ? &limits : nullptr);
	data.source_path = path;
	data_valid = true;
	if (share) {
		parsed->shared = true;
		parsed->shared_hash = hash;
		MutexLock lock(shared_parse_mutex);
		SharedParse e;
		e.parsed = parsed.ptr();
		e.source = &data.source;
		e.max_bytes = limits.max_stylesheet_bytes;
		e.max_complexity = limits.max_selector_complexity;
		e.max_rules = limits.max_style_rules;
		shared_parses[hash].push_back(e);
	}
}

void CssStyleSheet::set_limits(const HtmlUI::Limits &p_limits) {
	has_limits = true;
	limits = p_limits;
	data_valid = false;
}

void CssStyleSheet::set_source(const String &p_source) {
	if (source == p_source && data_valid) {
		return;
	}
	source = p_source;
	_parse();
	emit_changed();
}

const HtmlUI::CssStyleSheetData &CssStyleSheet::get_data() const {
	if (!data_valid) {
		_parse();
	}
	if (parsed->data.source_path != get_path()) {
		if (parsed->shared) {
			const_cast<CssStyleSheet *>(this)->retired = parsed; // This sheet was given a path: it needs a parse of its own.
			parsed = _own_parse();
		}
		parsed->data.source_path = get_path();
	}
	return parsed->data;
}

PackedStringArray CssStyleSheet::get_errors() const {
	PackedStringArray errors;
	for (const String &e : get_data().errors) {
		errors.push_back(e);
	}
	return errors;
}

void CssStyleSheet::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_source", "source"), &CssStyleSheet::set_source);
	ClassDB::bind_method(D_METHOD("get_source"), &CssStyleSheet::get_source);
	ClassDB::bind_method(D_METHOD("get_errors"), &CssStyleSheet::get_errors);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "source", PROPERTY_HINT_MULTILINE_TEXT), "set_source", "get_source");
}
