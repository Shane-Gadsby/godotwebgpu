/**************************************************************************/
/*  dialogue_editor.cpp                                                   */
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

#include "dialogue_editor.h"

#include "../dialogue_resource.h"
#include "../dialogue_tree.h"
#include "dialogue_editor_dock.h"
#include "dialogue_graph_view.h"
#include "dialogue_preview.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/gui/code_editor.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/script/syntax_highlighters.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/code_edit.h"
#include "scene/main/timer.h"

using namespace DialogueTalk;

// The problems of the open `.talk` or `.cast` file: found again a moment after typing stops, shown as an icon in the gutter of each
// line that has one and as the script editor's own error and warning counts, with the first error beside them (a click goes to it).
class DialogueCodeProblems : public Node {
	GDCLASS(DialogueCodeProblems, Node);

	CodeEdit *edit = nullptr;
	Timer *timer = nullptr;
	ObjectID highlighter_id;
	int gutter = -1;
	Vector<Dictionary> found;

	String _path() const {
		EditorSyntaxHighlighter *h = Object::cast_to<EditorSyntaxHighlighter>(ObjectDB::get_instance(highlighter_id));
		if (h) {
			const Ref<Resource> res = h->_get_edited_resource();
			if (res.is_valid()) {
				return res->get_path();
			}
		}
		return String();
	}

	CodeTextEditor *_status_bar() const {
		for (Node *n = edit ? edit->get_parent() : nullptr; n; n = n->get_parent()) {
			if (CodeTextEditor *bar = Object::cast_to<CodeTextEditor>(n)) {
				return bar;
			}
		}
		return nullptr;
	}

	void _text_changed() {
		if (timer) {
			timer->start(0.5);
		}
	}

	void _check() {
		if (!edit) {
			return;
		}
		Ref<DialogueResource> r;
		r.instantiate();
		const String path = _path();
		if (!path.is_empty()) {
			r->set_path_cache(path);
		}
		r->set_source(edit->get_text());
		const Array problems = r->get_problems(true);
		found.clear();
		int errors = 0;
		int warnings = 0;
		Dictionary first_error;
		for (int i = 0; i < problems.size(); i++) {
			const Dictionary d = problems[i];
			found.push_back(d);
			if (String(d["severity"]) == "error") {
				errors++;
				if (first_error.is_empty()) {
					first_error = d;
				}
			} else if (String(d["severity"]) == "warning") {
				warnings++;
			}
		}
		_update_gutter();
		CodeTextEditor *bar = _status_bar();
		if (bar) {
			bar->set_error_count(errors);
			bar->set_warning_count(warnings);
			if (!first_error.is_empty()) {
				bar->set_error(vformat("%d:%d: %s", int(first_error["line"]), int(first_error["column"]), String(first_error["message"])).replace("[", "[lb]"));
				bar->set_error_pos(MAX(int(first_error["line"]) - 1, 0), MAX(int(first_error["column"]) - 1, 0));
			} else {
				bar->set_error(String());
			}
		}
	}

	void _update_gutter() {
		if (gutter < 0) {
			if (found.is_empty()) {
				return;
			}
			gutter = edit->get_gutter_count();
			edit->add_gutter();
			edit->set_gutter_name(gutter, "dialogue_problems");
			edit->set_gutter_type(gutter, TextEdit::GUTTER_TYPE_ICON);
			edit->set_gutter_clickable(gutter, false);
			edit->set_gutter_overwritable(gutter, false);
		}
		const Ref<Texture2D> error_icon = edit->get_theme_icon(SNAME("StatusError"), EditorStringName(EditorIcons));
		const Ref<Texture2D> warning_icon = edit->get_theme_icon(SNAME("StatusWarning"), EditorStringName(EditorIcons));
		Vector<int> worst; // 0 nothing, 1 warning, 2 error
		worst.resize_initialized(edit->get_line_count());
		for (const Dictionary &d : found) {
			const int line = int(d["line"]) - 1;
			if (line < 0 || line >= worst.size()) {
				continue;
			}
			if (String(d["severity"]) == "info") {
				continue; // a hint, not a mistake: the Problems list shows it, the margin does not
			}
			const int sev = String(d["severity"]) == "error" ? 2 : 1;
			worst.write[line] = MAX(worst[line], sev);
		}
		bool any = false;
		for (int l = 0; l < worst.size(); l++) {
			const Ref<Texture2D> icon = worst[l] == 2 ? error_icon : (worst[l] == 1 ? warning_icon : Ref<Texture2D>());
			any = any || worst[l] > 0;
			if (edit->get_line_gutter_icon(l, gutter) != icon) {
				edit->set_line_gutter_icon(l, gutter, icon);
			}
		}
		edit->set_gutter_draw(gutter, any);
		if (any) {
			edit->set_gutter_width(gutter, int(edit->get_line_height()));
		}
	}

public:
	static DialogueCodeProblems *get_for(const CodeEdit *p_edit) {
		for (int i = 0; i < p_edit->get_child_count(true); i++) {
			DialogueCodeProblems *p = Object::cast_to<DialogueCodeProblems>(p_edit->get_child(i, true));
			if (p) {
				return p;
			}
		}
		return nullptr;
	}

	void attach(CodeEdit *p_edit, EditorSyntaxHighlighter *p_highlighter) {
		highlighter_id = p_highlighter->get_instance_id();
		if (edit == p_edit) {
			return;
		}
		edit = p_edit;
		timer = memnew(Timer);
		timer->set_one_shot(true);
		add_child(timer);
		timer->connect("timeout", callable_mp(this, &DialogueCodeProblems::_check));
		edit->connect(SceneStringName(text_changed), callable_mp(this, &DialogueCodeProblems::_text_changed));
		timer->start(0.1);
	}
};

class DialogueCodeHighlighter : public EditorSyntaxHighlighter {
	GDCLASS(DialogueCodeHighlighter, EditorSyntaxHighlighter);

	Color colors[HK_PUNCT + 1];

public:
	virtual String _get_name() const override { return TTR("Dialogue"); }
	virtual PackedStringArray _get_supported_languages() const override { return PackedStringArray{ "talk", "cast" }; }
	virtual Ref<EditorSyntaxHighlighter> _create() const override {
		Ref<DialogueCodeHighlighter> h;
		h.instantiate();
		return h;
	}

	void load_colors() {
		EditorSettings *settings = EditorSettings::get_singleton();
		const auto get = [&](const String &p_name, const Color &p_fallback) {
			return settings && settings->has_setting(p_name) ? Color(settings->get(p_name)) : p_fallback;
		};
		const String h = "text_editor/theme/highlighting/";
		const Color text = get(h + "text_color", Color(0.8, 0.81, 0.82));
		for (int i = 0; i <= HK_PUNCT; i++) {
			colors[i] = text;
		}
		colors[HK_COMMENT] = get(h + "comment_color", Color(0.8, 0.81, 0.82, 0.5));
		colors[HK_NOTE] = get(h + "doc_comment_color", Color(0.6, 0.7, 0.8, 0.8));
		colors[HK_KEYWORD] = get(h + "keyword_color", Color(1, 0.44, 0.52));
		colors[HK_NAME] = get(h + "user_type_color", Color(0.78, 1, 0.93));
		colors[HK_SPEAKER] = get(h + "function_color", Color(0.34, 0.7, 1));
		colors[HK_MOOD] = get(h + "base_type_color", Color(0.26, 1, 0.76));
		colors[HK_STRING] = get(h + "string_color", Color(1, 0.93, 0.63));
		colors[HK_MODIFIER] = get(h + "control_flow_keyword_color", Color(1, 0.55, 0.8));
		colors[HK_TAG] = get(h + "number_color", Color(0.63, 1, 0.88));
		colors[HK_ID] = get(h + "comment_color", Color(0.8, 0.81, 0.82, 0.5));
		colors[HK_INTERP] = get(h + "symbol_color", Color(0.67, 0.79, 1));
		colors[HK_BBCODE] = get(h + "member_variable_color", Color(0.74, 0.87, 1));
		colors[HK_PUNCT] = get(h + "symbol_color", Color(0.67, 0.79, 1));
	}

	virtual void _update_cache() override {
		load_colors();
		CodeEdit *code_edit = Object::cast_to<CodeEdit>(get_text_edit());
		if (code_edit && code_edit->get_syntax_highlighter().ptr() == this) {
			DialogueCodeProblems *problems = DialogueCodeProblems::get_for(code_edit);
			if (!problems) {
				problems = memnew(DialogueCodeProblems);
				code_edit->add_child(problems, false, Node::INTERNAL_MODE_FRONT);
			}
			problems->attach(code_edit, this);
		}
	}

	virtual Dictionary _get_line_syntax_highlighting_impl(int p_line) override {
		Dictionary result;
		TextEdit *te = get_text_edit();
		if (!te) {
			return result;
		}
		Vector<HighlightSpan> spans;
		highlight_line(te->get_line(p_line), spans);
		Dictionary base;
		base["color"] = colors[HK_TEXT];
		result[0] = base;
		// Spans can nest (text inside which `{expr}` sits): paint them in the order given, a later one over an earlier one, and
		// return to the plain colour after each.
		Vector<int> order;
		for (int i = 0; i < spans.size(); i++) {
			order.push_back(i);
		}
		for (int i = 0; i < order.size(); i++) {
			for (int j = i + 1; j < order.size(); j++) {
				if (spans[order[j]].start < spans[order[i]].start) {
					SWAP(order.write[i], order.write[j]);
				}
			}
		}
		for (int k = 0; k < order.size(); k++) {
			const HighlightSpan &s = spans[order[k]];
			Dictionary d;
			d["color"] = colors[s.kind];
			result[s.start] = d;
			if (!result.has(s.end)) {
				Dictionary back;
				back["color"] = colors[HK_TEXT];
				result[s.end] = back;
			}
		}
		return result;
	}

	DialogueCodeHighlighter() {
		load_colors();
	}
};

static void dialogue_editor_init() {
	if (ScriptEditor::get_singleton()) {
		Ref<DialogueCodeHighlighter> highlighter;
		highlighter.instantiate();
		ScriptEditor::get_singleton()->register_syntax_highlighter(highlighter);
	}
}

Ref<EditorSyntaxHighlighter> DialogueEditor::create_highlighter() {
	Ref<DialogueCodeHighlighter> h;
	h.instantiate();
	return h;
}

void DialogueEditor::initialize() {
	GDREGISTER_CLASS(DialogueCodeHighlighter);
	GDREGISTER_ABSTRACT_CLASS(DialogueCodeProblems);
	GDREGISTER_INTERNAL_CLASS(DialogueGraphView);
	GDREGISTER_INTERNAL_CLASS(DialoguePreviewBag);
	GDREGISTER_INTERNAL_CLASS(DialoguePreview);
	GDREGISTER_INTERNAL_CLASS(DialogueEditorDock);
	GDREGISTER_INTERNAL_CLASS(DialogueEditorPlugin);
	EditorNode::add_init_callback(dialogue_editor_init);
	EditorPlugins::add_by_type<DialogueEditorPlugin>();
}
