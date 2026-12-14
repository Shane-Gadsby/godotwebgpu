/**************************************************************************/
/*  lang_structure.cpp                                                    */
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

#include "lang_structure.h"

#include "lang_document.h"
#include "project_index.h"

#include "core/templates/hash_set.h"
#include "core/templates/hashfuncs.h"

namespace HtmlUI {

// ---- The outline of one file ----

static bool is_declaration_item(LangOutlineKind p_kind) {
	return p_kind == OUTLINE_CUSTOM_PROPERTY || p_kind == OUTLINE_SCRIPT_MEMBER || p_kind == OUTLINE_SCRIPT_FUNCTION;
}

int lang_outline_innermost(const Vector<LangOutlineItem> &p_outline, int p_offset, bool p_skip_declarations) {
	int best = -1;
	int best_length = 0;
	int touching = -1;
	int touching_length = 0;
	for (int i = 0; i < p_outline.size(); i++) {
		const LangOutlineItem &item = p_outline[i];
		if (p_skip_declarations && is_declaration_item(item.kind)) {
			continue;
		}
		if (item.range.contains(p_offset)) {
			// The innermost has the shortest range; of two equal ranges the later one is the deeper (parents come first).
			if (best < 0 || item.range.length() <= best_length) {
				best = i;
				best_length = item.range.length();
			}
		} else if (item.range.touches(p_offset)) {
			if (touching < 0 || item.range.length() <= touching_length) {
				touching = i;
				touching_length = item.range.length();
			}
		}
	}
	return best >= 0 ? best : touching;
}

Vector<int> lang_outline_chain(const Vector<LangOutlineItem> &p_outline, int p_item) {
	Vector<int> reversed;
	int guard = p_outline.size() + 1;
	for (int i = p_item; i >= 0 && i < p_outline.size() && guard-- > 0; i = p_outline[i].parent) {
		reversed.push_back(i);
	}
	Vector<int> chain;
	for (int i = reversed.size() - 1; i >= 0; i--) {
		chain.push_back(reversed[i]);
	}
	return chain;
}

Vector<int> lang_breadcrumb_items(const Vector<LangOutlineItem> &p_outline, int p_offset) {
	const int innermost = lang_outline_innermost(p_outline, p_offset, true);
	Vector<int> chain = lang_outline_chain(p_outline, innermost);
	Vector<int> out;
	for (int i : chain) {
		if (!is_declaration_item(p_outline[i].kind)) {
			out.push_back(i);
		}
	}
	return out;
}

String lang_crumb_text(const LangOutlineItem &p_item, int p_max_chars) {
	const String &name = p_item.name;
	// The usual name is one clean line: no copy, no rebuilding (a page of thousands of elements asks for each of them).
	bool clean = true;
	for (int i = 0; i < name.length() && clean; i++) {
		const char32_t c = name[i];
		clean = !lang_is_space(c) || (c == ' ' && i > 0 && i < name.length() - 1 && name[i + 1] != ' ' && !lang_is_space(name[i + 1]));
	}
	if (clean) {
		return (p_max_chars > 1 && name.length() > p_max_chars) ? name.substr(0, p_max_chars - 1) + String::chr(0x2026) : name;
	}
	Vector<char32_t> text;
	bool space = false;
	for (int i = 0; i < name.length(); i++) {
		const char32_t c = name[i];
		if (lang_is_space(c)) {
			space = !text.is_empty();
			continue;
		}
		if (space) {
			text.push_back(' ');
			space = false;
		}
		text.push_back(c);
	}
	text.push_back(0);
	String out = String::utf32(Span(text.ptr(), text.size() - 1));
	if (p_max_chars > 1 && out.length() > p_max_chars) {
		out = out.substr(0, p_max_chars - 1) + String::chr(0x2026);
	}
	return out;
}

// ---- Fuzzy matching ----

static bool is_word_start(const String &p_text, int p_index) {
	if (p_index == 0) {
		return true;
	}
	const char32_t prev = p_text[p_index - 1];
	const char32_t c = p_text[p_index];
	const bool prev_alnum = (prev >= 'a' && prev <= 'z') || (prev >= 'A' && prev <= 'Z') || (prev >= '0' && prev <= '9');
	if (!prev_alnum) {
		return true;
	}
	// camelCase: a capital after a lower case letter.
	return c >= 'A' && c <= 'Z' && prev >= 'a' && prev <= 'z';
}

static char32_t fold(char32_t p_c) {
	return (p_c >= 'A' && p_c <= 'Z') ? p_c + 32 : p_c;
}

// One attempt from a start: the rest of the query is matched greedily, preferring (p_prefer) the start of a word and the character
// right after the previous match over an earlier but weaker one. false when the text runs out.
static bool fuzzy_attempt(const Vector<char32_t> &p_query, const String &p_text, int p_start, bool p_prefer, int &r_score, Vector<int> &r_positions) {
	const int n = p_text.length();
	r_positions.clear();
	r_positions.push_back(p_start);
	r_score = 1 + (is_word_start(p_text, p_start) ? 6 : 0) + (p_start == 0 ? 6 : 0);
	int cursor = p_start + 1;
	for (int q = 1; q < p_query.size(); q++) {
		int chosen = -1;
		int first = -1;
		for (int i = cursor; i < n; i++) {
			if (fold(p_text[i]) != p_query[q]) {
				continue;
			}
			if (first < 0) {
				first = i;
			}
			if (p_prefer && (i == cursor || is_word_start(p_text, i))) {
				chosen = i;
				break;
			}
			if (!p_prefer) {
				break;
			}
		}
		if (chosen < 0) {
			chosen = first;
		}
		if (chosen < 0) {
			return false;
		}
		const int previous = r_positions[r_positions.size() - 1];
		r_score += 1;
		if (chosen == previous + 1) {
			r_score += 5; // A run.
		} else {
			r_score -= MIN(4, chosen - previous - 1); // A gap costs, up to a point.
			if (is_word_start(p_text, chosen)) {
				r_score += 4;
			}
		}
		r_positions.push_back(chosen);
		cursor = chosen + 1;
	}
	return true;
}

bool lang_fuzzy_match(const String &p_query, const String &p_text, int *r_score, Vector<int> *r_positions) {
	Vector<char32_t> query;
	for (int i = 0; i < p_query.length(); i++) {
		if (!lang_is_space(p_query[i])) {
			query.push_back(fold(p_query[i]));
		}
	}
	if (r_positions) {
		r_positions->clear();
	}
	if (query.is_empty()) {
		if (r_score) {
			*r_score = 0;
		}
		return true;
	}
	const int n = p_text.length();
	int best_score = -1;
	Vector<int> best_positions;
	// Every place the first character occurs is a start.
	for (int start = 0; start < n; start++) {
		if (fold(p_text[start]) != query[0]) {
			continue;
		}
		int score = 0;
		Vector<int> positions;
		if (!fuzzy_attempt(query, p_text, start, true, score, positions) && !fuzzy_attempt(query, p_text, start, false, score, positions)) {
			break; // The earliest match fails: no later start has more text left.
		}
		if (score > best_score) {
			best_score = score;
			best_positions = positions;
		}
	}
	if (best_score < 0) {
		return false;
	}
	// The whole text is the query: the best a match can be. A shorter text beats a longer one with the same match.
	if (best_positions.size() == n) {
		best_score += 20;
	}
	best_score = best_score * 4 - MIN(n, 100) / 8;
	if (r_score) {
		*r_score = best_score;
	}
	if (r_positions) {
		*r_positions = best_positions;
	}
	return true;
}

// ---- The outline panel ----

Vector<LangOutlineRow> lang_outline_rows(const Vector<LangOutlineItem> &p_outline, const String &p_filter) {
	Vector<LangOutlineRow> rows;
	const int count = p_outline.size();
	Vector<int> depth;
	depth.resize(count);
	for (int i = 0; i < count; i++) {
		const int parent = p_outline[i].parent;
		depth.write[i] = (parent >= 0 && parent < i) ? depth[parent] + 1 : 0;
	}
	if (p_filter.strip_edges().is_empty()) {
		rows.resize(count);
		for (int i = 0; i < count; i++) {
			rows.write[i].item = i;
			rows.write[i].depth = depth[i];
		}
		return rows;
	}
	Vector<uint8_t> state; // 0 hidden, 1 shown for a descendant, 2 matches.
	state.resize(count);
	state.fill(0);
	for (int i = 0; i < count; i++) {
		if (!lang_fuzzy_match(p_filter, p_outline[i].name)) {
			continue;
		}
		state.write[i] = 2;
		int guard = count;
		for (int p = p_outline[i].parent; p >= 0 && p < i && guard-- > 0; p = p_outline[p].parent) {
			if (state[p] != 0) {
				break;
			}
			state.write[p] = 1;
		}
	}
	for (int i = 0; i < count; i++) {
		if (state[i] == 0) {
			continue;
		}
		LangOutlineRow row;
		row.item = i;
		row.depth = depth[i];
		row.matched = state[i] == 2;
		rows.push_back(row);
	}
	return rows;
}

uint32_t lang_outline_signature(const Vector<LangOutlineItem> &p_outline) {
	uint32_t hash = hash_murmur3_one_32(uint32_t(p_outline.size()));
	for (int i = 0; i < p_outline.size(); i++) {
		const LangOutlineItem &item = p_outline[i];
		hash = hash_murmur3_one_32(uint32_t(item.kind), hash);
		hash = hash_murmur3_one_32(uint32_t(item.parent + 1), hash);
		hash = hash_murmur3_one_32(item.name.hash(), hash);
	}
	return hash_fmix32(hash);
}

// ---- Go to symbol ----

const char *lang_goto_kind_name(LangGotoKind p_kind) {
	switch (p_kind) {
		case GOTO_CLASS:
			return "class";
		case GOTO_ID:
			return "id";
		case GOTO_CUSTOM_PROPERTY:
			return "custom property";
		case GOTO_KEYFRAMES:
			return "keyframes";
		case GOTO_FONT_FAMILY:
			return "font family";
		case GOTO_COMPONENT:
			return "component";
		case GOTO_HANDLER:
			return "handler";
		case GOTO_MEMBER:
			return "member";
		case GOTO_RULE:
			return "rule";
		case GOTO_AT_RULE:
			return "at-rule";
		case GOTO_FILE:
			return "file";
		default:
			return "";
	}
}

namespace {

struct GotoSource {
	LangSymbolKind symbol;
	LangGotoKind kind;
	const char *prefix;
};

const GotoSource goto_sources[] = {
	{ SYMBOL_CLASS, GOTO_CLASS, "." },
	{ SYMBOL_ID, GOTO_ID, "#" },
	{ SYMBOL_CUSTOM_PROPERTY, GOTO_CUSTOM_PROPERTY, "" },
	{ SYMBOL_KEYFRAMES, GOTO_KEYFRAMES, "" },
	{ SYMBOL_FONT_FAMILY, GOTO_FONT_FAMILY, "" },
	{ SYMBOL_COMPONENT, GOTO_COMPONENT, "" },
	{ SYMBOL_HANDLER, GOTO_HANDLER, "" },
	{ SYMBOL_MEMBER, GOTO_MEMBER, "" },
};

struct EntryLess {
	bool operator()(const LangGotoEntry &p_a, const LangGotoEntry &p_b) const {
		if (p_a.kind != p_b.kind) {
			return p_a.kind < p_b.kind;
		}
		if (p_a.display != p_b.display) {
			return p_a.display < p_b.display;
		}
		if (p_a.file != p_b.file) {
			return p_a.file < p_b.file;
		}
		return p_a.line < p_b.line;
	}
};

} // namespace

Vector<LangGotoEntry> lang_collect_goto_entries(const ProjectIndexSnapshot &p_snapshot) {
	Vector<LangGotoEntry> entries;
	for (const GotoSource &source : goto_sources) {
		for (const LangNameInfo &info : p_snapshot.get_names(source.symbol)) {
			if (info.declarations == 0) {
				continue; // Undeclared (an unknown class in class=""): not a place.
			}
			const Vector<LangSymbolLocation> declared = p_snapshot.find_declarations(source.symbol, info.name);
			if (declared.is_empty()) {
				continue;
			}
			const LangSymbolLocation &first = declared[0];
			LangGotoEntry entry;
			entry.kind = source.kind;
			entry.name = info.name;
			entry.display = String(source.prefix) + info.name;
			entry.file = first.file;
			entry.line = first.line;
			entry.column = first.column;
			entry.range = first.symbol.range;
			entry.declarations = info.declarations;
			entry.usages = info.usages;
			entry.detail = info.detail;
			entries.push_back(entry);
		}
	}
	for (const String &path : p_snapshot.get_paths()) {
		const Ref<LangDocument> doc = p_snapshot.get_document(path);
		if (doc.is_null() || (doc->get_file_kind() != FILE_CSS && doc->get_file_kind() != FILE_HTML)) {
			continue;
		}
		for (const LangOutlineItem &item : doc->get_outline()) {
			LangGotoKind kind;
			switch (item.kind) {
				case OUTLINE_STYLE_RULE:
					kind = GOTO_RULE;
					break;
				case OUTLINE_AT_RULE:
				case OUTLINE_FONT_FACE:
				case OUTLINE_PROPERTY:
					kind = GOTO_AT_RULE;
					break;
				default:
					continue; // Elements are reached by their ids and components; keyframes and properties by their names above.
			}
			if (!item.selection.is_valid()) {
				continue;
			}
			const LangPosition position = doc->get_lines().position_at(item.selection.begin);
			LangGotoEntry entry;
			entry.kind = kind;
			entry.display = lang_crumb_text(item, 80);
			entry.name = item.name;
			entry.file = path;
			entry.line = position.line + 1;
			entry.column = position.column + 1;
			entry.range = item.selection;
			entry.declarations = 1;
			entries.push_back(entry);
		}
	}
	entries.sort_custom<EntryLess>();
	return entries;
}

Vector<LangGotoEntry> lang_collect_file_entries(const ProjectIndexSnapshot &p_snapshot) {
	Vector<LangGotoEntry> entries;
	for (const String &path : p_snapshot.get_paths()) {
		const Ref<LangDocument> doc = p_snapshot.get_document(path);
		if (doc.is_null() || (doc->get_file_kind() != FILE_CSS && doc->get_file_kind() != FILE_HTML)) {
			continue;
		}
		LangGotoEntry entry;
		entry.kind = GOTO_FILE;
		entry.file = path;
		entry.name = path.get_file();
		entry.display = path.begins_with("res://") ? path.trim_prefix("res://") : path;
		entry.detail = doc->get_file_kind() == FILE_CSS ? "CSS" : "HTML";
		entry.declarations = 1;
		entries.push_back(entry);
	}
	entries.sort_custom<EntryLess>();
	return entries;
}

Vector<int> lang_goto_search(const Vector<LangGotoEntry> &p_entries, const String &p_query, int p_max_results, Vector<Vector<int>> *r_positions) {
	Vector<int> out;
	if (r_positions) {
		r_positions->clear();
	}
	if (p_query.strip_edges().is_empty()) {
		for (int i = 0; i < p_entries.size() && out.size() < p_max_results; i++) {
			out.push_back(i);
			if (r_positions) {
				r_positions->push_back(Vector<int>());
			}
		}
		return out;
	}
	struct Hit {
		int index;
		int score;
		Vector<int> positions;
	};
	Vector<Hit> hits;
	for (int i = 0; i < p_entries.size(); i++) {
		Hit hit;
		hit.index = i;
		if (lang_fuzzy_match(p_query, p_entries[i].display, &hit.score, &hit.positions)) {
			hits.push_back(hit);
		}
	}
	struct HitLess {
		const Vector<LangGotoEntry> *entries;
		bool operator()(const Hit &p_a, const Hit &p_b) const {
			if (p_a.score != p_b.score) {
				return p_a.score > p_b.score;
			}
			const LangGotoEntry &a = (*entries)[p_a.index];
			const LangGotoEntry &b = (*entries)[p_b.index];
			if (a.kind != b.kind) {
				return a.kind < b.kind;
			}
			if (a.display.length() != b.display.length()) {
				return a.display.length() < b.display.length();
			}
			return p_a.index < p_b.index;
		}
	};
	HitLess less;
	less.entries = &p_entries;
	hits.sort_custom<HitLess>(less);
	for (int i = 0; i < hits.size() && out.size() < p_max_results; i++) {
		out.push_back(hits[i].index);
		if (r_positions) {
			r_positions->push_back(hits[i].positions);
		}
	}
	return out;
}

} // namespace HtmlUI
