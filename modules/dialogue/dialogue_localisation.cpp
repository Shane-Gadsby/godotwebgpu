/**************************************************************************/
/*  dialogue_localisation.cpp                                             */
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

#include "dialogue_localisation.h"

#include "dialogue_check.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"
#include "core/os/time.h"
#include "core/string/translation_domain.h"
#include "core/string/translation_server.h"

using namespace DialogueTalk;

// ---------------------------------------------------------------------------------------------------------------------------
// Small helpers

template <class T>
static Ref<T> _ref_from(const Variant &p_value) {
	Ref<T> r;
	if (p_value.get_type() == Variant::OBJECT) {
		r = Ref<T>(Object::cast_to<T>(p_value.operator Object *()));
	}
	return r;
}

static bool _is_project() {
	return !ProjectSettings::get_singleton()->get_resource_path().is_empty();
}

static String _prefix_of(const String &p_id) {
	const int dash = p_id.rfind_char('-');
	return dash > 0 ? p_id.substr(0, dash) : String();
}

static Ref<DialogueResource> _load(const String &p_path) {
	Ref<DialogueResource> res;
	res.instantiate();
	res->set_path_cache(p_path);
	if (res->load_file(p_path) != OK) {
		return Ref<DialogueResource>();
	}
	return res;
}

static String _po_escape(const String &p_text) {
	return p_text.replace("\\", "\\\\").replace("\"", "\\\"").replace("\r", "").replace("\n", "\\n").replace("\t", "\\t");
}

// A cell of a translation column: the importer unescapes `\n` and `\\`, so a backslash in a line is written as two.
static String _csv_text(const String &p_text) {
	return p_text.replace("\\", "\\\\").replace("\r", "").replace("\n", "\\n");
}

static String _csv_cell(const String &p_text) {
	if (p_text.contains_char(',') || p_text.contains_char('"') || p_text.contains_char('\n') || p_text.contains_char('\r') || p_text.begins_with(" ") || p_text.ends_with(" ")) {
		return "\"" + p_text.replace("\"", "\"\"") + "\"";
	}
	return p_text;
}

static String _csv_row(const Vector<String> &p_cells) {
	String out;
	for (int i = 0; i < p_cells.size(); i++) {
		out += (i ? "," : "") + _csv_cell(p_cells[i]);
	}
	return out + "\n";
}

// RFC 4180: quoted cells may hold commas, doubled quotes and line breaks.
static Vector<Vector<String>> _csv_parse(const String &p_text) {
	Vector<Vector<String>> rows;
	Vector<String> row;
	String cell;
	bool quoted = false;
	bool any = false;
	const int n = p_text.length();
	for (int i = 0; i < n; i++) {
		const char32_t c = p_text[i];
		if (quoted) {
			if (c == '"') {
				if (i + 1 < n && p_text[i + 1] == '"') {
					cell += '"';
					i++;
				} else {
					quoted = false;
				}
			} else {
				cell += c;
			}
			continue;
		}
		if (c == '"') {
			quoted = true;
			any = true;
		} else if (c == ',') {
			row.push_back(cell);
			cell = String();
			any = true;
		} else if (c == '\n' || c == '\r') {
			if (c == '\r' && i + 1 < n && p_text[i + 1] == '\n') {
				i++;
			}
			if (any || !cell.is_empty()) {
				row.push_back(cell);
				rows.push_back(row);
			}
			row = Vector<String>();
			cell = String();
			any = false;
		} else {
			cell += c;
		}
	}
	if (any || !cell.is_empty()) {
		row.push_back(cell);
		rows.push_back(row);
	}
	return rows;
}

static String _locale_label(const Vector<String> &p_locales) {
	String out;
	for (int i = 0; i < p_locales.size(); i++) {
		out += (i ? ", " : "") + p_locales[i];
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Project files and the IDs in them

void DialogueLocalisation::collect_project_files(const String &p_folder, Vector<String> &r_files) {
	Vector<String> all;
	DialogueCheck::collect_files(p_folder, all);
	for (const String &f : all) {
		if (f.get_extension().to_lower() == "talk") {
			r_files.push_back(f);
		}
	}
}

Vector<String> DialogueLocalisation::files_from_array(const PackedStringArray &p_files) {
	Vector<String> out;
	if (p_files.is_empty()) {
		if (_is_project()) {
			collect_project_files("res://", out);
		}
		return out;
	}
	for (const String &f : p_files) {
		DialogueCheck::collect_files(f, out); // a folder is every file in it
	}
	return out;
}

namespace {

// What the project's other files use, kept by modification time so a Problems refresh does not read every file again.
struct ProjectFileIds {
	uint64_t modified = 0;
	Vector<String> ids;
	Vector<int> lines;
};

HashMap<String, ProjectFileIds> project_id_cache;

const ProjectFileIds &_ids_of_file(const String &p_path) {
	const uint64_t mtime = FileAccess::get_modified_time(p_path);
	HashMap<String, ProjectFileIds>::Iterator it = project_id_cache.find(p_path);
	if (it && it->value.modified == mtime) {
		return it->value;
	}
	ProjectFileIds entry;
	entry.modified = mtime;
	Ref<DialogueResource> res = _load(p_path);
	if (res.is_valid()) {
		Vector<Stmt *> all = res->get_tree().find_all(ST_LINE);
		all.append_array(res->get_tree().find_all(ST_CHOICE));
		for (const Stmt *s : all) {
			const String id = s->get_tag("id");
			if (!id.is_empty()) {
				entry.ids.push_back(id);
				entry.lines.push_back(s->line);
			}
		}
	}
	project_id_cache[p_path] = entry;
	return project_id_cache[p_path];
}

} // namespace

Array DialogueLocalisation::get_id_clashes(const Ref<DialogueResource> &p_resource, const String &p_path) {
	Array out;
	if (p_resource.is_null() || p_path.is_empty() || !_is_project()) {
		return out;
	}
	HashMap<String, String> others;
	Vector<String> files;
	collect_project_files("res://", files);
	for (const String &f : files) {
		if (f == p_path) {
			continue;
		}
		const ProjectFileIds &ids = _ids_of_file(f);
		for (int i = 0; i < ids.ids.size(); i++) {
			if (!others.has(ids.ids[i])) {
				others[ids.ids[i]] = f + ":" + itos(ids.lines[i]);
			}
		}
	}
	if (others.is_empty()) {
		return out;
	}
	Vector<Stmt *> all = p_resource->get_tree().find_all(ST_LINE);
	all.append_array(p_resource->get_tree().find_all(ST_CHOICE));
	for (const Stmt *s : all) {
		const String id = s->get_tag("id");
		HashMap<String, String>::ConstIterator it = others.find(id);
		if (id.is_empty() || !it) {
			continue;
		}
		Dictionary d;
		d["file"] = p_path;
		d["line"] = s->line;
		d["column"] = s->column;
		d["severity"] = "error";
		d["code"] = "line.id_duplicate_file";
		d["id"] = id;
		d["message"] = "The ID `" + id + "` is also used at " + it->value + ". A translation or a recording is found by the ID alone, so each line of the project needs its own: remove this `#id:` and run Add line IDs.";
		out.push_back(d);
	}
	return out;
}

String DialogueLocalisation::unique_prefix(const String &p_path, const Ref<DialogueResource> &p_resource) {
	if (p_resource.is_valid()) {
		const PackedStringArray ids = p_resource->get_line_ids();
		for (const String &id : ids) {
			const String own = _prefix_of(id);
			if (!own.is_empty()) {
				return own; // a file keeps the prefix its IDs have, whatever it is called now
			}
		}
	}
	const String base = DialogueResource::default_prefix(p_path);
	if (!_is_project()) {
		return base;
	}
	HashSet<String> used;
	Vector<String> files;
	collect_project_files("res://", files);
	for (const String &f : files) {
		if (f == p_path) {
			continue;
		}
		const ProjectFileIds &ids = _ids_of_file(f);
		for (const String &id : ids.ids) {
			used.insert(_prefix_of(id));
		}
	}
	String candidate = base;
	int n = 2;
	while (used.has(candidate)) {
		candidate = base + itos(n++);
	}
	return candidate;
}

int DialogueLocalisation::fill_line_ids(const PackedStringArray &p_files) {
	const Vector<String> files = files_from_array(p_files);
	// Every prefix some file already uses is taken, so a new file does not pick it up.
	HashSet<String> used;
	Vector<Ref<DialogueResource>> loaded;
	for (const String &f : files) {
		Ref<DialogueResource> res = f.get_extension().to_lower() == "talk" ? _load(f) : Ref<DialogueResource>();
		loaded.push_back(res);
		if (res.is_valid()) {
			const PackedStringArray ids = res->get_line_ids();
			for (const String &id : ids) {
				used.insert(_prefix_of(id));
			}
		}
	}
	int made = 0;
	for (int i = 0; i < files.size(); i++) {
		Ref<DialogueResource> res = loaded[i];
		if (res.is_null() || res->has_errors()) {
			continue;
		}
		String prefix = unique_prefix(files[i], res);
		if (res->get_line_ids().is_empty()) {
			const String base = DialogueResource::default_prefix(files[i]);
			int n = 2;
			while (used.has(prefix)) {
				prefix = base + itos(n++);
			}
		}
		const int n = res->assign_line_ids(prefix);
		if (n > 0) {
			Ref<FileAccess> f = FileAccess::open(files[i], FileAccess::WRITE);
			if (f.is_null()) {
				ERR_PRINT(vformat("Dialogue: could not write %s.", files[i]));
				continue;
			}
			f->store_string(res->get_source());
			made += n;
			used.insert(prefix);
			project_id_cache.erase(files[i]);
		}
	}
	return made;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Entries

Dictionary DialogueLocalisation::Entry::to_dictionary() const {
	Dictionary d;
	d["id"] = key;
	d["kind"] = kind;
	d["file"] = file;
	d["line"] = line;
	d["column"] = column;
	d["speaker"] = speaker_id;
	d["speaker_name"] = speaker_name;
	d["actor"] = group;
	d["node"] = node;
	d["text"] = text;
	d["context"] = context;
	d["preceding"] = preceding;
	d["direction"] = direction;
	d["listener"] = listener;
	d["mood"] = mood;
	d["vo_status"] = vo_status;
	d["notes"] = notes;
	d["spoken"] = spoken;
	return d;
}

namespace {

struct Collector {
	Vector<DialogueLocalisation::Entry> &out;
	HashSet<String> keys;
	HashMap<String, Ref<DialogueResource>> cast_cache;
	bool include_choices = true;
	int duplicates = 0;
	int without_id = 0;

	Ref<DialogueResource> res;
	String path;
	String node;
	bool pool = false;

	Collector(Vector<DialogueLocalisation::Entry> &p_out) :
			out(p_out) {}

	const Stmt *find_speaker(const String &p_id) {
		const Stmt *decl = res->find_speaker(p_id);
		if (decl) {
			return decl;
		}
		const Vector<String> casts = res->get_cast_paths();
		for (const String &c : casts) {
			const String cp = DialogueResource::resolve_path(path, c);
			if (cp.is_empty()) {
				continue;
			}
			if (!cast_cache.has(cp)) {
				cast_cache[cp] = _load(cp);
			}
			const Ref<DialogueResource> cast = cast_cache[cp];
			if (cast.is_valid() && (decl = cast->find_speaker(p_id))) {
				return decl;
			}
		}
		return nullptr;
	}

	String speaker_name(const String &p_id, const Stmt *p_decl) {
		if (p_decl && !p_decl->display.is_empty()) {
			return p_decl->display;
		}
		return p_id.capitalize();
	}

	void add(DialogueLocalisation::Entry &e) {
		if (e.key.is_empty()) {
			return;
		}
		if (keys.has(e.key)) {
			duplicates++;
			return;
		}
		keys.insert(e.key);
		out.push_back(e);
	}

	void add_speaker(const Stmt *p_decl, const String &p_file) {
		if (p_decl->display.is_empty()) {
			return;
		}
		DialogueLocalisation::Entry e;
		e.key = "speaker." + p_decl->name;
		e.kind = "speaker";
		e.file = p_file;
		e.line = p_decl->line;
		e.column = p_decl->column;
		e.speaker_id = p_decl->name;
		e.speaker_name = p_decl->display;
		e.text = p_decl->display;
		e.context = "The name of the speaker `" + p_decl->name + "`, shown above their lines.";
		add(e);
	}

	void fill_common(DialogueLocalisation::Entry &e, const Stmt *s) {
		e.file = path;
		e.line = s->line;
		e.column = s->column;
		e.node = node;
		e.text = s->text;
		for (const String &n : s->notes) {
			e.notes.push_back(n.strip_edges());
		}
		e.direction = s->get_tag("dir");
		e.listener = s->get_tag("to");
		e.vo_status = s->get_tag("vo");
	}

	void walk(const Stmt::Block &p_block, String p_prev) {
		for (uint32_t i = 0; i < p_block.size(); i++) {
			const Stmt *s = p_block[i];
			switch (s->type) {
				case ST_LINE: {
					const String id = s->get_tag("id");
					const Stmt *decl = find_speaker(s->speaker);
					DialogueLocalisation::Entry e;
					fill_common(e, s);
					e.key = id;
					e.kind = "line";
					e.spoken = true;
					e.speaker_id = s->speaker;
					e.speaker_name = speaker_name(s->speaker, decl);
					const String actor = decl ? decl->get_prop("actor") : String();
					e.group = actor.is_empty() ? s->speaker : actor;
					e.mood = s->mood.is_empty() ? s->get_tag("mood") : s->mood;
					e.preceding = p_prev;
					e.context = e.speaker_name + (e.mood.is_empty() ? String() : " (" + e.mood + ")") + (pool ? ", a bark of `" : ", in node `") + node + "`." + (p_prev.is_empty() ? String() : " After: " + p_prev);
					if (id.is_empty()) {
						without_id++;
					} else {
						add(e);
					}
					p_prev = e.speaker_name + ": " + s->text;
				} break;
				case ST_CHOICES:
				case ST_CHOICE: {
					const Stmt::Block *group = s->type == ST_CHOICES ? &s->blocks[0] : nullptr;
					const uint32_t n = group ? group->size() : 1;
					for (uint32_t k = 0; k < n; k++) {
						const Stmt *c = group ? (*group)[k] : s;
						if (c->type != ST_CHOICE) {
							continue;
						}
						if (!c->text.is_empty()) {
							const String id = c->get_tag("id");
							DialogueLocalisation::Entry e;
							fill_common(e, c);
							e.key = id;
							e.kind = "choice";
							e.speaker_name = "Player";
							e.group = "player";
							e.preceding = p_prev;
							e.context = "A choice the player can pick, in node `" + node + "`." + (p_prev.is_empty() ? String() : " After: " + p_prev);
							if (id.is_empty()) {
								without_id++;
							} else if (include_choices) {
								add(e);
							}
							if (c->locked && !c->locked_reason.is_empty() && !id.is_empty()) {
								DialogueLocalisation::Entry l = e;
								l.key = id + ".locked";
								l.kind = "locked";
								l.text = c->locked_reason;
								l.context = "Why a choice is greyed out: `" + c->text + "`.";
								add(l);
							}
						}
						if (c->braced && !c->blocks.is_empty()) {
							walk(c->blocks[0], c->text.is_empty() ? String() : "Player: " + c->text);
						}
					}
				} break;
				case ST_IF: {
					for (uint32_t b = 0; b < s->blocks.size(); b++) {
						walk(s->blocks[b], p_prev);
					}
				} break;
				default:
					break;
			}
		}
	}

	void run(const Ref<DialogueResource> &p_res, const String &p_path) {
		res = p_res;
		path = p_path;
		const Tree &tree = res->get_tree();
		for (const Stmt *s : tree.find_all(ST_SPEAKER)) {
			add_speaker(s, path);
		}
		for (const String &c : res->get_cast_paths()) {
			const String cp = DialogueResource::resolve_path(path, c);
			if (cp.is_empty()) {
				continue;
			}
			if (!cast_cache.has(cp)) {
				cast_cache[cp] = _load(cp);
			}
			const Ref<DialogueResource> cast = cast_cache[cp];
			if (cast.is_valid()) {
				for (const Stmt *s : cast->get_tree().find_all(ST_SPEAKER)) {
					add_speaker(s, cp);
				}
			}
		}
		for (uint32_t i = 0; i < tree.root.size(); i++) {
			const Stmt *s = tree.root[i];
			if ((s->type == ST_NODE || s->type == ST_POOL) && !s->blocks.is_empty()) {
				node = s->name;
				pool = s->type == ST_POOL;
				walk(s->blocks[0], String());
			}
		}
	}
};

} // namespace

void DialogueLocalisation::collect_resource(const Ref<DialogueResource> &p_resource, const String &p_path, Vector<Entry> &r_entries, bool p_include_choices) {
	ERR_FAIL_COND(p_resource.is_null());
	Collector c(r_entries);
	c.include_choices = p_include_choices;
	for (const Entry &e : r_entries) {
		c.keys.insert(e.key);
	}
	c.run(p_resource, p_path);
}

void DialogueLocalisation::collect(const Vector<String> &p_files, Vector<Entry> &r_entries, bool p_include_choices, int *r_without_id, int *r_duplicates) {
	Collector c(r_entries);
	c.include_choices = p_include_choices;
	for (const String &f : p_files) {
		Ref<DialogueResource> res = _load(f);
		if (res.is_null()) {
			continue;
		}
		c.run(res, f);
	}
	if (r_without_id) {
		*r_without_id = c.without_id;
	}
	if (r_duplicates) {
		*r_duplicates = c.duplicates;
	}
}

Array DialogueLocalisation::get_lines(const PackedStringArray &p_files, bool p_include_choices) {
	Vector<Entry> entries;
	collect(files_from_array(p_files), entries, p_include_choices);
	Array out;
	for (const Entry &e : entries) {
		out.push_back(e.to_dictionary());
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Translation

String DialogueLocalisation::translate(const String &p_id, const String &p_text, const String &p_locale, bool *r_found) {
	if (r_found) {
		*r_found = false;
	}
	TranslationServer *ts = TranslationServer::get_singleton();
	if (p_id.is_empty() || !ts) {
		return p_text;
	}
	const Ref<TranslationDomain> domain = ts->get_main_domain();
	if (domain.is_null() || !domain->is_enabled() || !domain->can_change_messages()) {
		return p_text;
	}
	// The engine's translate() would pseudolocalise an ID it cannot find, so the domain is asked directly.
	auto lookup = [&](const String &p_loc) {
		StringName r = domain->get_message_from_translations(p_loc, p_id, StringName());
		if (!r) {
			r = domain->get_message_from_translations(p_loc, p_text, p_id);
		}
		return String(r);
	};
	const String locale = p_locale.is_empty() ? ts->get_locale() : p_locale;
	String r = lookup(locale);
	if (r.is_empty()) {
		const String fallback = ts->get_fallback_locale();
		if (fallback.length() >= 2 && fallback != locale) {
			r = lookup(fallback);
		}
	}
	if (r.is_empty()) {
		return p_text;
	}
	if (r_found) {
		*r_found = true;
	}
	return r;
}

bool DialogueLocalisation::has_translation(const String &p_id, const String &p_text, const String &p_locale) {
	TranslationServer *ts = TranslationServer::get_singleton();
	if (!ts) {
		return false;
	}
	const Ref<TranslationDomain> domain = ts->get_main_domain();
	if (domain.is_null()) {
		return false;
	}
	StringName r = domain->get_message_from_translations(p_locale, p_id, StringName());
	if (!r) {
		r = domain->get_message_from_translations(p_locale, p_text, p_id);
	}
	return bool(r);
}

PackedStringArray DialogueLocalisation::get_translation_locales() {
	PackedStringArray out;
	TranslationServer *ts = TranslationServer::get_singleton();
	if (!ts) {
		return out;
	}
	const Ref<TranslationDomain> domain = ts->get_main_domain();
	if (domain.is_null()) {
		return out;
	}
	const String source = ts->get_fallback_locale();
	const PackedStringArray loaded = domain->get_loaded_locales();
	for (const String &l : loaded) {
		if (!source.is_empty() && ts->compare_locales(l, source) > 0) {
			continue;
		}
		out.push_back(l);
	}
	out.sort();
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Pseudo-localisation

String DialogueLocalisation::pseudo_localise(const String &p_text, int p_mode) {
	if (p_mode == PSEUDO_OFF || p_text.is_empty()) {
		return p_text;
	}
	const int n = p_text.length();
	Vector<bool> keep;
	keep.resize(n);
	for (int i = 0; i < n; i++) {
		keep.write[i] = false;
	}
	// What must reach the game as it is: `{expression}` markers, `\{` escapes and `[tags]`.
	Vector<Interpolation> found;
	find_interpolations(p_text, found);
	for (const Interpolation &f : found) {
		for (int i = f.start; i < f.end && i < n; i++) {
			keep.write[i] = true;
		}
	}
	for (int i = 0; i < n; i++) {
		if (keep[i]) {
			continue;
		}
		if (p_text[i] == '\\' && i + 1 < n) {
			keep.write[i] = true;
			keep.write[i + 1] = true;
			i++;
		} else if (p_text[i] == '[') {
			const int close = p_text.find_char(']', i + 1);
			if (close > i + 1) {
				const String inner = p_text.substr(i + 1, close - i - 1);
				const String head = inner.begins_with("/") ? inner.substr(1) : inner;
				const char32_t first = head.is_empty() ? 0 : head[0];
				if (((first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z')) && !inner.contains_char('[')) {
					for (int k = i; k <= close; k++) {
						keep.write[k] = true;
					}
					i = close;
				}
			}
		}
	}
	static const char32_t FROM[] = { 'a', 'c', 'e', 'g', 'i', 'n', 'o', 's', 'u', 'y', 'z', 'A', 'C', 'E', 'G', 'I', 'N', 'O', 'S', 'U', 'Y', 'Z', 0 };
	static const char32_t TO[] = { U'\u00e1', U'\u00e7', U'\u00e9', U'\u011f', U'\u00ed', U'\u00f1', U'\u00f3', U'\u0161', U'\u00fa', U'\u00fd', U'\u017e', U'\u00c1', U'\u00c7', U'\u00c9', U'\u011e', U'\u00cd', U'\u00d1', U'\u00d3', U'\u0160', U'\u00da', U'\u00dd', U'\u017d', 0 };
	const bool accents = p_mode & PSEUDO_ACCENTS;
	const bool lengthen = p_mode & PSEUDO_LONG;
	String out;
	for (int i = 0; i < n; i++) {
		const char32_t c = p_text[i];
		if (keep[i]) {
			out += c;
			continue;
		}
		char32_t mapped = c;
		if (accents) {
			for (int k = 0; FROM[k]; k++) {
				if (FROM[k] == c) {
					mapped = TO[k];
					break;
				}
			}
		}
		out += mapped;
		const bool vowel = c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'y' || c == 'A' || c == 'E' || c == 'I' || c == 'O' || c == 'U' || c == 'Y';
		if (lengthen && vowel) {
			out += mapped;
		}
	}
	if (lengthen) {
		static const char32_t *FILLER[] = { U"l\u00f3r\u00e9m", U"\u00edps\u00fam", U"d\u00f3l\u00f3r", U"s\u00edt", U"\u00e1m\u00e9t" };
		const int target = n + n * 2 / 5 + 2;
		int k = 0;
		while (out.length() < target) {
			out += String(" ") + String(FILLER[k++ % 5]);
		}
		out = String(U"\u00ab") + out + String(U"\u00bb");
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Translation files

String DialogueLocalisation::make_pot(const PackedStringArray &p_files, const Dictionary &p_options) {
	Vector<Entry> entries;
	collect(files_from_array(p_files), entries, true);
	String project = p_options.get("project", String());
	if (project.is_empty()) {
		project = GLOBAL_GET("application/config/name");
	}
	String out;
	out += "# Translations of the conversations of " + (project.is_empty() ? String("a project") : project) + ".\n";
	out += "# Each entry is one line, choice or speaker name. The context (msgctxt) is the line's ID: it stays the same when the text is\n";
	out += "# edited, and the game finds the translation by it. Keep `{expression}` markers and [tags] exactly as they are.\n";
	out += "msgid \"\"\n";
	out += "msgstr \"\"\n";
	out += "\"Project-Id-Version: " + _po_escape(project) + "\\n\"\n";
	out += "\"MIME-Version: 1.0\\n\"\n";
	out += "\"Content-Type: text/plain; charset=UTF-8\\n\"\n";
	out += "\"Content-Transfer-Encoding: 8bit\\n\"\n";
	out += "\"X-Generator: Godot dialogue\\n\"\n";
	for (const Entry &e : entries) {
		out += "\n";
		out += "#. " + e.context + "\n";
		for (const String &note : e.notes) {
			out += "#. Note: " + note + "\n";
		}
		if (!e.direction.is_empty()) {
			out += "#. Direction: " + e.direction + "\n";
		}
		Vector<Interpolation> marks;
		find_interpolations(e.text, marks);
		if (!marks.is_empty()) {
			out += "#. Contains {expression} markers: keep them, they are replaced by a value in the game.\n";
		}
		out += "#: " + e.file + ":" + itos(e.line) + "\n";
		out += "msgctxt \"" + _po_escape(e.key) + "\"\n";
		out += "msgid \"" + _po_escape(e.text) + "\"\n";
		out += "msgstr \"\"\n";
	}
	return out;
}

String DialogueLocalisation::make_csv(const PackedStringArray &p_files, const PackedStringArray &p_locales, const Dictionary &p_options) {
	Vector<Entry> entries;
	collect(files_from_array(p_files), entries, true);
	String source = p_options.get("source_locale", String());
	if (source.is_empty()) {
		source = TranslationServer::get_singleton() ? TranslationServer::get_singleton()->get_fallback_locale() : String("en");
	}
	Vector<String> locales;
	locales.push_back(source);
	for (const String &l : p_locales) {
		if (!l.is_empty() && !locales.has(l)) {
			locales.push_back(l);
		}
	}
	// What a translator already wrote is kept: an existing CSV (its text, or the path of it) is read by key.
	HashMap<String, HashMap<String, String>> existing; // key -> locale -> cell
	String old = p_options.get("existing", String());
	if (!old.is_empty() && !old.contains_char('\n') && FileAccess::exists(old)) {
		old = FileAccess::get_file_as_string(old);
	}
	if (!old.is_empty()) {
		const Vector<Vector<String>> rows = _csv_parse(old);
		if (!rows.is_empty()) {
			const Vector<String> &head = rows[0];
			for (int r = 1; r < rows.size(); r++) {
				const Vector<String> &row = rows[r];
				if (row.is_empty() || row[0].is_empty()) {
					continue;
				}
				for (int c = 1; c < head.size() && c < row.size(); c++) {
					if (head[c].begins_with("_") || head[c].begins_with("?")) {
						continue;
					}
					existing[row[0]][head[c]] = row[c];
				}
			}
		}
	}
	Vector<String> head;
	head.push_back("keys");
	for (const String &l : locales) {
		head.push_back(l);
	}
	for (const char *c : { "_kind", "_speaker", "_node", "_context", "_notes", "_source", "_status" }) {
		head.push_back(c);
	}
	String out = _csv_row(head);
	for (const Entry &e : entries) {
		Vector<String> row;
		row.push_back(e.key);
		const String text = _csv_text(e.text);
		HashMap<String, HashMap<String, String>>::Iterator old_row = existing.find(e.key);
		String status;
		if (!old_row) {
			status = existing.is_empty() ? String() : String("new");
		} else {
			HashMap<String, String>::Iterator old_source = old_row->value.find(source);
			if (old_source && old_source->value != text) {
				status = "changed";
			}
		}
		row.push_back(text);
		for (int i = 1; i < locales.size(); i++) {
			String cell;
			if (old_row) {
				HashMap<String, String>::Iterator c = old_row->value.find(locales[i]);
				if (c) {
					cell = c->value;
				}
			}
			row.push_back(cell);
		}
		row.push_back(e.kind);
		row.push_back(e.speaker_name);
		row.push_back(e.node);
		row.push_back(e.context);
		String notes;
		for (const String &n : e.notes) {
			notes += (notes.is_empty() ? "" : " / ") + n;
		}
		row.push_back(notes);
		row.push_back(e.file + ":" + itos(e.line));
		row.push_back(status);
		out += _csv_row(row);
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Recording scripts

namespace {

struct ScriptRow {
	DialogueLocalisation::Entry e;
	String status; // none, placeholder, recorded, final or needs_pickup
	String previous; // what the line said when the snapshot was taken, when it has changed since
	String file_name;
	bool changed = false;
	bool is_new = false;
};

struct ScriptOptions {
	String actor;
	String format = "csv";
	String locale;
	String extension = "wav";
	String title;
	bool choices = false;
	bool pickup = false;
	Ref<DialogueVoiceBank> bank;
	String since_label;
	String since_date;
	Dictionary since_lines;
};

String _sanitise_file(const String &p_name) {
	String out;
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		out += ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') ? c : char32_t('_');
	}
	return out.is_empty() ? String("unnamed") : out;
}

ScriptOptions _script_options(const Dictionary &p_options) {
	ScriptOptions o;
	o.actor = p_options.get("actor", String());
	o.format = String(p_options.get("format", "csv")).to_lower();
	o.locale = p_options.get("locale", String());
	o.extension = p_options.get("extension", "wav");
	o.title = p_options.get("title", String());
	o.choices = p_options.get("choices", false);
	o.bank = _ref_from<DialogueVoiceBank>(p_options.get("voice_bank", Variant()));
	String since = p_options.get("since", String());
	if (!since.is_empty()) {
		if (!since.strip_edges().begins_with("{") && FileAccess::exists(since)) {
			since = FileAccess::get_file_as_string(since);
		}
		const Variant parsed = JSON::parse_string(since);
		if (parsed.get_type() == Variant::DICTIONARY) {
			const Dictionary d = parsed;
			o.pickup = true;
			o.since_label = d.get("label", String());
			o.since_date = d.get("date", String());
			o.since_lines = d.get("lines", Dictionary());
		} else {
			ERR_PRINT("Dialogue: the `since` snapshot could not be read as JSON.");
		}
	}
	return o;
}

Vector<ScriptRow> _script_rows(const PackedStringArray &p_files, const ScriptOptions &p_options) {
	Vector<DialogueLocalisation::Entry> entries;
	DialogueLocalisation::collect(DialogueLocalisation::files_from_array(p_files), entries, p_options.choices);
	Vector<ScriptRow> rows;
	for (const DialogueLocalisation::Entry &e : entries) {
		if (e.kind != "line" && !(p_options.choices && e.kind == "choice")) {
			continue;
		}
		if (!p_options.actor.is_empty() && e.group != p_options.actor && e.speaker_id != p_options.actor) {
			continue;
		}
		ScriptRow r;
		r.e = e;
		r.file_name = (p_options.locale.is_empty() ? String() : p_options.locale + "/") + e.key + "." + p_options.extension;
		bool has_audio = false;
		if (p_options.bank.is_valid()) {
			has_audio = p_options.bank->has_stream(e.key, p_options.locale, !p_options.locale.is_empty());
		}
		r.status = e.vo_status;
		if (r.status.is_empty()) {
			r.status = has_audio ? "recorded" : "none";
		}
		if (p_options.pickup) {
			if (p_options.since_lines.has(e.key)) {
				const Dictionary was = p_options.since_lines[e.key];
				const String was_text = was.get("text", String());
				if (was_text != e.text) {
					r.changed = true;
					r.previous = was_text;
					if (r.status != "none") {
						r.status = "needs_pickup";
					}
				}
			} else {
				r.is_new = true;
			}
			if (!r.changed && !r.is_new) {
				continue; // a pickup sheet holds only what changed
			}
		}
		rows.push_back(r);
	}
	return rows;
}

String _script_csv(const Vector<ScriptRow> &p_rows, const ScriptOptions &p_options) {
	Vector<String> head;
	for (const char *h : { "ID", "File name", "Speaker", "Actor", "Listener", "Line", "Context", "Direction", "Mood", "Node", "Status", "Notes" }) {
		head.push_back(h);
	}
	if (p_options.pickup) {
		head.push_back("Changed");
		head.push_back("Previous line");
	}
	String out = _csv_row(head);
	for (const ScriptRow &r : p_rows) {
		Vector<String> row;
		row.push_back(r.e.key);
		row.push_back(r.file_name);
		row.push_back(r.e.speaker_name);
		row.push_back(r.e.group);
		row.push_back(r.e.listener);
		row.push_back(r.e.text);
		row.push_back(r.e.context);
		row.push_back(r.e.direction);
		row.push_back(r.e.mood);
		row.push_back(r.e.node);
		row.push_back(r.status);
		String notes;
		for (const String &n : r.e.notes) {
			notes += (notes.is_empty() ? "" : " / ") + n;
		}
		row.push_back(notes);
		if (p_options.pickup) {
			row.push_back(r.is_new ? "new" : "changed");
			row.push_back(r.previous);
		}
		out += _csv_row(row);
	}
	return out;
}

String _script_html(const Vector<ScriptRow> &p_rows, const ScriptOptions &p_options, const String &p_default_title) {
	const String title = p_options.title.is_empty() ? p_default_title : p_options.title;
	String out;
	out += "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><title>" + title.xml_escape() + "</title>\n";
	out += "<style>body{font:14px/1.4 sans-serif;margin:2em;color:#222}h1{font-size:1.5em}h2{margin-top:2em;border-bottom:2px solid #444}h3{margin:1.2em 0 .3em;font-size:1em;color:#555}"
		   "table{border-collapse:collapse;width:100%}td,th{border:1px solid #bbb;padding:.3em .5em;vertical-align:top;text-align:left}th{background:#eee}"
		   "tr{page-break-inside:avoid}td.line{font-size:1.1em;width:40%}td.id{font-family:monospace;white-space:nowrap}.meta{color:#666}"
		   ".needs_pickup,.changed{background:#fff3cd}.none{background:#fff}.recorded{background:#e8f5e9}.final{background:#c8e6c9}.placeholder{background:#e3f2fd}"
		   ".prev{color:#888;text-decoration:line-through;display:block}</style></head><body>\n";
	out += "<h1>" + title.xml_escape() + "</h1>\n";
	String meta = vformat("%d line(s)", p_rows.size());
	if (p_options.pickup) {
		meta += " changed since " + (p_options.since_label.is_empty() ? String("the snapshot") : "\"" + p_options.since_label + "\"") + (p_options.since_date.is_empty() ? String() : " (" + p_options.since_date + ")");
	}
	out += "<p class=\"meta\">" + meta.xml_escape() + "</p>\n";
	Vector<String> groups;
	for (const ScriptRow &r : p_rows) {
		if (!groups.has(r.e.group)) {
			groups.push_back(r.e.group);
		}
	}
	for (const String &g : groups) {
		out += "<h2>" + g.xml_escape() + "</h2>\n";
		String node;
		bool open = false;
		for (const ScriptRow &r : p_rows) {
			if (r.e.group != g) {
				continue;
			}
			if (!open || r.e.node != node) {
				if (open) {
					out += "</tbody></table>\n";
				}
				node = r.e.node;
				out += "<h3>" + node.xml_escape() + "</h3>\n<table><thead><tr><th>ID</th><th>File name</th><th>Speaker</th><th>Line</th><th>Direction</th><th>Status</th></tr></thead><tbody>\n";
				open = true;
			}
			String line = r.e.text.xml_escape();
			if (!r.previous.is_empty()) {
				line = "<span class=\"prev\">" + r.previous.xml_escape() + "</span>" + line;
			}
			String direction = r.e.direction;
			if (!r.e.mood.is_empty()) {
				direction = (direction.is_empty() ? String() : direction + "; ") + r.e.mood;
			}
			if (!r.e.listener.is_empty()) {
				direction += (direction.is_empty() ? String() : "; ") + "to " + r.e.listener;
			}
			for (const String &n : r.e.notes) {
				direction += (direction.is_empty() ? String() : "; ") + n;
			}
			out += "<tr class=\"" + r.status + "\"><td class=\"id\">" + r.e.key.xml_escape() + "</td><td class=\"id\">" + r.file_name.xml_escape() + "</td><td>" + r.e.speaker_name.xml_escape() + "</td><td class=\"line\">" + line + "</td><td>" + direction.xml_escape() + "</td><td>" + r.status + (r.is_new ? " (new)" : String()) + "</td></tr>\n";
		}
		if (open) {
			out += "</tbody></table>\n";
		}
	}
	out += "</body></html>\n";
	return out;
}

} // namespace

String DialogueLocalisation::make_recording_script(const PackedStringArray &p_files, const Dictionary &p_options) {
	const ScriptOptions options = _script_options(p_options);
	const Vector<ScriptRow> rows = _script_rows(p_files, options);
	if (options.format == "html") {
		return _script_html(rows, options, options.pickup ? String("Pickup script") : String("Recording script"));
	}
	return _script_csv(rows, options);
}

PackedStringArray DialogueLocalisation::save_recording_scripts(const PackedStringArray &p_files, const String &p_folder, const Dictionary &p_options) {
	PackedStringArray written;
	ScriptOptions options = _script_options(p_options);
	const Vector<ScriptRow> rows = _script_rows(p_files, options);
	Vector<String> groups;
	for (const ScriptRow &r : rows) {
		if (!groups.has(r.e.group)) {
			groups.push_back(r.e.group);
		}
	}
	DirAccess::make_dir_recursive_absolute(p_folder);
	const bool html = options.format == "html";
	for (const String &g : groups) {
		Vector<ScriptRow> mine;
		for (const ScriptRow &r : rows) {
			if (r.e.group == g) {
				mine.push_back(r);
			}
		}
		const String path = p_folder.path_join(_sanitise_file(g) + (options.pickup ? "_pickup" : "") + (html ? ".html" : ".csv"));
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		if (f.is_null()) {
			ERR_PRINT(vformat("Dialogue: could not write %s.", path));
			continue;
		}
		f->store_string(html ? _script_html(mine, options, (options.pickup ? String("Pickup script: ") : String("Recording script: ")) + g) : _script_csv(mine, options));
		f.unref();
		if (!html) {
			// A CSV under res:// is imported as a translation by default, which makes a junk .translation file for each column of the sheet
			// (and crashed a windowed editor on 24 December 2026). The sheet is for people: tell the editor to leave it alone.
			const String import_path = path + ".import";
			if (!FileAccess::exists(import_path)) {
				Ref<FileAccess> imp = FileAccess::open(import_path, FileAccess::WRITE);
				if (imp.is_valid()) {
					imp->store_string("[remap]\n\nimporter=\"keep\"\n");
				}
			}
		}
		written.push_back(path);
	}
	return written;
}

String DialogueLocalisation::make_snapshot(const PackedStringArray &p_files, const String &p_label, const String &p_date) {
	Vector<Entry> entries;
	collect(files_from_array(p_files), entries, true);
	Dictionary lines;
	for (const Entry &e : entries) {
		if (e.kind != "line" && e.kind != "choice") {
			continue;
		}
		Dictionary d;
		d["speaker"] = e.speaker_id;
		d["text"] = e.text;
		lines[e.key] = d;
	}
	Dictionary root;
	root["label"] = p_label;
	root["date"] = p_date.is_empty() ? Time::get_singleton()->get_date_string_from_system() : p_date;
	root["lines"] = lines;
	return JSON::stringify(root, "\t", true);
}

// ---------------------------------------------------------------------------------------------------------------------------
// Reports

static Dictionary _report_row(const DialogueLocalisation::Entry &p_entry, const String &p_severity, const String &p_code, const String &p_locale, const String &p_message) {
	Dictionary d;
	d["file"] = p_entry.file;
	d["line"] = p_entry.line;
	d["column"] = MAX(p_entry.column, 1);
	d["severity"] = p_severity;
	d["code"] = p_code;
	d["message"] = p_message;
	d["id"] = p_entry.key;
	d["locale"] = p_locale;
	d["kind"] = p_entry.kind;
	return d;
}

Array DialogueLocalisation::get_missing_translations(const PackedStringArray &p_files, const PackedStringArray &p_locales) {
	Array out;
	Vector<Entry> entries;
	collect(files_from_array(p_files), entries, true);
	const PackedStringArray locales = p_locales.is_empty() ? get_translation_locales() : p_locales;
	for (const Entry &e : entries) {
		for (const String &l : locales) {
			if (!has_translation(e.key, e.text, l)) {
				out.push_back(_report_row(e, "warning", "translation.missing", l, "No " + l + " translation for `" + e.key + "`."));
			}
		}
	}
	return out;
}

static PackedStringArray _voice_locales(const Ref<DialogueVoiceBank> &p_bank, const PackedStringArray &p_locales) {
	if (!p_locales.is_empty()) {
		return p_locales;
	}
	PackedStringArray locales = p_bank->get_locales();
	if (locales.is_empty()) {
		locales.push_back(p_bank->get_fallback_locale()); // recordings straight in the folder serve every locale
	}
	return locales;
}

static bool _bank_in_use(const Ref<DialogueVoiceBank> &p_bank) {
	if (p_bank->get_folder().is_empty()) {
		return !p_bank->get_streams().is_empty();
	}
	return DirAccess::dir_exists_absolute(p_bank->get_folder()) || !p_bank->get_streams().is_empty();
}

Array DialogueLocalisation::get_missing_voice(const PackedStringArray &p_files, const PackedStringArray &p_locales, const Ref<DialogueVoiceBank> &p_bank, bool p_include_choices) {
	Array out;
	Ref<DialogueVoiceBank> bank = p_bank;
	if (bank.is_null()) {
		bank.instantiate();
	}
	Vector<Entry> entries;
	collect(files_from_array(p_files), entries, p_include_choices);
	const PackedStringArray locales = _voice_locales(bank, p_locales);
	for (const Entry &e : entries) {
		if (e.kind != "line" && !(p_include_choices && e.kind == "choice")) {
			continue;
		}
		if (e.vo_status == "none" || e.vo_status == "silent") {
			continue; // a line written to have no voice
		}
		for (const String &l : locales) {
			if (!bank->has_stream(e.key, l, true)) {
				out.push_back(_report_row(e, "warning", "voice.missing", l, "No " + l + " audio for `" + e.key + "`."));
			}
		}
	}
	return out;
}

Array DialogueLocalisation::get_file_problems(const Ref<DialogueResource> &p_resource, const String &p_path, const String &p_severity, const PackedStringArray &p_locales, bool p_translations, bool p_voice, const Ref<DialogueVoiceBank> &p_bank, bool p_include_choices) {
	Array out;
	if (p_resource.is_null() || p_resource->has_errors()) {
		return out;
	}
	Vector<Entry> entries;
	collect_resource(p_resource, p_path, entries, true);
	Ref<DialogueVoiceBank> bank = p_bank;
	if (bank.is_null()) {
		bank.instantiate();
	}
	const PackedStringArray translation_locales = p_locales.is_empty() ? get_translation_locales() : p_locales;
	const bool check_voice = p_voice && _bank_in_use(bank);
	const PackedStringArray voice_locales = check_voice ? _voice_locales(bank, p_locales) : PackedStringArray();
	for (const Entry &e : entries) {
		if (p_translations && !translation_locales.is_empty()) {
			Vector<String> lacking;
			for (const String &l : translation_locales) {
				if (!has_translation(e.key, e.text, l)) {
					lacking.push_back(l);
				}
			}
			if (!lacking.is_empty()) {
				out.push_back(_report_row(e, p_severity, "translation.missing", _locale_label(lacking), "No translation of `" + e.key + "` for " + _locale_label(lacking) + "."));
			}
		}
		if (check_voice && (e.kind == "line" || (p_include_choices && e.kind == "choice")) && e.vo_status != "none" && e.vo_status != "silent") {
			Vector<String> lacking;
			for (const String &l : voice_locales) {
				if (!bank->has_stream(e.key, l, true)) {
					lacking.push_back(l);
				}
			}
			if (!lacking.is_empty()) {
				out.push_back(_report_row(e, p_severity, "voice.missing", _locale_label(lacking), "No audio for `" + e.key + "` in " + _locale_label(lacking) + "."));
			}
		}
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------

void DialogueLocalisation::_bind_methods() {
	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("get_lines", "files", "include_choices"), &DialogueLocalisation::get_lines, DEFVAL(PackedStringArray()), DEFVAL(true));
	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("fill_line_ids", "files"), &DialogueLocalisation::fill_line_ids, DEFVAL(PackedStringArray()));
	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("get_id_clashes", "resource", "path"), &DialogueLocalisation::get_id_clashes);

	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("translate_line", "line_id", "text", "locale"), &DialogueLocalisation::translate_line, DEFVAL(String()));
	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("has_translation", "line_id", "text", "locale"), &DialogueLocalisation::has_translation);
	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("get_translation_locales"), &DialogueLocalisation::get_translation_locales);
	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("pseudo_localise", "text", "mode"), &DialogueLocalisation::pseudo_localise, DEFVAL(PSEUDO_BOTH));

	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("make_pot", "files", "options"), &DialogueLocalisation::make_pot, DEFVAL(PackedStringArray()), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("make_csv", "files", "locales", "options"), &DialogueLocalisation::make_csv, DEFVAL(PackedStringArray()), DEFVAL(PackedStringArray()), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("make_recording_script", "files", "options"), &DialogueLocalisation::make_recording_script, DEFVAL(PackedStringArray()), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("save_recording_scripts", "files", "folder", "options"), &DialogueLocalisation::save_recording_scripts, DEFVAL(Dictionary()));
	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("make_snapshot", "files", "label", "date"), &DialogueLocalisation::make_snapshot, DEFVAL(PackedStringArray()), DEFVAL(String()), DEFVAL(String()));

	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("get_missing_translations", "files", "locales"), &DialogueLocalisation::get_missing_translations, DEFVAL(PackedStringArray()), DEFVAL(PackedStringArray()));
	ClassDB::bind_static_method("DialogueLocalisation", D_METHOD("get_missing_voice", "files", "locales", "bank", "include_choices"), &DialogueLocalisation::get_missing_voice, DEFVAL(PackedStringArray()), DEFVAL(PackedStringArray()), DEFVAL(Ref<DialogueVoiceBank>()), DEFVAL(false));

	BIND_ENUM_CONSTANT(PSEUDO_OFF);
	BIND_ENUM_CONSTANT(PSEUDO_ACCENTS);
	BIND_ENUM_CONSTANT(PSEUDO_LONG);
	BIND_ENUM_CONSTANT(PSEUDO_BOTH);
}
