/**************************************************************************/
/*  dialogue_resource.h                                                   */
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

#include "dialogue_tree.h"

#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"

// A `.talk` conversation (or a `.cast` file of shared speakers): the file's text and its tree. The text is the truth. Everything a
// graph editor does goes through the edit methods below, which change the tree; `source` then reads as the tree written back out.
class DialogueResource : public Resource {
	GDCLASS(DialogueResource, Resource);

	DialogueTalk::Tree tree;
	Vector<DialogueTalk::Diagnostic> parse_problems;
	String source_text;
	bool tree_newer = false; // The tree was edited since source_text was made.
	int version = 0;

	void _edited();
	DialogueTalk::Stmt *_stmt(int p_id, const char *p_what = "statement") const;

protected:
	static void _bind_methods();

public:
	// The file a jump or call names, from the file at p_from_path: `keeper_hall` is `keeper_hall.talk` beside the file or in
	// res://dialogue/, `res://x/y.talk` and `sub/y.talk` are paths. Empty when it is not there.
	static String resolve_path(const String &p_from_path, const String &p_file);
	static String default_prefix(const String &p_path);

	void set_source(const String &p_source);
	String get_source();
	Error load_file(const String &p_path);

	const DialogueTalk::Tree &get_tree() const { return tree; }
	DialogueTalk::Tree &get_tree_mutable() { return tree; }
	int get_version() const { return version; }
	bool has_errors() const;

	// What the runner reads.
	Vector<DialogueTalk::Stmt *> get_entries(const String &p_name) const; // Nodes and pools of that name, in file order.
	DialogueTalk::Stmt *find_speaker(const String &p_id) const;
	Vector<String> get_cast_paths() const;

	// Script API
	bool is_valid();
	Array get_problems(bool p_check_other_files = true);
	String write();
	void format();
	PackedStringArray get_node_names() const;
	PackedStringArray get_pool_names() const;
	bool has_node(const String &p_name) const;
	Dictionary get_speakers() const;
	PackedStringArray get_line_ids() const;
	PackedStringArray get_cast_files() const;

	// Editing without text
	PackedInt32Array get_children_ids(int p_parent, int p_block = 0) const;
	Dictionary get_statement(int p_id) const;
	int add_statement(int p_parent, int p_block, int p_index, const Dictionary &p_spec);
	Error update_statement(int p_id, const Dictionary &p_spec);
	Error remove_statement(int p_id);
	Error move_statement(int p_id, int p_parent, int p_block, int p_index);
	int find_node_id(const String &p_name) const;
	int add_node(const String &p_name, const String &p_when = String(), int p_index = -1);
	int add_pool(const String &p_name, int p_index = -1);
	int add_speaker(const String &p_id, const String &p_display = String(), const Dictionary &p_props = Dictionary());
	int add_line(int p_parent, const String &p_speaker, const String &p_text, const String &p_mood = String(), int p_block = 0, int p_index = -1);
	int add_choice(int p_parent, const String &p_text, int p_block = 0, int p_index = -1);
	int add_jump(int p_parent, const String &p_target, int p_block = 0, int p_index = -1);
	int rename_node(const String &p_old, const String &p_new);
	int assign_line_ids(const String &p_prefix = String());
	void set_node_position(const String &p_name, const Vector2 &p_position);
	Vector2 get_node_position(const String &p_name) const;
	bool has_node_position(const String &p_name) const;
	Dictionary get_node_positions() const;
	void remove_node_position(const String &p_name);

	DialogueResource() {}
};

class ResourceFormatLoaderDialogue : public ResourceFormatLoader {
	GDCLASS(ResourceFormatLoaderDialogue, ResourceFormatLoader);

public:
	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override;
	virtual void get_recognized_extensions(List<String> *r_extensions) const override;
	virtual bool handles_type(const String &p_type) const override;
	virtual String get_resource_type(const String &p_path) const override;
};

class ResourceFormatSaverDialogue : public ResourceFormatSaver {
	GDCLASS(ResourceFormatSaverDialogue, ResourceFormatSaver);

public:
	virtual Error save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags = 0) override;
	virtual void get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *r_extensions) const override;
	virtual bool recognize(const Ref<Resource> &p_resource) const override;
};
