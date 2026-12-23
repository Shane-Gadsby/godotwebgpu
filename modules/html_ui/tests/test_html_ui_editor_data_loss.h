/**************************************************************************/
/*  test_html_ui_editor_data_loss.h                                       */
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

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/os/os.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/dialogs.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/editor/html_ui_styles_pane.h"
#include "modules/html_ui/editor/style_files.h"
#include "modules/html_ui/editor/text_merge.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"

// The UI screen loses no work (task 618): an undo or redo keeps what was typed in the Source view since, a write keeps what another
// program or the script editor's unsaved buffer changed in the file, a page with an unsaved script editor buffer is read from the
// buffer, and the Source view shows that it is unsaved and is saved by Save, Run and opening another file.
// The undo history itself needs a whole editor (tests/html_ui_data_loss/run.sh); what it calls, apply_step(), is called here.

namespace TestHtmlUIEditorDataLoss {

using namespace HtmlUI;

static const char *PAGE = "<!DOCTYPE html>\n"
						  "<html>\n"
						  "<head>\n"
						  "<style>\n"
						  "\t#a { color: red; }\n"
						  "\t#b { color: blue; }\n"
						  "</style>\n"
						  "</head>\n"
						  "<body>\n"
						  "<p id=\"a\">One</p>\n"
						  "<p id=\"b\">Two</p>\n"
						  "</body>\n"
						  "</html>\n";

static void write_text(const String &p_path, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

static String read_text(const String &p_path) {
	return FileAccess::get_file_as_string(p_path);
}

static Dictionary one(const String &p_file, const String &p_text) {
	Dictionary d;
	d[p_file] = p_text;
	return d;
}

// An editor on a page of the user folder, as the Styles pane edits it.
struct Fixture {
	String page;
	HtmlUIEditor *editor = nullptr;

	Fixture(const String &p_name, const String &p_buffer = String()) {
		TestHtmlUIUserDir::ensure();
		DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_data_loss"));
		page = "user://html_ui_data_loss/" + p_name + ".html";
		write_text(page, PAGE);
		HtmlUIStyleFiles::test_unsaved_buffers().clear();
		if (!p_buffer.is_empty()) {
			HtmlUIStyleFiles::test_unsaved_buffers()[page] = p_buffer; // The script editor has the page open, with typing not saved.
		}
		editor = memnew(HtmlUIEditor);
		SceneTree::get_singleton()->get_root()->add_child(editor);
		editor->test_attach_docks(); // Source is a dock of the bottom panel (task 733): in the tree, its code editor is active, as when its tab shows.
		editor->set_size(Size2(1200, 800));
		Ref<Resource> doc;
		doc.instantiate();
		doc->set_path(page, true);
		editor->edit_document(doc);
	}
	~Fixture() {
		editor->clear_document();
		SceneTree::get_singleton()->get_root()->remove_child(editor);
		editor->test_detach_docks();
		memdelete(editor);
		HtmlUIStyleFiles::test_unsaved_buffers().clear();
	}
	// An edit of the Styles pane (one undo step), and the file's text after it.
	String style_step(const String &p_selector, const String &p_value) {
		const HtmlSourceTree &tree = editor->get_source_tree();
		Vector<int> elements;
		tree.get_elements(elements);
		int node = -1;
		for (int n : elements) {
			const HtmlSourceNode::Attr *id = tree.get(n).find_attribute("id");
			if (id && id->value == p_selector.substr(1)) {
				node = n;
			}
		}
		REQUIRE(node > 0);
		editor->test_select_node(node);
		REQUIRE(editor->get_styles_pane()->test_set_value(p_selector, "color", p_value));
		return read_text(page);
	}
	// "One" of the first paragraph typed over, in the Source view.
	void retype_one(const String &p_text) {
		CodeEdit *code = editor->get_code_edit();
		code->select(9, 10, 9, 13);
		code->insert_text_at_caret(p_text);
		MessageQueue::get_singleton()->flush();
	}
	// Typing in the Source view, at the start of a line.
	void type_at_line(int p_line, const String &p_text) {
		CodeEdit *code = editor->get_code_edit();
		code->set_caret_line(p_line);
		code->set_caret_column(0);
		code->insert_text_at_caret(p_text);
		MessageQueue::get_singleton()->flush();
	}
};

// ---- The merge ----

TEST_CASE("[HtmlUI][EditorTools] a three-way text merge keeps changes in different places and refuses the same lines") {
	const String base = "a\nb\nc\nd\ne\n";
	String out;
	// Different places: both kept.
	REQUIRE(TextMerge::merge3(base, "a\nB\nc\nd\ne\n", "a\nb\nc\nd\nE\n", out));
	CHECK(out == "a\nB\nc\nd\nE\n");
	// An insert on one side, a change on the other.
	REQUIRE(TextMerge::merge3(base, "x\na\nb\nc\nd\ne\n", "a\nb\nc\nD\ne\n", out));
	CHECK(out == "x\na\nb\nc\nD\ne\n");
	// Neighbouring lines are different places.
	REQUIRE(TextMerge::merge3(base, "a\nB\nc\nd\ne\n", "a\nb\nC\nd\ne\n", out));
	CHECK(out == "a\nB\nC\nd\ne\n");
	// A line removed on one side.
	REQUIRE(TextMerge::merge3(base, "a\nc\nd\ne\n", "a\nb\nc\nd\nE\n", out));
	CHECK(out == "a\nc\nd\nE\n");
	// The same change on both sides is made once.
	REQUIRE(TextMerge::merge3(base, "a\nB\nc\nd\ne\n", "a\nB\nc\nd\ne\n", out));
	CHECK(out == "a\nB\nc\nd\ne\n");
	REQUIRE(TextMerge::merge3(base, "a\nB\nc\nd\ne\nF\n", "a\nB\nc\nd\ne\n", out));
	CHECK(out == "a\nB\nc\nd\ne\nF\n");
	// Nothing changed on one side.
	REQUIRE(TextMerge::merge3(base, base, "a\nb\nc\nd\nE\n", out));
	CHECK(out == "a\nb\nc\nd\nE\n");
	REQUIRE(TextMerge::merge3(base, "a\nB\nc\nd\ne\n", base, out));
	CHECK(out == "a\nB\nc\nd\ne\n");
	// The same line changed two ways, or a line changed and removed: no merge, and the result is left alone.
	out = "untouched";
	CHECK_FALSE(TextMerge::merge3(base, "a\nB\nc\nd\ne\n", "a\nbb\nc\nd\ne\n", out));
	CHECK_FALSE(TextMerge::merge3(base, "a\nB\nc\nd\ne\n", "a\nc\nd\ne\n", out));
	CHECK_FALSE(TextMerge::merge3(base, "a\nb\nX\nc\nd\ne\n", "a\nb\nY\nc\nd\ne\n", out));
	CHECK(out == "untouched");
	// Lines far apart in a long text.
	String long_base;
	String long_ours;
	String long_theirs;
	for (int i = 0; i < 500; i++) {
		long_base += vformat("line %d\n", i);
		long_ours += i == 10 ? "ours\n" : vformat("line %d\n", i);
		long_theirs += i == 490 ? "theirs\n" : vformat("line %d\n", i);
	}
	REQUIRE(TextMerge::merge3(long_base, long_ours, long_theirs, out));
	CHECK(out == long_base.replace("line 10\n", "ours\n").replace("line 490\n", "theirs\n"));
}

TEST_CASE("[HtmlUI][EditorTools] the side by side rows pair changed lines, keep lines only one side has, and rebuild both texts (task 676)") {
	const Vector<TextMerge::DiffRow> same = TextMerge::diff_rows("a\nb", "a\nb");
	REQUIRE(same.size() == 2);
	CHECK(same[0].kind == TextMerge::DiffRow::SAME);
	CHECK(same[1].kind == TextMerge::DiffRow::SAME);
	// One line changed, one added on the right, one only on the left.
	const String left = "a\nb\nc\nd";
	const String right = "a\nB\nc\nnew\nd\n";
	const Vector<TextMerge::DiffRow> rows = TextMerge::diff_rows(left, right);
	String rebuilt_left;
	String rebuilt_right;
	int changed = 0;
	int right_only = 0;
	for (int i = 0; i < rows.size(); i++) {
		changed += rows[i].kind == TextMerge::DiffRow::CHANGED ? 1 : 0;
		right_only += rows[i].kind == TextMerge::DiffRow::RIGHT_ONLY ? 1 : 0;
		if (rows[i].kind != TextMerge::DiffRow::RIGHT_ONLY) {
			rebuilt_left += (rebuilt_left.is_empty() ? "" : "\n") + rows[i].left;
		}
		if (rows[i].kind != TextMerge::DiffRow::LEFT_ONLY) {
			rebuilt_right += (rebuilt_right.is_empty() ? "" : "\n") + rows[i].right;
		}
	}
	CHECK(changed == 1);
	CHECK(right_only == 2); // "new" and the empty line after the last newline.
	CHECK(rebuilt_left == left);
	CHECK(rebuilt_right == right);
	// A line only on the left.
	const Vector<TextMerge::DiffRow> removed = TextMerge::diff_rows("a\nb\nc", "a\nc");
	REQUIRE(removed.size() == 3);
	CHECK(removed[1].kind == TextMerge::DiffRow::LEFT_ONLY);
	CHECK(removed[1].left == "b");
	CHECK(removed[1].right.is_empty());
}

// ---- Undo and redo keep the typing ----

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] undoing a Styles step keeps what was typed in the Source view since (task 618)") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	Fixture f("undo_typing");
	const String before = read_text(f.page);
	const String after = f.style_step("#a", "green");
	REQUIRE(after == before.replace("#a { color: red; }", "#a { color: green; }"));
	CHECK(f.editor->get_code_edit()->get_text() == after);

	// Typed, not saved yet: the 1 second timer has not fired.
	f.type_at_line(0, "<!-- typed -->\n");
	const String typed = "<!-- typed -->\n" + after;
	REQUIRE(f.editor->get_code_edit()->get_text() == typed);

	// Undo: what the history calls.
	CHECK(f.editor->apply_step(one(f.page, before), one(f.page, after)));
	CHECK(f.editor->get_code_edit()->get_text() == "<!-- typed -->\n" + before);
	f.editor->flush_save();
	CHECK(read_text(f.page) == "<!-- typed -->\n" + before);

	// Redo: the step again, the typing still there.
	CHECK(f.editor->apply_step(one(f.page, after), one(f.page, before)));
	CHECK(f.editor->get_code_edit()->get_text() == typed);
	f.editor->flush_save();
	CHECK(read_text(f.page) == typed);
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] undoing past typing that was already saved keeps it, and typing on the step's own line is refused, not lost (task 618)") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	Fixture f("undo_saved_typing");
	const String before = read_text(f.page);
	const String after = f.style_step("#a", "green");
	// Typed far from the step and saved by the timer.
	f.type_at_line(9, "<p id=\"c\">Three</p>\n");
	f.editor->flush_save();
	const String saved = read_text(f.page);
	REQUIRE(saved.contains("Three"));
	CHECK(f.editor->apply_step(one(f.page, before), one(f.page, after)));
	f.editor->flush_save();
	CHECK(read_text(f.page) == before.replace("<p id=\"a\">One</p>\n", "<p id=\"c\">Three</p>\n<p id=\"a\">One</p>\n"));

	// Typing on the line the step changed: nothing can be told which text is right, so the undo is not made and the typing stays.
	Fixture g("undo_same_line");
	const String g_before = read_text(g.page);
	const String g_after = g.style_step("#a", "green");
	CodeEdit *code = g.editor->get_code_edit();
	code->set_text(g_after.replace("#a { color: green; }", "#a { color: green; margin: 1px; }"));
	MessageQueue::get_singleton()->flush();
	const String typed = code->get_text();
	CHECK_FALSE(g.editor->apply_step(one(g.page, g_before), one(g.page, g_after)));
	CHECK(code->get_text() == typed);
}

// ---- Changes made outside the editor ----

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] a Styles step and an undo keep a change another program made to the open file (task 618)") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	Fixture f("outside_write");
	const String before = read_text(f.page);
	// Another editor adds a paragraph; the editor has not heard of it.
	const String outside = before.replace("</body>", "<p id=\"c\">From outside</p>\n</body>");
	write_text(f.page, outside);

	const String after = f.style_step("#a", "green");
	CHECK(after.contains("#a { color: green; }"));
	CHECK(after.contains("From outside"));
	CHECK(f.editor->get_code_edit()->get_text() == after);

	// Another program changes the file again, then the step is undone (the step has the texts it was made from, not the file's).
	const String outside_again = after.replace("<head>", "<head>\n<meta charset=\"utf-8\">");
	write_text(f.page, outside_again);
	CHECK(f.editor->apply_step(one(f.page, before), one(f.page, before.replace("#a { color: red; }", "#a { color: green; }"))));
	const String undone = read_text(f.page);
	CHECK(undone.contains("#a { color: red; }"));
	CHECK(undone.contains("From outside"));
	CHECK(undone.contains("<meta charset"));
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] the Source view's save merges with a change made to the file meanwhile, and asks only when the same lines changed (task 618)") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	Fixture f("outside_save");
	const String start = read_text(f.page);
	// Typed in the Source view, then another program writes elsewhere in the file, then the timer fires.
	f.type_at_line(0, "<!-- typed -->\n");
	write_text(f.page, start.replace("</body>", "<p id=\"c\">From outside</p>\n</body>"));
	f.editor->flush_save();
	CHECK(read_text(f.page) == "<!-- typed -->\n" + start.replace("</body>", "<p id=\"c\">From outside</p>\n</body>"));
	CHECK_FALSE(f.editor->has_external_clash());

	// The file is reported changed while typing is waiting: the typing stays, and is saved with the change.
	Fixture g("outside_noticed");
	const String g_start = read_text(g.page);
	g.type_at_line(0, "<!-- typed -->\n");
	const String g_outside = g_start.replace("</body>", "<p id=\"c\">From outside</p>\n</body>");
	write_text(g.page, g_outside);
	PackedStringArray changed;
	changed.push_back(g.page);
	g.editor->test_file_changed(changed);
	CHECK(g.editor->get_code_edit()->get_text() == "<!-- typed -->\n" + g_outside);
	g.editor->flush_save();
	CHECK(read_text(g.page) == "<!-- typed -->\n" + g_outside);

	// The same lines changed on both sides: the editor asks, and neither text is lost before the user says.
	Fixture h("outside_clash");
	const String h_start = read_text(h.page);
	h.retype_one("Mine");
	const String h_outside = h_start.replace("One", "Theirs");
	write_text(h.page, h_outside);
	h.editor->flush_save();
	CHECK(h.editor->has_external_clash());
	CHECK(read_text(h.page) == h_outside);
	CHECK(h.editor->get_code_edit()->get_text() == h_start.replace("One", "Mine"));
	// Keep mine: the file gets the Source view's text.
	h.editor->resolve_external_clash(true);
	CHECK_FALSE(h.editor->has_external_clash());
	CHECK(read_text(h.page) == h_start.replace("One", "Mine"));

	// Load from disk: the Source view shows the file.
	Fixture k("outside_clash_reload");
	const String k_start = read_text(k.page);
	k.retype_one("Mine");
	write_text(k.page, k_start.replace("One", "Theirs"));
	k.editor->flush_save();
	REQUIRE(k.editor->has_external_clash());
	k.editor->resolve_external_clash(false);
	CHECK(k.editor->get_code_edit()->get_text() == k_start.replace("One", "Theirs"));
	CHECK(read_text(k.page) == k_start.replace("One", "Theirs"));
	CHECK_FALSE(k.editor->has_unsaved_source());
}

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] closing the outside-change dialog keeps the typing and writes nothing, and the differences show both texts (task 676)") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	Fixture f("clash_esc");
	const String start = read_text(f.page);
	f.retype_one("Mine");
	const String outside = start.replace("One", "Theirs");
	write_text(f.page, outside);
	f.editor->flush_save();
	REQUIRE(f.editor->has_external_clash());
	const Array found = f.editor->find_children("*", "ConfirmationDialog", true, false);
	REQUIRE(found.size() == 1);
	Object *found_object = found[0];
	AcceptDialog *dialog = Object::cast_to<AcceptDialog>(found_object);
	REQUIRE(dialog);

	// Esc and the close button both emit "canceled" on an AcceptDialog.
	dialog->emit_signal("canceled");
	CHECK(f.editor->has_external_clash());
	CHECK(f.editor->get_code_edit()->get_text() == start.replace("One", "Mine"));
	CHECK(f.editor->has_unsaved_source());
	f.editor->flush_save();
	CHECK(read_text(f.page) == outside);

	// The differences have your text on one side and the file's on the other.
	f.editor->show_external_differences(true);
	Dictionary d = f.editor->get_external_differences();
	CHECK(bool(d["visible"]));
	CHECK(String(d["mine"]).contains("Mine"));
	CHECK_FALSE(String(d["mine"]).contains("Theirs"));
	CHECK(String(d["disk"]).contains("Theirs"));
	CHECK_FALSE(String(d["disk"]).contains("Mine"));
	CHECK(f.editor->get_code_edit()->get_text() == start.replace("One", "Mine"));
	f.editor->show_external_differences(false);
	CHECK_FALSE(bool(f.editor->get_external_differences()["visible"]));

	// Load from disk is its own button, and drops the typing.
	dialog->emit_signal("custom_action", "load");
	CHECK_FALSE(f.editor->has_external_clash());
	CHECK(f.editor->get_code_edit()->get_text() == outside);
}

// ---- A page with unsaved changes in the script editor ----

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] a page with unsaved changes in the script editor is read from the buffer and written into it without losing them (task 618)") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	// The script editor has the page open with a paragraph typed that is not saved to the file.
	const String buffer = String(PAGE).replace("</body>", "<p id=\"c\">Typed in the script editor</p>\n</body>");
	Fixture f("buffer", buffer);
	// What the editor shows and patches is the buffer.
	CHECK(f.editor->get_source() == buffer);
	CHECK(f.editor->get_code_edit()->get_text() == buffer);

	// A Styles edit goes into the buffer, with the typed paragraph, and the file is left alone.
	(void)f.style_step("#a", "green");
	CHECK(HtmlUIStyleFiles::test_unsaved_buffers()[f.page] == buffer.replace("#a { color: red; }", "#a { color: green; }"));
	CHECK(read_text(f.page) == String(PAGE));

	// The script editor is typed in after the editor read it: the next write keeps that too.
	const String typed_later = HtmlUIStyleFiles::test_unsaved_buffers()[f.page].replace("<body>", "<body>\n<!-- later -->");
	HtmlUIStyleFiles::test_unsaved_buffers()[f.page] = typed_later;
	(void)f.style_step("#b", "teal");
	const String now = HtmlUIStyleFiles::test_unsaved_buffers()[f.page];
	CHECK(now.contains("#b { color: teal; }"));
	CHECK(now.contains("<!-- later -->"));
	CHECK(now.contains("Typed in the script editor"));
	CHECK(read_text(f.page) == String(PAGE));
}

// ---- The Source view's unsaved state ----

TEST_CASE("[SceneTree][HtmlUI][Tooling][EditorTools] the Source view says it is unsaved, and opening another document saves it first (task 618)") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	Fixture f("unsaved_state");
	CHECK_FALSE(f.editor->has_unsaved_source());
	f.type_at_line(0, "<!-- typed -->\n");
	CHECK(f.editor->has_unsaved_source());
	CHECK(f.editor->get_unsaved_source_file() == f.page);
	CHECK(read_text(f.page) == String(PAGE)); // The timer has not fired.
	f.editor->flush_save(); // What Save and Run call.
	CHECK_FALSE(f.editor->has_unsaved_source());
	CHECK(read_text(f.page) == "<!-- typed -->\n" + String(PAGE));

	// Another document opened while typing waits: the typing goes to the file it was typed in.
	f.type_at_line(0, "<!-- more -->\n");
	REQUIRE(f.editor->has_unsaved_source());
	const String other = "user://html_ui_data_loss/unsaved_other.html";
	write_text(other, "<p>Other</p>\n");
	Ref<Resource> other_doc;
	other_doc.instantiate();
	other_doc->set_path(other, true);
	f.editor->edit_document(other_doc);
	CHECK(read_text(f.page) == "<!-- more -->\n<!-- typed -->\n" + String(PAGE));
	CHECK(read_text(other) == "<p>Other</p>\n");
	CHECK_FALSE(f.editor->has_unsaved_source());
}

} // namespace TestHtmlUIEditorDataLoss

#endif // TOOLS_ENABLED
