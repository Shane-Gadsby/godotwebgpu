/**************************************************************************/
/*  lang_navigation.cpp                                                   */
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

#include "lang_navigation.h"

#include "core/io/file_access.h"

namespace HtmlUI {

namespace {

bool navigable_kind(LangSymbolKind p_kind) {
	switch (p_kind) {
		case SYMBOL_CLASS:
		case SYMBOL_ID:
		case SYMBOL_CUSTOM_PROPERTY:
		case SYMBOL_KEYFRAMES:
		case SYMBOL_FONT_FAMILY:
		case SYMBOL_COMPONENT:
		case SYMBOL_HANDLER:
		case SYMBOL_MODEL:
		case SYMBOL_MEMBER:
		case SYMBOL_SLOT:
		case SYMBOL_PATH:
			return true;
		default:
			return false;
	}
}

LangPlace place_of(const Ref<LangDocument> &p_doc, const LangSymbol &p_symbol) {
	LangPlace place;
	place.file = p_doc->get_path();
	place.range = p_symbol.range;
	place.role = p_symbol.role;
	place.site = p_symbol.site;
	place.detail = p_symbol.detail;
	const LineIndex &lines = p_doc->get_lines();
	const LangPosition pos = lines.position_at(MAX(p_symbol.range.begin, 0));
	place.line = pos.line + 1;
	place.column = pos.column;
	place.end_column = pos.column + p_symbol.range.length();
	const int begin = lines.get_line_start(pos.line);
	const int end = lines.get_line_end(pos.line, p_doc->get_text());
	place.line_text = p_doc->get_text().substr(begin, end - begin);
	return place;
}

LangPlace place_of_location(const ProjectIndexSnapshot &p_snapshot, const LangSymbolLocation &p_location) {
	const Ref<LangDocument> doc = p_snapshot.get_document(p_location.file);
	LangPlace place;
	if (doc.is_valid()) {
		place = place_of(doc, p_location.symbol);
	} else {
		place.file = p_location.file;
		place.range = p_location.symbol.range;
		place.line = p_location.line;
		place.column = p_location.column - 1;
		place.role = p_location.symbol.role;
		place.site = p_location.symbol.site;
		place.detail = p_location.symbol.detail;
	}
	if (p_location.symbol.site == SITE_FILE) {
		place.whole_file = true;
		place.line = 1;
		place.column = 0;
		place.end_column = 0;
		place.line_text = String();
	}
	return place;
}

struct PlaceLess {
	bool operator()(const LangPlace &a, const LangPlace &b) const {
		if (a.file != b.file) {
			return a.file < b.file;
		}
		if (a.range.begin != b.range.begin) {
			return a.range.begin < b.range.begin;
		}
		return a.range.end < b.range.end;
	}
};

} // namespace

LangTarget lang_find_target(const LangDocument &p_doc, int p_offset) {
	LangTarget target;
	const LangSymbol *symbol = p_doc.get_symbol_at(p_offset);
	if (!symbol || !navigable_kind(symbol->kind) || symbol->name.is_empty()) {
		return target;
	}
	target.valid = true;
	target.symbol = *symbol;
	target.kind = symbol->kind == SYMBOL_MODEL ? SYMBOL_MEMBER : symbol->kind;
	target.name = symbol->name;
	target.path = p_doc.get_path();
	return target;
}

String lang_resolve_path(const String &p_document_path, const String &p_written) {
	String written = p_written.strip_edges();
	const int hash = written.find_char('#');
	if (hash >= 0) {
		written = written.substr(0, hash);
	}
	const int query = written.find_char('?');
	if (query >= 0) {
		written = written.substr(0, query);
	}
	if (written.is_empty() || written.begins_with("data:") || written.begins_with("uid://") || written.begins_with("/")) {
		return String();
	}
	if (written.contains("://") && !written.begins_with("res://") && !written.begins_with("user://")) {
		return String();
	}
	if (written.contains("://")) {
		return written.simplify_path();
	}
	return p_document_path.get_base_dir().path_join(written).simplify_path();
}

Vector<LangPlace> lang_find_declarations(const ProjectIndexSnapshot &p_snapshot, const LangTarget &p_target) {
	Vector<LangPlace> out;
	if (!p_target.valid) {
		return out;
	}
	if (p_target.kind == SYMBOL_PATH) {
		const String resolved = lang_resolve_path(p_target.path, p_target.name);
		if (!resolved.is_empty() && (p_snapshot.has_document(resolved) || FileAccess::exists(resolved))) {
			LangPlace place;
			place.file = resolved;
			place.whole_file = true;
			place.detail = resolved;
			place.role = ROLE_DECLARATION;
			out.push_back(place);
		}
		return out;
	}
	for (const LangSymbolLocation &loc : p_snapshot.find_declarations(p_target.kind, p_target.name)) {
		// The declaration the caret is on is where it already is.
		if (p_target.is_declaration() && loc.file == p_target.path && loc.symbol.range == p_target.symbol.range) {
			continue;
		}
		out.push_back(place_of_location(p_snapshot, loc));
	}
	out.sort_custom<PlaceLess>();
	return out;
}

Vector<LangPlace> lang_find_usages(const ProjectIndexSnapshot &p_snapshot, LangSymbolKind p_kind, const String &p_name) {
	Vector<LangPlace> out;
	for (const LangSymbolLocation &loc : p_snapshot.find_all(p_kind, p_name)) {
		out.push_back(place_of_location(p_snapshot, loc));
	}
	out.sort_custom<PlaceLess>();
	return out;
}

Vector<LangPlace> lang_find_path_usages(const ProjectIndexSnapshot &p_snapshot, const String &p_resolved_path) {
	Vector<LangPlace> out;
	for (const String &path : p_snapshot.get_paths()) {
		const Ref<LangDocument> doc = p_snapshot.get_document(path);
		for (const LangSymbol &s : doc->get_symbols()) {
			if (s.kind == SYMBOL_PATH && lang_resolve_path(path, s.name) == p_resolved_path) {
				out.push_back(place_of(doc, s));
			}
		}
	}
	out.sort_custom<PlaceLess>();
	return out;
}

// ---- Rename ----

bool lang_can_rename_kind(LangSymbolKind p_kind, String *r_reason) {
	const auto fail = [&](const char *p_reason) {
		if (r_reason) {
			*r_reason = p_reason;
		}
		return false;
	};
	switch (p_kind) {
		case SYMBOL_CLASS:
		case SYMBOL_ID:
		case SYMBOL_CUSTOM_PROPERTY:
		case SYMBOL_KEYFRAMES:
		case SYMBOL_FONT_FAMILY:
		case SYMBOL_SLOT:
			return true;
		case SYMBOL_COMPONENT:
			return fail("A component is named by its file: rename components/<tag>.html in the file system dock.");
		case SYMBOL_PATH:
			return fail("A file is renamed in the file system dock.");
		case SYMBOL_HANDLER:
		case SYMBOL_MODEL:
		case SYMBOL_MEMBER:
			return fail("A script's function or variable is renamed in the script editor, which knows its other uses.");
		default:
			return fail("Nothing here can be renamed.");
	}
}

Vector<String> LangRenamePlan::files() const {
	Vector<String> out;
	for (const LangRenameSite &s : sites) {
		if (out.is_empty() || out[out.size() - 1] != s.edit.file) {
			out.push_back(s.edit.file);
		}
	}
	return out;
}

LangRenamePlan lang_plan_rename(const ProjectIndexSnapshot &p_snapshot, LangSymbolKind p_kind, const String &p_old_name, const String &p_new_name) {
	LangRenamePlan plan;
	plan.kind = p_kind;
	plan.old_name = p_old_name;
	plan.new_name = p_new_name;
	String error;
	if (!lang_can_rename_kind(p_kind, &error)) {
		plan.error = error;
		return plan;
	}
	if (p_new_name == p_old_name) {
		plan.error = "The name is the one it has.";
		return plan;
	}
	Vector<LangEdit> edits = p_snapshot.get_rename_edits(p_kind, p_old_name, p_new_name, &error);
	if (!error.is_empty()) {
		plan.error = error;
		return plan;
	}
	// A name that exists would merge the two: its rules and its elements would start to answer to each other.
	const bool same_family = p_kind == SYMBOL_FONT_FAMILY && p_new_name.to_lower() == p_old_name.to_lower();
	if (!same_family) {
		const Vector<LangSymbolLocation> clash = p_snapshot.find_all(p_kind, p_new_name);
		if (!clash.is_empty()) {
			const LangPlace where = place_of_location(p_snapshot, clash[0]);
			plan.error = vformat("'%s' already exists (%s:%d): renaming would merge the two.", p_new_name, where.file, where.line);
			return plan;
		}
	}
	if (edits.is_empty()) {
		plan.error = "Nothing uses that name.";
		return plan;
	}
	// The edits come last offset first; the preview reads from the top.
	struct EditAscending {
		bool operator()(const LangEdit &a, const LangEdit &b) const {
			if (a.file != b.file) {
				return a.file < b.file;
			}
			return a.range.begin < b.range.begin;
		}
	};
	edits.sort_custom<EditAscending>();
	for (const LangEdit &edit : edits) {
		LangRenameSite site;
		site.edit = edit;
		const Ref<LangDocument> doc = p_snapshot.get_document(edit.file);
		if (doc.is_valid()) {
			const LineIndex &lines = doc->get_lines();
			const LangPosition pos = lines.position_at(edit.range.begin);
			const int begin = lines.get_line_start(pos.line);
			const int end = lines.get_line_end(pos.line, doc->get_text());
			const String &text = doc->get_text();
			site.line = pos.line + 1;
			site.column = pos.column;
			site.before = text.substr(begin, end - begin);
			site.after = text.substr(begin, edit.range.begin - begin) + edit.new_text + text.substr(MIN(edit.range.end, end), MAX(end - edit.range.end, 0));
			for (const LangSymbolLocation &loc : p_snapshot.find_all(p_kind, p_old_name)) {
				if (loc.file == edit.file && loc.symbol.range == edit.range) {
					site.is_declaration = loc.symbol.role == ROLE_DECLARATION;
					break;
				}
			}
		}
		plan.sites.push_back(site);
	}
	plan.ok = true;
	return plan;
}

String lang_apply_edits(const String &p_text, const Vector<LangEdit> &p_edits) {
	Vector<LangEdit> edits = p_edits;
	struct Descending {
		bool operator()(const LangEdit &a, const LangEdit &b) const { return a.range.begin > b.range.begin; }
	};
	edits.sort_custom<Descending>();
	String text = p_text;
	int floor = text.length();
	for (const LangEdit &edit : edits) {
		if (!edit.range.is_valid() || edit.range.end > floor) {
			continue; // Outside the text, or overlapping the edit just made.
		}
		text = text.substr(0, edit.range.begin) + edit.new_text + text.substr(edit.range.end);
		floor = edit.range.begin;
	}
	return text;
}

} // namespace HtmlUI
