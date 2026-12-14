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

#include "lang_editing.h"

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
		const String resolved = p_snapshot.resolve_res(lang_resolve_path(p_target.path, p_target.name));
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
			if (s.kind == SYMBOL_PATH && p_snapshot.resolve_res(lang_resolve_path(path, s.name)) == p_snapshot.resolve_res(p_resolved_path)) {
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
		case SYMBOL_COMPONENT:
		case SYMBOL_HANDLER:
		case SYMBOL_MODEL:
		case SYMBOL_MEMBER:
			return true;
		case SYMBOL_PATH:
			return fail("A file is renamed in the file system dock.");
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
	const bool script_name = p_kind == SYMBOL_HANDLER || p_kind == SYMBOL_MODEL || p_kind == SYMBOL_MEMBER;
	Vector<LangEdit> edits = p_snapshot.get_rename_edits(p_kind, p_old_name, p_new_name, &error);
	if (!error.is_empty()) {
		plan.error = error;
		return plan;
	}
	// A component's template follows its tag, and what names the template by path follows the file.
	if (p_kind == SYMBOL_COMPONENT) {
		for (const LangSymbolLocation &loc : p_snapshot.find_declarations(SYMBOL_COMPONENT, p_old_name)) {
			if (loc.symbol.site != SITE_FILE) {
				continue;
			}
			LangFileRename move;
			move.from = loc.file;
			move.to = loc.file.get_base_dir().path_join(p_new_name + "." + loc.file.get_extension());
			if (p_snapshot.has_document(move.to) || FileAccess::exists(move.to)) {
				plan.error = vformat("%s already exists: renaming %s to it would overwrite it.", move.to, move.from.get_file());
				return plan;
			}
			plan.file_renames.push_back(move);
			const String old_file = move.from.get_file();
			const String new_file = move.to.get_file();
			for (const LangPlace &use : lang_find_path_usages(p_snapshot, move.from)) {
				const Ref<LangDocument> doc = p_snapshot.get_document(use.file);
				if (doc.is_null()) {
					continue;
				}
				// The written path ends with the file's name, then perhaps ?query or #fragment.
				const String written = doc->get_text().substr(use.range.begin, use.range.length());
				int tail = written.length();
				for (int i = 0; i < written.length(); i++) {
					if (written[i] == '?' || written[i] == '#') {
						tail = i;
						break;
					}
				}
				if (!written.substr(0, tail).ends_with(old_file)) {
					continue;
				}
				LangEdit edit;
				edit.file = use.file;
				edit.range = LangRange(use.range.begin + tail - old_file.length(), use.range.begin + tail);
				edit.new_text = new_file;
				edits.push_back(edit);
			}
		}
	}
	// A name that exists would merge the two: its rules and its elements would start to answer to each other. For a script's name
	// that is another declaration; a page using a name nothing declares is not merged with anything.
	const bool same_family = p_kind == SYMBOL_FONT_FAMILY && p_new_name.to_lower() == p_old_name.to_lower();
	if (!same_family) {
		const Vector<LangSymbolLocation> clash = script_name ? p_snapshot.find_declarations(p_kind == SYMBOL_MODEL ? SYMBOL_MEMBER : p_kind, p_new_name) : p_snapshot.find_all(p_kind, p_new_name);
		if (!clash.is_empty()) {
			const LangPlace where = place_of_location(p_snapshot, clash[0]);
			plan.error = vformat("'%s' already exists (%s:%d): renaming would merge the two.", p_new_name, where.file, where.line);
			return plan;
		}
	}
	if (edits.is_empty() && plan.file_renames.is_empty()) {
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
			bool known = false;
			Vector<LangSymbolLocation> named = p_snapshot.find_all(p_kind == SYMBOL_MODEL ? SYMBOL_MEMBER : p_kind, p_old_name);
			if (p_kind == SYMBOL_MEMBER || p_kind == SYMBOL_MODEL) {
				named.append_array(p_snapshot.find_all(SYMBOL_MODEL, p_old_name));
			}
			for (const LangSymbolLocation &loc : named) {
				if (loc.file == edit.file && loc.symbol.range == edit.range) {
					site.is_declaration = loc.symbol.role == ROLE_DECLARATION;
					known = true;
					break;
				}
			}
			site.in_script = script_name && !known;
		}
		plan.sites.push_back(site);
	}
	plan.ok = true;
	return plan;
}

LangTagPair lang_find_tag_pair(const LangDocument &p_doc, int p_offset) {
	LangTagPair pair;
	const String &text = p_doc.get_text();
	const HtmlSourceTree &tree = p_doc.get_tree();
	for (int n = 1; n < tree.nodes.size(); n++) {
		const HtmlSourceNode &e = tree.nodes[n];
		if (e.type != HtmlSourceNode::ELEMENT || !e.name_span.is_valid() || !e.end_tag_span.is_valid()) {
			continue;
		}
		const LangRange start(e.name_span.begin, e.name_span.end);
		const int end_begin = e.end_tag_span.begin + 2;
		int end_end = end_begin;
		while (end_end < e.end_tag_span.end && end_end < text.length() && lang_is_tag_name_char(text[end_end])) {
			end_end++;
		}
		const LangRange end(end_begin, end_end);
		if ((p_offset >= start.begin && p_offset <= start.end) || (p_offset >= end.begin && p_offset <= end.end)) {
			pair.valid = true;
			pair.name = text.substr(start.begin, start.length());
			pair.start = start;
			pair.end = end;
			return pair;
		}
	}
	return pair;
}

LangRenamePlan lang_plan_tag_pair_rename(const LangDocument &p_doc, const LangTagPair &p_pair, const String &p_new_name) {
	LangRenamePlan plan;
	plan.kind = SYMBOL_COMPONENT;
	plan.old_name = p_pair.name;
	plan.new_name = p_new_name;
	if (!p_pair.valid) {
		plan.error = "The caret is not in the name of a tag with an end tag.";
		return plan;
	}
	if (p_new_name.is_empty()) {
		plan.error = "The name is empty.";
		return plan;
	}
	for (int i = 0; i < p_new_name.length(); i++) {
		if (!lang_is_tag_name_char(p_new_name[i])) {
			plan.error = vformat("A tag name cannot contain '%s'.", String::chr(p_new_name[i]));
			return plan;
		}
	}
	if (p_new_name == p_pair.name) {
		plan.error = "The name is the one it has.";
		return plan;
	}
	const String &text = p_doc.get_text();
	const LineIndex &lines = p_doc.get_lines();
	for (const LangRange &range : { p_pair.start, p_pair.end }) {
		LangRenameSite site;
		site.edit.file = p_doc.get_path();
		site.edit.range = range;
		site.edit.new_text = p_new_name;
		const LangPosition pos = lines.position_at(range.begin);
		const int begin = lines.get_line_start(pos.line);
		const int end = lines.get_line_end(pos.line, text);
		site.line = pos.line + 1;
		site.column = pos.column;
		site.before = text.substr(begin, end - begin);
		site.after = text.substr(begin, range.begin - begin) + p_new_name + text.substr(MIN(range.end, end), MAX(end - range.end, 0));
		site.is_declaration = range.begin == p_pair.start.begin;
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
