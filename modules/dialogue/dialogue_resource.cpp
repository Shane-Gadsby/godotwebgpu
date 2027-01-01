/**************************************************************************/
/*  dialogue_resource.cpp                                                 */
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

#include "dialogue_resource.h"

#include "dialogue_localisation.h"

#include "core/io/file_access.h"
#include "core/object/class_db.h"

using namespace DialogueTalk;

namespace {

// Answers the checker about other files by loading them (the loader caches, so a file is read once).
class ResourceFileInfo : public FileInfoProvider {
public:
	virtual bool lookup(const String &p_from_path, const String &p_file, String &r_path, HashSet<String> &r_nodes) override {
		r_path = DialogueResource::resolve_path(p_from_path, p_file);
		if (r_path.is_empty()) {
			return false;
		}
		Ref<DialogueResource> other = ResourceLoader::load(r_path, "DialogueResource");
		if (other.is_null()) {
			return false;
		}
		const PackedStringArray names = other->get_node_names();
		for (const String &n : names) {
			r_nodes.insert(n);
		}
		const PackedStringArray pools = other->get_pool_names();
		for (const String &n : pools) {
			r_nodes.insert(n);
		}
		return true;
	}
	virtual bool lookup_speakers(const String &p_from_path, const String &p_cast, HashSet<String> &r_speakers) override {
		const String path = DialogueResource::resolve_path(p_from_path, p_cast);
		if (path.is_empty()) {
			return false;
		}
		Ref<DialogueResource> other = ResourceLoader::load(path, "DialogueResource");
		if (other.is_null()) {
			return false;
		}
		const Dictionary speakers = other->get_speakers();
		const Array keys = speakers.keys();
		for (int i = 0; i < keys.size(); i++) {
			r_speakers.insert(String(keys[i]));
		}
		return true;
	}
};

} // namespace

String DialogueResource::resolve_path(const String &p_from_path, const String &p_file) {
	String f = p_file.strip_edges();
	if (f.is_empty()) {
		return p_from_path;
	}
	const bool absolute = f.begins_with("res://") || f.begins_with("user://");
	const bool has_ext = !f.get_extension().is_empty();
	Vector<String> candidates;
	const String dir = p_from_path.is_empty() ? String("res://dialogue") : p_from_path.get_base_dir();
	if (absolute) {
		candidates.push_back(f);
	} else {
		candidates.push_back(dir.path_join(f));
		candidates.push_back(String("res://dialogue").path_join(f));
	}
	for (const String &c : candidates) {
		if (ResourceLoader::exists(c)) {
			return c;
		}
		if (!has_ext && ResourceLoader::exists(c + ".talk")) {
			return c + ".talk";
		}
	}
	return String();
}

String DialogueResource::default_prefix(const String &p_path) {
	String base = p_path.get_file().get_basename().to_lower();
	String out;
	for (int i = 0; i < base.length() && out.length() < 3; i++) {
		const char32_t c = base[i];
		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
			out += c;
		}
	}
	while (out.length() < 3) {
		out += "x";
	}
	return out;
}

void DialogueResource::_edited() {
	tree_newer = true;
	version++;
	emit_changed();
}

Stmt *DialogueResource::_stmt(int p_id, const char *p_what) const {
	Stmt *s = tree.get(p_id);
	ERR_FAIL_NULL_V_MSG(s, nullptr, vformat("Dialogue: there is no %s with the number %d.", p_what, p_id));
	return s;
}

void DialogueResource::set_source(const String &p_source) {
	source_text = p_source;
	tree_newer = false;
	parse_problems.clear();
	tree.parse(p_source, parse_problems);
	version++;
	emit_changed();
}

String DialogueResource::get_source() {
	if (tree_newer) {
		source_text = tree.write_numbered();
		tree_newer = false;
	}
	return source_text;
}

Error DialogueResource::load_file(const String &p_path) {
	Error err;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	if (err != OK) {
		return err;
	}
	set_source(f->get_as_text());
	return OK;
}

bool DialogueResource::has_errors() const {
	for (int i = 0; i < parse_problems.size(); i++) {
		if (parse_problems[i].severity == Diagnostic::SEV_ERROR) {
			return true;
		}
	}
	return false;
}

Vector<Stmt *> DialogueResource::get_entries(const String &p_name) const {
	Vector<Stmt *> out;
	for (uint32_t i = 0; i < tree.root.size(); i++) {
		Stmt *s = tree.root[i];
		if ((s->type == ST_NODE || s->type == ST_POOL) && s->name == p_name) {
			out.push_back(s);
		}
	}
	return out;
}

Stmt *DialogueResource::find_speaker(const String &p_id) const {
	for (uint32_t i = 0; i < tree.root.size(); i++) {
		if (tree.root[i]->type == ST_SPEAKER && tree.root[i]->name == p_id) {
			return tree.root[i];
		}
	}
	// A speaker declared inside a node counts too.
	Vector<Stmt *> all = tree.find_all(ST_SPEAKER);
	for (Stmt *s : all) {
		if (s->name == p_id) {
			return s;
		}
	}
	return nullptr;
}

Vector<String> DialogueResource::get_cast_paths() const {
	Vector<String> out;
	for (uint32_t i = 0; i < tree.root.size(); i++) {
		if (tree.root[i]->type == ST_USE_CAST) {
			out.push_back(tree.root[i]->name);
		}
	}
	return out;
}

bool DialogueResource::is_valid() {
	return !has_errors();
}

Array DialogueResource::get_problems(bool p_check_other_files) {
	Array out;
	Vector<Diagnostic> all = parse_problems;
	ResourceFileInfo info;
	tree.check(get_path(), p_check_other_files ? &info : nullptr, all);
	for (int i = 0; i < all.size(); i++) {
		out.push_back(all[i].to_dictionary(get_path()));
	}
	return out;
}

String DialogueResource::write() {
	return tree.write();
}

void DialogueResource::format() {
	set_source(tree.write());
}

PackedStringArray DialogueResource::get_node_names() const {
	PackedStringArray out;
	for (uint32_t i = 0; i < tree.root.size(); i++) {
		if (tree.root[i]->type == ST_NODE && !out.has(tree.root[i]->name)) {
			out.push_back(tree.root[i]->name);
		}
	}
	return out;
}

PackedStringArray DialogueResource::get_pool_names() const {
	PackedStringArray out;
	for (uint32_t i = 0; i < tree.root.size(); i++) {
		if (tree.root[i]->type == ST_POOL && !out.has(tree.root[i]->name)) {
			out.push_back(tree.root[i]->name);
		}
	}
	return out;
}

bool DialogueResource::has_node(const String &p_name) const {
	return !get_entries(p_name).is_empty();
}

Dictionary DialogueResource::get_speakers() const {
	Dictionary out;
	Vector<Stmt *> all = tree.find_all(ST_SPEAKER);
	for (Stmt *s : all) {
		Dictionary d;
		d["name"] = s->display;
		for (int i = 0; i < s->props.size(); i++) {
			d[s->props[i].key] = s->props[i].value;
		}
		out[s->name] = d;
	}
	return out;
}

PackedStringArray DialogueResource::get_line_ids() const {
	PackedStringArray out;
	Vector<Stmt *> lines = tree.find_all(ST_LINE);
	lines.append_array(tree.find_all(ST_CHOICE));
	for (Stmt *s : lines) {
		const String id = s->get_tag("id");
		if (!id.is_empty()) {
			out.push_back(id);
		}
	}
	return out;
}

PackedStringArray DialogueResource::get_cast_files() const {
	PackedStringArray out;
	const Vector<String> paths = get_cast_paths();
	for (const String &p : paths) {
		out.push_back(p);
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Editing without text

PackedInt32Array DialogueResource::get_children_ids(int p_parent, int p_block) const {
	PackedInt32Array out;
	const Stmt::Block *block = nullptr;
	if (p_parent <= 0) {
		block = p_block == 0 ? &tree.root : nullptr;
	} else {
		Stmt *s = tree.get(p_parent);
		if (s && p_block >= 0 && p_block < (int)s->blocks.size()) {
			block = &s->blocks[p_block];
		}
	}
	if (block) {
		for (uint32_t i = 0; i < block->size(); i++) {
			out.push_back((*block)[i]->id);
		}
	}
	return out;
}

Dictionary DialogueResource::get_statement(int p_id) const {
	Stmt *s = tree.get(p_id);
	return s ? stmt_to_dictionary(s) : Dictionary();
}

int DialogueResource::add_statement(int p_parent, int p_block, int p_index, const Dictionary &p_spec) {
	ERR_FAIL_COND_V_MSG(!p_spec.has("type"), 0, "Dialogue: a statement spec needs a \"type\".");
	bool ok = false;
	const StmtType type = stmt_type_from_name(String(p_spec["type"]), ok);
	ERR_FAIL_COND_V_MSG(!ok, 0, vformat("Dialogue: '%s' is not a statement type.", String(p_spec["type"])));
	Stmt *parent = nullptr;
	if (p_parent > 0) {
		parent = _stmt(p_parent, "parent statement");
		ERR_FAIL_NULL_V(parent, 0);
	}
	Stmt *s = tree.make(type);
	if (type == ST_CHOICE) {
		s->braced = p_spec.get("braced", true);
	}
	stmt_apply_dictionary(s, p_spec);
	if (!p_spec.has("blank_before") && !parent && (type == ST_NODE || type == ST_POOL) && !tree.root.is_empty()) {
		s->blank_before = true;
	}
	if (tree.insert(parent, p_block, p_index, s) != OK) {
		tree.erase_detached(s);
		return 0;
	}
	if (p_spec.has("children")) {
		// Nested specs: an Array of Dictionaries for block 0.
		const Array kids = p_spec["children"];
		for (int i = 0; i < kids.size(); i++) {
			add_statement(s->id, 0, -1, kids[i]);
		}
	}
	const int id = s->id;
	_edited();
	return id;
}

Error DialogueResource::update_statement(int p_id, const Dictionary &p_spec) {
	Stmt *s = _stmt(p_id);
	ERR_FAIL_NULL_V(s, ERR_DOES_NOT_EXIST);
	stmt_apply_dictionary(s, p_spec);
	_edited();
	return OK;
}

Error DialogueResource::remove_statement(int p_id) {
	Stmt *s = _stmt(p_id);
	ERR_FAIL_NULL_V(s, ERR_DOES_NOT_EXIST);
	tree.erase(s);
	_edited();
	return OK;
}

Error DialogueResource::move_statement(int p_id, int p_parent, int p_block, int p_index) {
	Stmt *s = _stmt(p_id);
	ERR_FAIL_NULL_V(s, ERR_DOES_NOT_EXIST);
	Stmt *parent = nullptr;
	if (p_parent > 0) {
		parent = _stmt(p_parent, "parent statement");
		ERR_FAIL_NULL_V(parent, ERR_DOES_NOT_EXIST);
	}
	const Error err = tree.move(s, parent, p_block, p_index);
	if (err == OK) {
		_edited();
	}
	return err;
}

int DialogueResource::find_node_id(const String &p_name) const {
	const Vector<Stmt *> e = get_entries(p_name);
	return e.is_empty() ? 0 : e[0]->id;
}

int DialogueResource::add_node(const String &p_name, const String &p_when, int p_index) {
	Dictionary d;
	d["type"] = "node";
	d["name"] = p_name;
	d["expr"] = p_when;
	return add_statement(0, 0, p_index, d);
}

int DialogueResource::add_pool(const String &p_name, int p_index) {
	Dictionary d;
	d["type"] = "pool";
	d["name"] = p_name;
	return add_statement(0, 0, p_index, d);
}

int DialogueResource::add_speaker(const String &p_id, const String &p_display, const Dictionary &p_props) {
	Dictionary d;
	d["type"] = "speaker";
	d["name"] = p_id;
	d["display"] = p_display;
	d["props"] = p_props;
	// Speakers go above the first node, after the `use` lines and the other speakers.
	int at = 0;
	for (uint32_t i = 0; i < tree.root.size(); i++) {
		if (tree.root[i]->type == ST_NODE || tree.root[i]->type == ST_POOL) {
			break;
		}
		at = i + 1;
	}
	return add_statement(0, 0, at, d);
}

int DialogueResource::add_line(int p_parent, const String &p_speaker, const String &p_text, const String &p_mood, int p_block, int p_index) {
	Dictionary d;
	d["type"] = "line";
	d["speaker"] = p_speaker;
	d["text"] = p_text;
	d["mood"] = p_mood;
	return add_statement(p_parent, p_block, p_index, d);
}

int DialogueResource::add_choice(int p_parent, const String &p_text, int p_block, int p_index) {
	Stmt *parent = p_parent > 0 ? _stmt(p_parent, "parent statement") : nullptr;
	ERR_FAIL_COND_V(p_parent > 0 && !parent, 0);
	Stmt::Block *block = tree.get_block(parent, p_block);
	ERR_FAIL_NULL_V(block, 0);
	// Into the run of choices at the end of the block, or a new one.
	Stmt *group = nullptr;
	if (!block->is_empty() && (*block)[block->size() - 1]->type == ST_CHOICES) {
		group = (*block)[block->size() - 1];
	}
	if (!group) {
		Dictionary g;
		g["type"] = "choices";
		const int gid = add_statement(p_parent, p_block, p_index, g);
		group = tree.get(gid);
	}
	ERR_FAIL_NULL_V(group, 0);
	Dictionary d;
	d["type"] = "choice";
	d["text"] = p_text;
	return add_statement(group->id, 0, -1, d);
}

int DialogueResource::add_jump(int p_parent, const String &p_target, int p_block, int p_index) {
	Dictionary d;
	d["type"] = "jump";
	d["target"] = p_target;
	return add_statement(p_parent, p_block, p_index, d);
}

int DialogueResource::rename_node(const String &p_old, const String &p_new) {
	ERR_FAIL_COND_V_MSG(!is_identifier(p_new), -1, "Dialogue: a node name is letters, digits and underscores, and does not start with a digit.");
	const int n = tree.rename_target(p_old, p_new);
	_edited();
	return n;
}

int DialogueResource::assign_line_ids(const String &p_prefix) {
	// With no prefix given, the file keeps the one its IDs have, and a new file gets one no other file of the project uses.
	const int n = tree.assign_line_ids(p_prefix.is_empty() ? DialogueLocalisation::unique_prefix(get_path(), Ref<DialogueResource>(this)) : p_prefix);
	if (n > 0) {
		_edited();
	}
	return n;
}

void DialogueResource::set_node_position(const String &p_name, const Vector2 &p_position) {
	tree.set_layout(p_name, p_position.x, p_position.y);
	_edited();
}

Vector2 DialogueResource::get_node_position(const String &p_name) const {
	double x = 0.0, y = 0.0;
	bool found = false;
	tree.get_layout(p_name, x, y, found);
	return Vector2(x, y);
}

bool DialogueResource::has_node_position(const String &p_name) const {
	double x = 0.0, y = 0.0;
	bool found = false;
	tree.get_layout(p_name, x, y, found);
	return found;
}

Dictionary DialogueResource::get_node_positions() const {
	Dictionary d;
	for (int i = 0; i < tree.layout.size(); i++) {
		d[tree.layout[i].name] = Vector2(tree.layout[i].x, tree.layout[i].y);
	}
	return d;
}

void DialogueResource::remove_node_position(const String &p_name) {
	tree.remove_layout(p_name);
	_edited();
}

void DialogueResource::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_source", "source"), &DialogueResource::set_source);
	ClassDB::bind_method(D_METHOD("get_source"), &DialogueResource::get_source);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "source", PROPERTY_HINT_MULTILINE_TEXT), "set_source", "get_source");

	ClassDB::bind_method(D_METHOD("is_valid"), &DialogueResource::is_valid);
	ClassDB::bind_method(D_METHOD("get_problems", "check_other_files"), &DialogueResource::get_problems, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("write"), &DialogueResource::write);
	ClassDB::bind_method(D_METHOD("format"), &DialogueResource::format);
	ClassDB::bind_method(D_METHOD("get_node_names"), &DialogueResource::get_node_names);
	ClassDB::bind_method(D_METHOD("get_pool_names"), &DialogueResource::get_pool_names);
	ClassDB::bind_method(D_METHOD("has_node", "name"), &DialogueResource::has_node);
	ClassDB::bind_method(D_METHOD("get_speakers"), &DialogueResource::get_speakers);
	ClassDB::bind_method(D_METHOD("get_line_ids"), &DialogueResource::get_line_ids);
	ClassDB::bind_method(D_METHOD("get_cast_files"), &DialogueResource::get_cast_files);

	ClassDB::bind_method(D_METHOD("get_children_ids", "parent", "block"), &DialogueResource::get_children_ids, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_statement", "id"), &DialogueResource::get_statement);
	ClassDB::bind_method(D_METHOD("add_statement", "parent", "block", "index", "spec"), &DialogueResource::add_statement);
	ClassDB::bind_method(D_METHOD("update_statement", "id", "spec"), &DialogueResource::update_statement);
	ClassDB::bind_method(D_METHOD("remove_statement", "id"), &DialogueResource::remove_statement);
	ClassDB::bind_method(D_METHOD("move_statement", "id", "parent", "block", "index"), &DialogueResource::move_statement);
	ClassDB::bind_method(D_METHOD("find_node_id", "name"), &DialogueResource::find_node_id);
	ClassDB::bind_method(D_METHOD("add_node", "name", "when", "index"), &DialogueResource::add_node, DEFVAL(String()), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("add_pool", "name", "index"), &DialogueResource::add_pool, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("add_speaker", "id", "display_name", "props"), &DialogueResource::add_speaker, DEFVAL(String()), DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("add_line", "parent", "speaker", "text", "mood", "block", "index"), &DialogueResource::add_line, DEFVAL(String()), DEFVAL(0), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("add_choice", "parent", "text", "block", "index"), &DialogueResource::add_choice, DEFVAL(0), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("add_jump", "parent", "target", "block", "index"), &DialogueResource::add_jump, DEFVAL(0), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("rename_node", "old_name", "new_name"), &DialogueResource::rename_node);
	ClassDB::bind_method(D_METHOD("assign_line_ids", "prefix"), &DialogueResource::assign_line_ids, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("set_node_position", "name", "position"), &DialogueResource::set_node_position);
	ClassDB::bind_method(D_METHOD("get_node_position", "name"), &DialogueResource::get_node_position);
	ClassDB::bind_method(D_METHOD("has_node_position", "name"), &DialogueResource::has_node_position);
	ClassDB::bind_method(D_METHOD("get_node_positions"), &DialogueResource::get_node_positions);
	ClassDB::bind_method(D_METHOD("remove_node_position", "name"), &DialogueResource::remove_node_position);
}

// ---------------------------------------------------------------------------------------------------------------------------

Ref<Resource> ResourceFormatLoaderDialogue::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	if (r_error) {
		*r_error = ERR_FILE_CANT_OPEN;
	}
	if (!FileAccess::exists(p_path)) {
		if (r_error) {
			*r_error = ERR_FILE_NOT_FOUND;
		}
		return Ref<Resource>();
	}
	Ref<DialogueResource> res;
	res.instantiate();
	// No set_path_cache() here: the loader sets the path itself.
	res->set_source(FileAccess::get_file_as_string(p_path));
	if (r_error) {
		*r_error = OK;
	}
	return res;
}

void ResourceFormatLoaderDialogue::get_recognized_extensions(List<String> *r_extensions) const {
	r_extensions->push_back("talk");
	r_extensions->push_back("cast");
}

bool ResourceFormatLoaderDialogue::handles_type(const String &p_type) const {
	return p_type == "DialogueResource";
}

String ResourceFormatLoaderDialogue::get_resource_type(const String &p_path) const {
	const String ext = p_path.get_extension().to_lower();
	return (ext == "talk" || ext == "cast") ? "DialogueResource" : "";
}

Error ResourceFormatSaverDialogue::save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags) {
	Ref<DialogueResource> res = p_resource;
	ERR_FAIL_COND_V(res.is_null(), ERR_INVALID_PARAMETER);
	Error err;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Cannot save '%s'.", p_path));
	file->store_string(res->get_source());
	if (file->get_error() != OK && file->get_error() != ERR_FILE_EOF) {
		return ERR_CANT_CREATE;
	}
	return OK;
}

void ResourceFormatSaverDialogue::get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *r_extensions) const {
	if (Object::cast_to<DialogueResource>(*p_resource)) {
		r_extensions->push_back("talk");
		r_extensions->push_back("cast");
	}
}

bool ResourceFormatSaverDialogue::recognize(const Ref<Resource> &p_resource) const {
	return Object::cast_to<DialogueResource>(*p_resource) != nullptr;
}
