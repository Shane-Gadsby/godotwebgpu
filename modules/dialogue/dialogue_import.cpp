/**************************************************************************/
/*  dialogue_import.cpp                                                   */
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

#include "dialogue_import.h"

#include "dialogue_import_internal.h"
#include "dialogue_localisation.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"
#include "core/os/os.h"

using namespace DialogueImportImpl;

// ---------------------------------------------------------------------------------------------------------------------------
// The report

Dictionary DialogueImporter::Item::to_dictionary() const {
	Dictionary d;
	d["file"] = file;
	d["line"] = line;
	d["severity"] = severity;
	d["code"] = code;
	d["what"] = what;
	d["todo"] = todo;
	return d;
}

String DialogueImporter::Item::to_string() const {
	String s = file;
	if (line > 0) {
		s += ":" + itos(line);
	}
	s += ": " + severity + ": " + what;
	if (!todo.is_empty()) {
		s += " What to do: " + todo;
	}
	return s + " [" + code + "]";
}

String DialogueImporter::format_items(const Vector<Item> &p_items, bool p_with_info) {
	String out;
	for (const Item &i : p_items) {
		if (!p_with_info && i.severity == "info") {
			continue;
		}
		out += i.to_string() + "\n";
	}
	return out;
}

int DialogueImporter::count_severity(const Vector<Item> &p_items, const String &p_severity) {
	int n = 0;
	for (const Item &i : p_items) {
		if (i.severity == p_severity) {
			n++;
		}
	}
	return n;
}

void DialogueImportImpl::Out::report(int p_line, const String &p_severity, const String &p_code, const String &p_what, const String &p_todo) {
	Item i;
	i.file = file;
	i.line = p_line;
	i.severity = p_severity;
	i.code = p_code;
	i.what = p_what;
	i.todo = p_todo;
	if (items) {
		items->push_back(i);
	}
}

bool DialogueImportImpl::Out::get_bool(const String &p_key, bool p_default) const {
	return options.has(p_key) ? bool(options[p_key]) : p_default;
}

String DialogueImportImpl::Out::get_string(const String &p_key, const String &p_default) const {
	return options.has(p_key) ? String(options[p_key]) : p_default;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Helpers

String DialogueImportImpl::sanitize_name(const String &p_name) {
	String out;
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
		out += ok ? String::chr(c) : String("_");
	}
	while (out.contains("__")) {
		out = out.replace("__", "_");
	}
	out = out.trim_prefix("_").trim_suffix("_");
	if (out.is_empty()) {
		return "unnamed";
	}
	if (out[0] >= '0' && out[0] <= '9') {
		out = "n_" + out;
	}
	return out;
}

String DialogueImportImpl::sanitize_tag_value(const String &p_value) {
	String out;
	for (int i = 0; i < p_value.length(); i++) {
		const char32_t c = p_value[i];
		out += (c == ' ' || c == '\t' || c == '\n') ? String("_") : String::chr(c);
	}
	return out;
}

Vector<String> DialogueImportImpl::split_args(const String &p_text) {
	Vector<String> out;
	String cur;
	bool in_quote = false;
	bool has = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (in_quote) {
			if (c == '\\' && i + 1 < p_text.length()) {
				cur += String::chr(p_text[++i]);
			} else if (c == '"') {
				in_quote = false;
			} else {
				cur += String::chr(c);
			}
		} else if (c == '"') {
			in_quote = true;
			has = true;
		} else if (c == ' ' || c == '\t') {
			if (has || !cur.is_empty()) {
				out.push_back(cur);
			}
			cur = String();
			has = false;
		} else {
			cur += String::chr(c);
		}
	}
	if (has || !cur.is_empty()) {
		out.push_back(cur);
	}
	return out;
}

Vector<String> DialogueImportImpl::read_lines(const String &p_text) {
	String t = p_text;
	if (t.begins_with(String::chr(0xFEFF))) {
		t = t.substr(1);
	}
	return t.replace("\r\n", "\n").replace("\r", "\n").split("\n", true);
}

bool DialogueImportImpl::speaker_prefix(const String &p_text, String &r_name, String &r_mood, String &r_rest) {
	int p = -1;
	int depth = 0;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == '(') {
			depth++;
		} else if (c == ')') {
			depth--;
		} else if (c == ':' && depth == 0) {
			p = i;
			break;
		}
	}
	if (p <= 0 || (p + 1 < p_text.length() && p_text[p + 1] != ' ' && p_text[p + 1] != '\t')) {
		return false;
	}
	String name = p_text.left(p).strip_edges();
	String mood;
	if (name.ends_with(")")) {
		const int open = name.rfind_char('(');
		if (open > 0) {
			mood = name.substr(open + 1, name.length() - open - 2).strip_edges();
			name = name.left(open).strip_edges();
		}
	}
	if (name.begins_with("\"") && name.ends_with("\"") && name.length() > 1) {
		name = name.substr(1, name.length() - 2);
	}
	if (name.is_empty() || name.length() > 40 || mood.contains_char(':')) {
		return false;
	}
	for (int i = 0; i < name.length(); i++) {
		const char32_t c = name[i];
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == ' ' || c == '-' || c == '\'' || c > 127;
		if (!ok) {
			return false;
		}
	}
	r_name = name;
	r_mood = mood;
	r_rest = p_text.substr(p + 1).strip_edges();
	return true;
}

int DialogueImportImpl::find_matching(const String &p_s, int p_open) {
	const char32_t open = p_s[p_open];
	const char32_t close = open == '(' ? ')' : (open == '[' ? ']' : '}');
	int depth = 0;
	bool in_quote = false;
	for (int i = p_open; i < p_s.length(); i++) {
		const char32_t c = p_s[i];
		if (in_quote) {
			if (c == '\\') {
				i++;
			} else if (c == '"') {
				in_quote = false;
			}
			continue;
		}
		if (c == '"') {
			in_quote = true;
		} else if (c == open) {
			depth++;
		} else if (c == close) {
			depth--;
			if (depth == 0) {
				return i;
			}
		}
	}
	return -1;
}

static bool _is_ident_start(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$' || c == '@' || c > 127;
}

static bool _is_ident_char(char32_t c) {
	return _is_ident_start(c) || (c >= '0' && c <= '9');
}

Vector<Tok> DialogueImportImpl::tokenize(const String &p_text) {
	Vector<Tok> out;
	const int n = p_text.length();
	int i = 0;
	while (i < n) {
		Tok t;
		int s = i;
		while (i < n && (p_text[i] == ' ' || p_text[i] == '\t')) {
			i++;
		}
		t.space = p_text.substr(s, i - s);
		if (i >= n) {
			Tok e;
			e.kind = Tok::END;
			e.space = t.space;
			out.push_back(e);
			return out;
		}
		const char32_t c = p_text[i];
		s = i;
		if (c == '"' || c == '\'') {
			i++;
			while (i < n && p_text[i] != c) {
				if (p_text[i] == '\\') {
					i++;
				}
				i++;
			}
			i = MIN(i + 1, n);
			t.kind = Tok::STRING;
		} else if (c >= '0' && c <= '9') {
			while (i < n && ((p_text[i] >= '0' && p_text[i] <= '9') || p_text[i] == '.')) {
				i++;
			}
			t.kind = Tok::NUMBER;
		} else if (_is_ident_start(c)) {
			i++;
			while (i < n && _is_ident_char(p_text[i])) {
				i++;
			}
			t.kind = Tok::IDENT;
		} else {
			static const char *TWO[] = { "==", "!=", "<=", ">=", "&&", "||", "+=", "-=", "*=", "/=", "->", "++", "--", nullptr };
			int len = 1;
			for (int k = 0; TWO[k]; k++) {
				if (i + 1 < n && p_text[i] == (char32_t)TWO[k][0] && p_text[i + 1] == (char32_t)TWO[k][1]) {
					len = 2;
					break;
				}
			}
			i += len;
			t.kind = Tok::OP;
		}
		t.text = p_text.substr(s, i - s);
		out.push_back(t);
	}
	Tok e;
	e.kind = Tok::END;
	out.push_back(e);
	return out;
}

String DialogueImportImpl::join_tokens(const Vector<Tok> &p_toks) {
	String s;
	for (const Tok &t : p_toks) {
		s += t.space + t.text;
	}
	return s;
}

// ---------------------------------------------------------------------------------------------------------------------------
// The builder

int DialogueImportImpl::Out::add(const At &p_at, Dictionary p_spec) {
	const int id = res->add_statement(p_at.parent, p_at.block, -1, p_spec);
	if (id > 0 && cur_line > 0) {
		source_lines[id] = cur_line;
	}
	return id;
}

int DialogueImportImpl::Out::node(const String &p_name, const String &p_when) {
	Dictionary d;
	d["type"] = "node";
	d["name"] = p_name;
	d["expr"] = p_when;
	return add(At(), d);
}

void DialogueImportImpl::Out::comment(const At &p_at, const String &p_text) {
	Dictionary d;
	d["type"] = "comment";
	d["text"] = p_text.begins_with(" ") ? p_text : " " + p_text;
	add(p_at, d);
}

void DialogueImportImpl::Out::speaker(const String &p_id, const String &p_display, const Dictionary &p_props) {
	if (speakers.has(p_id)) {
		return;
	}
	speakers.insert(p_id);
	res->add_speaker(p_id, p_display, p_props);
}

int DialogueImportImpl::Out::line(const At &p_at, const String &p_speaker, const String &p_text, const String &p_mood, const String &p_cond, const Dictionary &p_tags) {
	Dictionary tags = p_tags;
	if (tags.has("id")) {
		const String id = String(tags["id"]);
		if (id.is_empty() || ids.has(id)) {
			if (!id.is_empty()) {
				warn(cur_line, "import.id_repeated", "The line ID `" + id + "` is used more than once in the source. The later line gets a new ID.", "Translations and recordings are keyed by the ID, so check which of the two lines the old translation belongs to.");
			}
			tags.erase("id");
		} else {
			ids.insert(id);
		}
	}
	Dictionary d;
	d["type"] = "line";
	d["speaker"] = p_speaker;
	d["text"] = p_text;
	d["mood"] = p_mood;
	d["cond"] = p_cond;
	d["tags"] = tags;
	return add(p_at, d);
}

int DialogueImportImpl::Out::choice(const At &p_at, const String &p_text, const String &p_cond, bool p_once, bool p_fallback, const String &p_locked_reason, bool p_locked, const Dictionary &p_tags) {
	const int id = res->add_choice(p_at.parent, p_text, p_at.block, -1);
	if (id <= 0) {
		return 0;
	}
	Dictionary tags = p_tags;
	if (tags.has("id")) {
		const String tid = String(tags["id"]);
		if (tid.is_empty() || ids.has(tid)) {
			if (!tid.is_empty()) {
				warn(cur_line, "import.id_repeated", "The line ID `" + tid + "` is used more than once in the source. The later choice gets a new ID.", "Check which of the two the old translation belongs to.");
			}
			tags.erase("id");
		} else {
			ids.insert(tid);
		}
	}
	Dictionary d;
	d["cond"] = p_cond;
	d["once"] = p_once;
	d["fallback"] = p_fallback;
	d["locked"] = p_locked;
	d["locked_reason"] = p_locked_reason;
	d["tags"] = tags;
	res->update_statement(id, d);
	if (cur_line > 0) {
		source_lines[id] = cur_line;
	}
	return id;
}

int DialogueImportImpl::Out::jump(const At &p_at, const String &p_target) {
	const int id = res->add_jump(p_at.parent, p_target, p_at.block, -1);
	if (id > 0 && cur_line > 0) {
		source_lines[id] = cur_line;
	}
	return id;
}

int DialogueImportImpl::Out::call(const At &p_at, const String &p_target) {
	Dictionary d;
	d["type"] = "call";
	d["target"] = p_target;
	return add(p_at, d);
}

int DialogueImportImpl::Out::set(const At &p_at, const String &p_name, const String &p_op, const String &p_expr) {
	Dictionary d;
	d["type"] = "set";
	d["name"] = p_name;
	d["op"] = p_op;
	d["expr"] = p_expr;
	return add(p_at, d);
}

int DialogueImportImpl::Out::do_expr(const At &p_at, const String &p_expr) {
	Dictionary d;
	d["type"] = "do";
	d["expr"] = p_expr;
	return add(p_at, d);
}

int DialogueImportImpl::Out::cue(const At &p_at, const String &p_name, const Vector<String> &p_args) {
	Dictionary d;
	d["type"] = "cue";
	d["name"] = p_name;
	Array a;
	for (const String &s : p_args) {
		a.push_back(s);
	}
	d["args"] = a;
	return add(p_at, d);
}

int DialogueImportImpl::Out::if_stmt(const At &p_at, const String &p_expr, bool p_elif) {
	Dictionary d;
	d["type"] = "if";
	d["expr"] = p_expr;
	d["elif"] = p_elif;
	return add(p_at, d);
}

int DialogueImportImpl::Out::last_in(const At &p_at) const {
	const PackedInt32Array kids = res->get_children_ids(p_at.parent, p_at.block);
	return kids.is_empty() ? 0 : kids[kids.size() - 1];
}

int DialogueImportImpl::Out::count_in(const At &p_at) const {
	return res->get_children_ids(p_at.parent, p_at.block).size();
}

bool DialogueImportImpl::Out::ends_in_jump(const At &p_at) const {
	const int last = last_in(p_at);
	if (last <= 0) {
		return false;
	}
	return String(res->get_statement(last).get("type", "")) == "jump";
}

void DialogueImportImpl::Out::finish(const String &p_out_path) {
	if (get_bool("assign_ids", true)) {
		String prefix = get_string("id_prefix", String());
		if (prefix.is_empty()) {
			prefix = DialogueLocalisation::unique_prefix(p_out_path, res);
		}
		res->assign_line_ids(prefix);
	}
	// Write, read back and check: what the reader makes of the text must be what was built, and the checker must have nothing to say that a
	// person has to fix. Statement numbers are set to where each one was written, so a problem is traced to the source line it came from.
	DialogueTalk::Tree &tree = res->get_tree_mutable();
	const String text = tree.write_numbered();
	HashMap<int, int> by_out_line;
	for (const KeyValue<int, int> &kv : source_lines) {
		const DialogueTalk::Stmt *s = tree.get(kv.key);
		if (s && s->line > 0 && !by_out_line.has(s->line)) {
			by_out_line[s->line] = kv.value;
		}
	}
	Ref<DialogueResource> back;
	back.instantiate();
	back->set_source(text);
	const Array problems = back->get_problems(false);
	for (int i = 0; i < problems.size(); i++) {
		const Dictionary p = problems[i];
		const String code = p["code"];
		const String sev = p["severity"];
		if (code == "line.no_id" || sev == "info" || code == "node.empty") {
			continue;
		}
		const int out_line = p["line"];
		const int src = by_out_line.has(out_line) ? by_out_line[out_line] : 0;
		const String where = out_line > 0 ? " (line " + itos(out_line) + " of the converted file)" : String();
		String todo = "Fix it in the converted file.";
		if (code == "target.unknown") {
			todo = "The source jumps to a place that is not in this file. Convert the file that has it, or make the node.";
		} else if (code == "expr.syntax") {
			todo = "The source's expression has no Godot Expression form. Rewrite it by hand.";
		} else if (code == "speaker.undeclared") {
			todo = "Add a `speaker` line for it.";
		}
		// Only a file that does not read is an error: a jump into another file, or a name the game provides, is for the reader to see.
		report(src, code.begins_with("parse.") ? "error" : "warning", "check." + code, String(p["message"]) + where, todo);
	}
	// The reader must make the same statements back.
	const Vector<DialogueTalk::Stmt *> built = tree.find_all(DialogueTalk::ST_LINE);
	const Vector<DialogueTalk::Stmt *> read = back->get_tree().find_all(DialogueTalk::ST_LINE);
	if (built.size() != read.size()) {
		error(0, "import.round_trip", "The converted file reads back with " + itos(read.size()) + " lines, not " + itos(built.size()) + ".", "Report this as a bug in the importer, with the source file.");
		return;
	}
	for (int i = 0; i < built.size(); i++) {
		const DialogueTalk::Stmt *a = built[i];
		const DialogueTalk::Stmt *b = read[i];
		bool same = a->text == b->text && a->speaker == b->speaker && a->cond == b->cond && a->tags.size() == b->tags.size();
		if (!same) {
			const int src = source_lines.has(a->id) ? source_lines[a->id] : 0;
			warn(src, "import.text_changed", "The line `" + a->text.left(40) + "` is read back as `" + b->text.left(40) + "`: its last words look like a tag or a modifier (`#word`, `[if ...]`, `[once]`).", "Reword the end of the line, or add a word after it.");
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// Entry points

Vector<String> DialogueImporter::get_format_names() {
	Vector<String> out;
	out.push_back("dialogic");
	out.push_back("yarn");
	out.push_back("ink");
	out.push_back("articy");
	return out;
}

String DialogueImporter::format_for_path(const String &p_path) {
	const String ext = p_path.get_extension().to_lower();
	if (ext == "dtl") {
		return "dialogic";
	}
	if (ext == "yarn") {
		return "yarn";
	}
	if (ext == "ink") {
		return "ink";
	}
	if (ext == "json") {
		return "articy";
	}
	return String();
}

static String _source_extension(const String &p_format) {
	if (p_format == "dialogic") {
		return "dtl";
	}
	if (p_format == "yarn") {
		return "yarn";
	}
	if (p_format == "ink") {
		return "ink";
	}
	return "json";
}

Error DialogueImporter::convert_text(const String &p_format, const String &p_source, const Dictionary &p_options, Ref<DialogueResource> &r_resource, Vector<Item> &r_items) {
	const String format = p_format.to_lower();
	if (!get_format_names().has(format)) {
		Item i;
		i.severity = "error";
		i.code = "import.format";
		i.what = "`" + p_format + "` is not a format the importer knows.";
		i.todo = "Use dialogic, yarn, ink or articy.";
		r_items.push_back(i);
		return ERR_INVALID_PARAMETER;
	}
	Out out;
	out.res.instantiate();
	out.items = &r_items;
	out.options = p_options;
	out.file = p_options.has("file") ? String(p_options["file"]) : String("(source)");
	out.narrator = sanitize_name(out.get_string("narrator", "narrator"));
	Error err = OK;
	if (format == "dialogic") {
		err = import_dialogic(p_source, out);
	} else if (format == "yarn") {
		err = import_yarn(p_source, out);
	} else if (format == "ink") {
		err = import_ink(p_source, out);
	} else {
		err = import_articy(p_source, out);
	}
	if (err == OK) {
		out.finish(out.get_string("out_path", String()).is_empty() ? out.file : out.get_string("out_path", String()));
	}
	r_resource = out.res;
	if (err != OK) {
		return err;
	}
	return count_severity(r_items, "error") > 0 ? ERR_PARSE_ERROR : OK;
}

static void _collect_sources(const String &p_folder, const String &p_ext, Vector<String> &r_files) {
	Ref<DirAccess> dir = DirAccess::open(p_folder);
	if (dir.is_null()) {
		return;
	}
	Vector<String> folders;
	Vector<String> files;
	dir->list_dir_begin();
	String name = dir->get_next();
	while (!name.is_empty()) {
		if (!name.begins_with(".")) {
			if (dir->current_is_dir()) {
				folders.push_back(name);
			} else if (name.get_extension().to_lower() == p_ext) {
				files.push_back(name);
			}
		}
		name = dir->get_next();
	}
	dir->list_dir_end();
	files.sort();
	folders.sort();
	for (const String &f : files) {
		r_files.push_back(p_folder.path_join(f));
	}
	for (const String &f : folders) {
		_collect_sources(p_folder.path_join(f), p_ext, r_files);
	}
}

Error DialogueImporter::convert_path(const String &p_format, const String &p_in, const String &p_out, const Dictionary &p_options, Vector<Item> &r_items, PackedStringArray *r_written) {
	const String format = p_format.to_lower();
	if (!get_format_names().has(format)) {
		Ref<DialogueResource> none;
		return convert_text(format, String(), p_options, none, r_items);
	}
	Vector<String> sources;
	const bool is_folder = DirAccess::dir_exists_absolute(p_in);
	if (is_folder) {
		_collect_sources(p_in, _source_extension(format), sources);
		if (sources.is_empty()) {
			Item i;
			i.file = p_in;
			i.severity = "error";
			i.code = "import.no_files";
			i.what = "There is no ." + _source_extension(format) + " file in this folder.";
			i.todo = "Check the folder and the format.";
			r_items.push_back(i);
			return ERR_FILE_NOT_FOUND;
		}
	} else {
		sources.push_back(p_in);
	}
	Error result = OK;
	for (const String &src : sources) {
		Error err;
		Ref<FileAccess> f = FileAccess::open(src, FileAccess::READ, &err);
		if (f.is_null()) {
			Item i;
			i.file = src;
			i.severity = "error";
			i.code = "import.read";
			i.what = "The file could not be read.";
			i.todo = "Check the path and the permissions.";
			r_items.push_back(i);
			result = ERR_FILE_CANT_READ;
			continue;
		}
		const String text = f->get_as_text();
		String target;
		if (!p_out.is_empty()) {
			if (is_folder) {
				String rel = src.trim_prefix(p_in).trim_prefix("/");
				target = p_out.path_join(rel.get_basename() + ".talk");
			} else if (p_out.get_extension().is_empty() && DirAccess::dir_exists_absolute(p_out)) {
				target = p_out.path_join(src.get_file().get_basename() + ".talk");
			} else {
				target = p_out;
			}
		}
		Dictionary options = p_options;
		options["file"] = src;
		options["out_path"] = target;
		if (format == "dialogic") {
			options["folder"] = src.get_base_dir();
		}
		Ref<DialogueResource> res;
		const Error err2 = convert_text(format, text, options, res, r_items);
		if (err2 != OK) {
			result = err2;
			continue;
		}
		if (!target.is_empty()) {
			DirAccess::make_dir_recursive_absolute(target.get_base_dir());
			Ref<FileAccess> w = FileAccess::open(target, FileAccess::WRITE, &err);
			if (w.is_null()) {
				Item i;
				i.file = target;
				i.severity = "error";
				i.code = "import.write";
				i.what = "The converted file could not be written.";
				i.todo = "Check the folder and the permissions.";
				r_items.push_back(i);
				result = ERR_FILE_CANT_WRITE;
				continue;
			}
			w->store_string(res->get_source());
			if (r_written) {
				r_written->push_back(target);
			}
		}
	}
	return result;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Script API

PackedStringArray DialogueImporter::get_formats() {
	PackedStringArray out;
	for (const String &f : get_format_names()) {
		out.push_back(f);
	}
	return out;
}

String DialogueImporter::get_format_for_path(const String &p_path) {
	return format_for_path(p_path);
}

static Array _items_to_array(const Vector<DialogueImporter::Item> &p_items) {
	Array a;
	for (const DialogueImporter::Item &i : p_items) {
		a.push_back(i.to_dictionary());
	}
	return a;
}

Dictionary DialogueImporter::convert(const String &p_format, const String &p_source, const Dictionary &p_options) {
	Vector<Item> items;
	Ref<DialogueResource> res;
	const Error err = convert_text(p_format, p_source, p_options, res, items);
	Dictionary d;
	d["ok"] = err == OK;
	d["error"] = int(err);
	d["resource"] = res;
	d["source"] = res.is_valid() ? res->get_source() : String();
	d["report"] = _items_to_array(items);
	d["errors"] = count_severity(items, "error");
	d["warnings"] = count_severity(items, "warning");
	return d;
}

Dictionary DialogueImporter::convert_file(const String &p_format, const String &p_in, const String &p_out, const Dictionary &p_options) {
	Vector<Item> items;
	PackedStringArray written;
	const Error err = convert_path(p_format, p_in, p_out, p_options, items, &written);
	Dictionary d;
	d["ok"] = err == OK;
	d["error"] = int(err);
	d["written"] = written;
	d["report"] = _items_to_array(items);
	d["errors"] = count_severity(items, "error");
	d["warnings"] = count_severity(items, "warning");
	return d;
}

String DialogueImporter::format_report(const Array &p_report, bool p_with_info) {
	Vector<Item> items;
	for (int i = 0; i < p_report.size(); i++) {
		const Dictionary d = p_report[i];
		Item it;
		it.file = d.get("file", "");
		it.line = d.get("line", 0);
		it.severity = d.get("severity", "warning");
		it.code = d.get("code", "");
		it.what = d.get("what", "");
		it.todo = d.get("todo", "");
		items.push_back(it);
	}
	return format_items(items, p_with_info);
}

void DialogueImporter::_bind_methods() {
	ClassDB::bind_static_method("DialogueImporter", D_METHOD("get_formats"), &DialogueImporter::get_formats);
	ClassDB::bind_static_method("DialogueImporter", D_METHOD("get_format_for_path", "path"), &DialogueImporter::get_format_for_path);
	ClassDB::bind_static_method("DialogueImporter", D_METHOD("convert", "format", "source", "options"), &DialogueImporter::convert, DEFVAL(Dictionary()));
	ClassDB::bind_static_method("DialogueImporter", D_METHOD("convert_file", "format", "path", "out_path", "options"), &DialogueImporter::convert_file, DEFVAL(String()), DEFVAL(Dictionary()));
	ClassDB::bind_static_method("DialogueImporter", D_METHOD("format_report", "report", "with_info"), &DialogueImporter::format_report, DEFVAL(true));
}

// ---------------------------------------------------------------------------------------------------------------------------
// Command line

int DialogueImporter::run(const List<String> &p_args) {
	bool seen = false;
	Vector<String> positional;
	bool json = false;
	bool all = false;
	bool strict = false;
	Dictionary options;
	for (const List<String>::Element *E = p_args.front(); E; E = E->next()) {
		const String &arg = E->get();
		if (!seen) {
			seen = arg == "--dialogue-import";
			continue;
		}
		if (arg == "--json") {
			json = true;
		} else if (arg == "--all") {
			all = true;
		} else if (arg == "--strict") {
			strict = true;
		} else if (arg == "--no-ids") {
			options["assign_ids"] = false;
		} else if ((arg == "--id-prefix" || arg == "--option") && E->next()) {
			E = E->next();
			if (arg == "--id-prefix") {
				options["id_prefix"] = E->get();
			} else {
				const String kv = E->get();
				const int eq = kv.find_char('=');
				const String key = eq < 0 ? kv : kv.left(eq);
				const String value = eq < 0 ? String("true") : kv.substr(eq + 1);
				if (value == "true" || value == "false") {
					options[key] = value == "true";
				} else {
					options[key] = value;
				}
			}
		} else if (arg == "--path" && E->next()) {
			E = E->next(); // the project, which the engine has read already
		} else if (!arg.begins_with("-")) {
			positional.push_back(arg);
		}
	}
	if (positional.size() < 2) {
		OS::get_singleton()->printerr("--dialogue-import <format> <in> [out]: the format is dialogic, yarn, ink or articy; in is a file or a folder; out is the .talk file (or the folder) to write.\n");
		return 1;
	}
	const String format = positional[0].to_lower();
	if (!get_format_names().has(format)) {
		OS::get_singleton()->printerr("%s", ("--dialogue-import: `" + positional[0] + "` is not a format. Use dialogic, yarn, ink or articy.\n").utf8().get_data());
		return 1;
	}
	Vector<Item> items;
	PackedStringArray written;
	const String out = positional.size() > 2 ? positional[2] : String();
	const Error err = convert_path(format, positional[1], out, options, items, &written);
	const int errors = count_severity(items, "error");
	const int warnings = count_severity(items, "warning");
	if (json) {
		Dictionary d;
		d["ok"] = err == OK;
		d["written"] = written;
		d["errors"] = errors;
		d["warnings"] = warnings;
		d["report"] = _items_to_array(items);
		OS::get_singleton()->print("%s\n", JSON::stringify(d, "  ").utf8().get_data());
	} else {
		for (const String &w : written) {
			OS::get_singleton()->print("wrote %s\n", w.utf8().get_data());
		}
		OS::get_singleton()->print("%s", format_items(items, all).utf8().get_data());
		OS::get_singleton()->print("%d error(s), %d warning(s), %d note(s).\n", errors, warnings, count_severity(items, "info"));
	}
	return (err != OK || errors > 0 || (strict && warnings > 0)) ? 1 : 0;
}

const char *DialogueImporter::get_help() {
	return "Convert another dialogue tool's files to .talk: --dialogue-import <dialogic|yarn|ink|articy> <in> [out]. <in> is a file (.dtl, .yarn, .ink, or an articy:draft .json export) or a folder of them; <out> is the .talk file, or a folder for several. Without <out> nothing is written and the report is all you get. Line IDs the source has are kept; conditions and variables become Godot Expressions. Everything that could not be converted (and every guess) is listed as file:line: severity: what. What to do: ... [code]; --all adds the notes, --json prints JSON, --strict makes a warning fail the run, --no-ids leaves lines without an ID, --id-prefix <abc> sets the prefix of the new IDs, --option key=value sets an importer option (for example variable_scope=Vars). Exit code 1 on an error, an unreadable file or a wrong command line.\n";
}
