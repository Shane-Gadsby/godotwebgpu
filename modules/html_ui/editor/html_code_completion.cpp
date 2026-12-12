/**************************************************************************/
/*  html_code_completion.cpp                                              */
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

#include "html_code_completion.h"

#include "editor_html_language.h"
#include "html_code_editor.h"
#include "html_code_snippets.h"

#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/code_edit.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box.h"

using namespace HtmlUI;

namespace {

bool is_skip_char(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_';
}

CodeEdit::CodeCompletionKind edit_kind_for(LangCompletionKind p_kind) {
	switch (p_kind) {
		case COMPLETION_PROPERTY:
		case COMPLETION_ATTRIBUTE:
		case COMPLETION_BINDING:
		case COMPLETION_EVENT:
		case COMPLETION_MEDIA_FEATURE:
			return CodeEdit::KIND_MEMBER;
		case COMPLETION_FUNCTION:
		case COMPLETION_HANDLER:
		case COMPLETION_METHOD:
			return CodeEdit::KIND_FUNCTION;
		case COMPLETION_CLASS:
		case COMPLETION_TAG:
		case COMPLETION_DIALECT_TAG:
		case COMPLETION_COMPONENT:
		case COMPLETION_ID:
			return CodeEdit::KIND_CLASS;
		case COMPLETION_CUSTOM_PROPERTY:
		case COMPLETION_ROW_VARIABLE:
		case COMPLETION_MEMBER:
			return CodeEdit::KIND_VARIABLE;
		case COMPLETION_UNIT:
		case COMPLETION_COLOR:
		case COMPLETION_KEYWORD:
			return CodeEdit::KIND_CONSTANT;
		case COMPLETION_EMMET:
		case COMPLETION_TEMPLATE:
			return CodeEdit::KIND_PLAIN_TEXT;
		default:
			return CodeEdit::KIND_PLAIN_TEXT;
	}
}

String kind_title(LangCompletionKind p_kind) {
	switch (p_kind) {
		case COMPLETION_PROPERTY:
			return TTR("Property");
		case COMPLETION_VALUE:
			return TTR("Value");
		case COMPLETION_UNIT:
			return TTR("Unit");
		case COMPLETION_FUNCTION:
			return TTR("Function");
		case COMPLETION_COLOR:
			return TTR("Colour");
		case COMPLETION_CLASS:
			return TTR("Class");
		case COMPLETION_ID:
			return TTR("Id");
		case COMPLETION_CUSTOM_PROPERTY:
			return TTR("Custom property");
		case COMPLETION_TAG:
			return TTR("Element");
		case COMPLETION_DIALECT_TAG:
			return TTR("HTML UI element");
		case COMPLETION_COMPONENT:
			return TTR("Component");
		case COMPLETION_ATTRIBUTE:
			return TTR("Attribute");
		case COMPLETION_BINDING:
			return TTR("Binding");
		case COMPLETION_EVENT:
			return TTR("Event handler");
		case COMPLETION_HANDLER:
			return TTR("Handler");
		case COMPLETION_MEMBER:
			return TTR("Model member");
		case COMPLETION_ROW_VARIABLE:
			return TTR("Row variable");
		case COMPLETION_KEYWORD:
			return TTR("Keyword");
		case COMPLETION_PSEUDO_CLASS:
			return TTR("Pseudo-class");
		case COMPLETION_PSEUDO_ELEMENT:
			return TTR("Pseudo-element");
		case COMPLETION_AT_RULE:
			return TTR("At-rule");
		case COMPLETION_KEYFRAMES:
			return TTR("Keyframes");
		case COMPLETION_FONT:
			return TTR("Font");
		case COMPLETION_PATH:
			return TTR("File");
		case COMPLETION_SLOT:
			return TTR("Slot");
		case COMPLETION_ACTION:
			return TTR("Input action");
		case COMPLETION_EMMET:
			return TTR("Emmet");
		case COMPLETION_TEMPLATE:
			return TTR("Live template");
		case COMPLETION_MEDIA_FEATURE:
			return TTR("Media feature");
		case COMPLETION_METHOD:
			return TTR("Method");
		default:
			return String();
	}
}

} // namespace

HtmlCodeCompletion::HtmlCodeCompletion() {
	set_name("HtmlCodeCompletion");
}

void HtmlCodeCompletion::_bind_methods() {
}

HtmlCodeCompletion *HtmlCodeCompletion::attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	ERR_FAIL_NULL_V(p_owner, nullptr);
	ERR_FAIL_NULL_V(p_edit, nullptr);
	HtmlCodeCompletion *completion = memnew(HtmlCodeCompletion);
	completion->owner = p_owner;
	completion->edit = p_edit;
	p_owner->connect(SNAME("document_changed"), callable_mp(completion, &HtmlCodeCompletion::_on_document_changed));
	p_edit->add_child(completion, false, Node::INTERNAL_MODE_FRONT);
	p_edit->set_code_completion_enabled(true);
	// The characters that open a list on their own: CodeEdit asks for one after them.
	TypedArray<String> prefixes = { ".", "#", ":", "@", "<", "/", "\"", "'", "(", ",", "=", "-", "!", "$" };
	p_edit->set_code_completion_prefixes(prefixes);
	p_edit->set_code_completion_hooks(callable_mp(completion, &HtmlCodeCompletion::_word_hook), callable_mp(completion, &HtmlCodeCompletion::_confirm_hook));
	p_edit->connect(SceneStringName(text_changed), callable_mp(completion, &HtmlCodeCompletion::_on_text_changed));
	p_edit->connect(SNAME("code_completion_requested"), callable_mp(completion, &HtmlCodeCompletion::_on_requested));
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(completion, &HtmlCodeCompletion::_on_files_changed));
	}
	return completion;
}

void HtmlCodeCompletion::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_PREDELETE: {
			if (EditorFileSystem::get_singleton() && EditorFileSystem::get_singleton()->is_connected("filesystem_changed", callable_mp(this, &HtmlCodeCompletion::_on_files_changed))) {
				EditorFileSystem::get_singleton()->disconnect("filesystem_changed", callable_mp(this, &HtmlCodeCompletion::_on_files_changed));
			}
		} break;
	}
}

void HtmlCodeCompletion::_on_files_changed() {
	files_valid = false;
}

bool HtmlCodeCompletion::is_open() const {
	return edit && edit->get_code_completion_selected_index() >= 0;
}

Vector<String> HtmlCodeCompletion::get_open_labels() const {
	Vector<String> out;
	if (!is_open()) {
		return out;
	}
	const TypedArray<Dictionary> options = edit->get_code_completion_options();
	for (int i = 0; i < options.size(); i++) {
		out.push_back(Dictionary(options[i])["display_text"]);
	}
	return out;
}

// ---- Asking ----

bool HtmlCodeCompletion::_can_skip_request() const {
	if (!is_open() || has_abbreviation || request_line != edit->get_caret_line() || edit->get_caret_column() < start_column) {
		return false; // An abbreviation's list is made again for each character: what it expands to changes with it.
	}
	const String line = edit->get_line(request_line);
	const int caret = edit->get_caret_column();
	if (caret > line.length() || start_column == caret) {
		return false;
	}
	// A word being extended: the popup narrows its own list as the word grows. A digit, a dot or a colon may change what the
	// caret is in (a number takes units), so those ask again.
	for (int i = start_column; i < caret; i++) {
		if (!is_skip_char(line[i])) {
			return false;
		}
	}
	return true;
}

void HtmlCodeCompletion::_on_text_changed() {
	const int caret_line = edit->get_caret_line();
	const int length = edit->get_line(caret_line).length();
	const bool grew = caret_line == previous_line && length > previous_length;
	previous_line = caret_line;
	previous_length = length;
	if (!owner || !owner->is_active() || !(grew || edit->is_insert_text_operation()) || edit->get_version() == suppress_version) {
		return;
	}
	const EditorSettings *settings = EditorSettings::get_singleton();
	if (settings && settings->has_setting("text_editor/completion/code_complete_enabled") && !bool(settings->get("text_editor/completion/code_complete_enabled"))) {
		return;
	}
	if (edit->get_caret_count() != 1 || _can_skip_request()) {
		return;
	}
	// A field of a live template or an Emmet expansion being typed: Tab steps to the next field, so no list opens over it (Ctrl+Space
	// still asks for one). Since @media ( has names to offer, the field of `@media ([min-width]: 600px)` would otherwise open one.
	if (const HtmlCodeSnippets *snippets = owner->get_snippets()) {
		if (snippets->is_active()) {
			return;
		}
	}
	_queue_request(false);
}

void HtmlCodeCompletion::_queue_request(bool p_follow_up) {
	follow_up = follow_up || p_follow_up;
	if (request_queued) {
		return;
	}
	request_queued = true;
	callable_mp(this, &HtmlCodeCompletion::_run_queued_request).call_deferred();
}

void HtmlCodeCompletion::_run_queued_request() {
	request_queued = false;
	// After an insertion that asks a question of its own the list opens whatever the caret (a value after the colon is wanted).
	const bool asked = follow_up;
	follow_up = false;
	request(asked);
}

void HtmlCodeCompletion::_on_document_changed() {
	if (!waiting_for_document || !owner->is_document_current()) {
		return; // An older result: the analysis of the latest text follows it.
	}
	const bool forced = waiting_forced;
	const bool same_line = waiting_line == edit->get_caret_line();
	waiting_for_document = false;
	waiting_forced = false;
	if (same_line && owner->is_active()) {
		request(forced);
	}
}

void HtmlCodeCompletion::_on_requested() {
	const bool forced = forced_next;
	forced_next = false;
	if (!owner || !owner->is_active()) {
		return;
	}
	request(forced);
}

LangCompletionEnvironment HtmlCodeCompletion::_make_environment() {
	LangCompletionEnvironment env;
	env.templates = HtmlCodeSnippets::get_templates();
	env.templates_only = templates_next;
	templates_next = false;
	if (InputMap::get_singleton()) {
		Vector<String> project;
		Vector<String> builtin;
		for (const StringName action : InputMap::get_singleton()->get_actions()) {
			(String(action).begins_with("ui_") ? builtin : project).push_back(action);
		}
		project.sort();
		builtin.sort();
		env.input_actions = project;
		env.input_actions.append_array(builtin);
	}
	if (EditorFileSystem::get_singleton() && EditorFileSystem::get_singleton()->get_filesystem()) {
		if (!files_valid) {
			files_cache.clear();
			Vector<EditorFileSystemDirectory *> stack;
			stack.push_back(EditorFileSystem::get_singleton()->get_filesystem());
			while (!stack.is_empty() && files_cache.size() < 5000) {
				EditorFileSystemDirectory *dir = stack[stack.size() - 1];
				stack.resize(stack.size() - 1);
				for (int i = 0; i < dir->get_file_count(); i++) {
					const String extension = dir->get_file(i).get_extension().to_lower();
					if (extension != "gd" && extension != "gdb" && extension != "tscn" && extension != "tres" && extension != "import" && extension != "uid") {
						files_cache.push_back(dir->get_file_path(i));
					}
				}
				for (int i = 0; i < dir->get_subdir_count(); i++) {
					stack.push_back(dir->get_subdir(i));
				}
			}
			files_cache.sort();
			files_valid = true;
		}
		env.files = files_cache;
	}
	return env;
}

void HtmlCodeCompletion::request_templates() {
	templates_next = true;
	request(true);
}

void HtmlCodeCompletion::request(bool p_forced) {
	if (!owner || !owner->is_active() || !edit->is_editable()) {
		return;
	}
	// The text has changed since the last analysis. In a large file asking for it here would analyse the whole page on the main
	// thread for each typed character, which has its own thread: the request waits for that result and is made again when it is
	// adopted. A file that analyses within a frame's share is done on the spot, so its list is there with the key; that analysis is
	// the list's own and is not adopted, the document stays one change behind until the thread brings its result (the problems
	// keep their underlines for exactly that moment).
	Ref<LangDocument> doc = owner->get_document();
	if (!owner->is_document_current() && doc.is_valid()) {
		if (!owner->is_analysis_cheap()) {
			waiting_for_document = true;
			waiting_forced = waiting_forced || p_forced;
			waiting_line = edit->get_caret_line();
			owner->request_analysis();
			return;
		}
		doc = LangDocument::analyse(owner->get_path(), edit->get_text(), edit->get_version());
	} else if (doc.is_null()) {
		doc = owner->get_current_document();
	}
	waiting_for_document = false;
	waiting_forced = false;
	if (doc.is_null()) {
		return;
	}
	const int offset = doc->get_lines().offset_at(edit->get_caret_line(), edit->get_caret_column(), doc->get_text());
	Ref<ProjectIndexSnapshot> snapshot;
	if (EditorHtmlLanguage::get_singleton()) {
		snapshot = EditorHtmlLanguage::get_singleton()->get_snapshot();
	}
	const LangCompletionResult answer = lang_complete(**doc, offset, snapshot, _make_environment(), p_forced);
	if (answer.items.is_empty()) {
		if (is_open()) {
			edit->cancel_code_completion();
		}
		return;
	}
	_publish(answer, doc);
	edit->update_code_completion_options(p_forced);
}

// ---- The popup ----

Ref<Texture2D> HtmlCodeCompletion::_icon_for(LangCompletionKind p_kind) const {
	const char *name = "Variant";
	switch (p_kind) {
		case COMPLETION_PROPERTY:
		case COMPLETION_ATTRIBUTE:
			name = "MemberProperty";
			break;
		case COMPLETION_FUNCTION:
		case COMPLETION_HANDLER:
			name = "MemberMethod";
			break;
		case COMPLETION_EVENT:
			name = "MemberSignal";
			break;
		case COMPLETION_BINDING:
			name = "Link";
			break;
		case COMPLETION_VALUE:
		case COMPLETION_KEYWORD:
		case COMPLETION_UNIT:
			name = "MemberConstant";
			break;
		case COMPLETION_COLOR:
			name = "Color";
			break;
		case COMPLETION_CLASS:
			name = "Object";
			break;
		case COMPLETION_ID:
			name = "Tag";
			break;
		case COMPLETION_CUSTOM_PROPERTY:
		case COMPLETION_MEMBER:
		case COMPLETION_ROW_VARIABLE:
			name = "Variant";
			break;
		case COMPLETION_TAG:
		case COMPLETION_DIALECT_TAG:
		case COMPLETION_COMPONENT:
		case COMPLETION_SLOT:
			name = "Node";
			break;
		case COMPLETION_PSEUDO_CLASS:
		case COMPLETION_PSEUDO_ELEMENT:
		case COMPLETION_AT_RULE:
		case COMPLETION_KEYFRAMES:
			name = "Animation";
			break;
		case COMPLETION_FONT:
			name = "Font";
			break;
		case COMPLETION_PATH:
			name = "File";
			break;
		case COMPLETION_ACTION:
			name = "InputEventAction";
			break;
		case COMPLETION_EMMET:
			name = "ScriptCreate";
			break;
		case COMPLETION_TEMPLATE:
			name = "Script";
			break;
		case COMPLETION_MEDIA_FEATURE:
			name = "Animation";
			break;
		case COMPLETION_METHOD:
			name = "MemberMethod";
			break;
		default:
			break;
	}
	if (edit->has_theme_icon(name, EditorStringName(EditorIcons))) {
		return edit->get_theme_icon(name, EditorStringName(EditorIcons));
	}
	return edit->has_theme_icon("Variant", EditorStringName(EditorIcons)) ? edit->get_theme_icon("Variant", EditorStringName(EditorIcons)) : Ref<Texture2D>();
}

Color HtmlCodeCompletion::_color_for(LangCompletionKind p_kind) const {
	const Color base = edit->get_theme_color(SNAME("font_color"), SNAME("CodeEdit"));
	Ref<HtmlCodeHighlighter> highlighter = edit->get_syntax_highlighter();
	if (highlighter.is_null()) {
		return base;
	}
	switch (p_kind) {
		case COMPLETION_PROPERTY:
			return highlighter->get_token_color(TOKEN_CSS_PROPERTY);
		case COMPLETION_CLASS:
			return highlighter->get_token_color(TOKEN_CSS_SELECTOR_CLASS);
		case COMPLETION_ID:
			return highlighter->get_token_color(TOKEN_CSS_SELECTOR_ID);
		case COMPLETION_CUSTOM_PROPERTY:
			return highlighter->get_token_color(TOKEN_CSS_CUSTOM_PROPERTY);
		case COMPLETION_FUNCTION:
			return highlighter->get_token_color(TOKEN_CSS_VALUE_FUNCTION);
		case COMPLETION_TAG:
		case COMPLETION_DIALECT_TAG:
		case COMPLETION_COMPONENT:
			return highlighter->get_token_color(TOKEN_HTML_TAG_NAME);
		case COMPLETION_ATTRIBUTE:
			return highlighter->get_token_color(TOKEN_HTML_ATTRIBUTE_NAME);
		case COMPLETION_BINDING:
		case COMPLETION_EVENT:
			return highlighter->get_token_color(TOKEN_HTML_BIND_NAME);
		case COMPLETION_PSEUDO_CLASS:
		case COMPLETION_PSEUDO_ELEMENT:
			return highlighter->get_token_color(TOKEN_CSS_SELECTOR_PSEUDO);
		case COMPLETION_AT_RULE:
			return highlighter->get_token_color(TOKEN_CSS_AT_KEYWORD);
		case COMPLETION_UNIT:
		case COMPLETION_COLOR:
			return highlighter->get_token_color(TOKEN_CSS_VALUE_NUMBER);
		default:
			return base;
	}
}

void HtmlCodeCompletion::_publish(const LangCompletionResult &p_result, const Ref<LangDocument> &p_doc) {
	result = p_result;
	by_label.clear();
	by_key.clear();
	has_abbreviation = false;
	const Ref<LangDocument> doc = p_doc;
	const LineIndex &lines = doc->get_lines();
	const LangPosition begin = lines.position_at(result.replace.begin);
	request_line = begin.line;
	start_column = begin.column;
	const int caret_offset = lines.offset_at(edit->get_caret_line(), edit->get_caret_column(), doc->get_text());
	after_caret = MAX(0, result.word.end - caret_offset);
	for (int i = 0; i < result.items.size(); i++) {
		const LangCompletionItem &item = result.items[i];
		if (item.is_snippet) {
			by_key[item.insert] = i;
		} else {
			by_label[item.label] = i;
		}
		// The popup closes when its only item is what was typed; an abbreviation is that, so it is shown with its name.
		const String shown = item.kind == COMPLETION_EMMET ? item.label + "  [Emmet]" : item.label;
		has_abbreviation = has_abbreviation || item.kind == COMPLETION_EMMET;
		const Variant value = item.has_color ? Variant(item.color) : Variant();
		edit->add_code_completion_option(edit_kind_for(item.kind), shown, item.insert, _color_for(item.kind), _icon_for(item.kind), value, CLAMP(item.rank, 0, 1000000));
	}
}

Variant HtmlCodeCompletion::_word_hook(int p_line, int p_column) const {
	if (p_line != request_line || p_column < start_column) {
		return Variant();
	}
	return Vector2i(start_column, 0);
}

const LangCompletionItem *HtmlCodeCompletion::_item_for(const Dictionary &p_option) const {
	if (p_option.is_empty()) {
		return nullptr;
	}
	HashMap<String, int>::ConstIterator snippet = by_key.find(String(p_option["insert_text"]));
	if (snippet) {
		return &result.items[snippet->value];
	}
	HashMap<String, int>::ConstIterator it = by_label.find(String(p_option["display_text"]));
	return it ? &result.items[it->value] : nullptr;
}

bool HtmlCodeCompletion::_confirm_hook(bool p_replace, int p_index) {
	if (!edit || !owner || edit->get_caret_line() != request_line || edit->get_caret_column() < start_column) {
		return false;
	}
	const Dictionary option = edit->get_code_completion_option(p_index);
	const LangCompletionItem *found = _item_for(option);
	if (!found) {
		return false;
	}
	const LangCompletionItem item = *found;
	const int line = request_line;
	const int caret = edit->get_caret_column();
	const int line_length = edit->get_line(line).length();
	const int end = MIN(line_length, p_replace ? caret + after_caret : caret);
	if (item.is_snippet) {
		// An Emmet abbreviation or a live template: the snippet goes in, and its fields are stepped with Tab.
		HtmlCodeSnippets *snippets = owner->get_snippets();
		if (!snippets) {
			return false;
		}
		snippets->insert(item.snippet, line, start_column, end);
		suppress_version = edit->get_version();
		return true;
	}
	int back = 0;
	if (item.insert.ends_with("\"\"") || item.insert.ends_with("()")) {
		back = 1;
	}

	edit->begin_complex_operation();
	if (end > start_column) {
		edit->remove_text(line, start_column, line, end);
	}
	edit->insert_text(item.insert, line, start_column);
	edit->set_caret_line(line, false, true, 0, 0);
	edit->set_caret_column(start_column + item.insert.length() - back, true, 0);
	edit->end_complex_operation();
	suppress_version = edit->get_version();

	// What was inserted asks a question of its own: a property its value, an attribute its value, a dotted name its last part.
	const bool continues = item.insert.ends_with(": ") || item.insert.ends_with("\"\"") || item.insert.ends_with(".") || item.insert == "var()";
	if (continues) {
		_queue_request(true);
	}
	return true;
}

bool HtmlCodeCompletion::handle_key(const Ref<InputEventKey> &p_key) {
	if (p_key->is_action("ui_text_completion_query", true)) {
		forced_next = true;
		return false;
	}
	if (is_open() && (p_key->is_action("ui_text_completion_accept", true) || p_key->is_action("ui_text_completion_replace", true))) {
		return true; // Taken: the CodeEdit applies it (through the hook above).
	}
	return false;
}

bool HtmlCodeCompletion::covers(const Rect2 &p_rect) const {
	if (!is_open()) {
		return false;
	}
	return Rect2(edit->get_code_completion_rect()).intersects(p_rect) || (card_rect.has_area() && card_rect.intersects(p_rect));
}

// ---- The card ----

void HtmlCodeCompletion::draw_card() {
	card_rect = Rect2();
	if (!is_open() || !owner || !owner->is_active()) {
		return;
	}
	const Rect2i popup = edit->get_code_completion_rect();
	if (popup.size.x <= 0 || popup.size.y <= 0) {
		return;
	}
	const int selected = edit->get_code_completion_selected_index();
	const Dictionary option = edit->get_code_completion_option(selected);
	const LangCompletionItem *found = _item_for(option);
	if (!found) {
		return;
	}
	const LangCompletionItem &item = *found;
	String body = item.documentation;
	String head = item.label;
	String sub = kind_title(item.kind) + (item.detail.is_empty() ? String() : String(" - ") + item.detail);
	if (body.is_empty() && item.detail.is_empty()) {
		return;
	}

	const Ref<Font> font = edit->get_theme_font(SNAME("font"), SNAME("CodeEdit"));
	const int font_size = MAX(edit->get_theme_font_size(SNAME("font_size"), SNAME("CodeEdit")) - 1, 8);
	if (font.is_null()) {
		return;
	}
	const float line_height = font->get_height(font_size);
	const float pad = 8;
	const float swatch = item.has_color ? line_height : 0;
	const float max_width = MIN(360.0f, MAX(220.0f, edit->get_size().width * 0.4f));
	const float text_width = max_width - 2 * pad;
	// The second line (what kind of thing it is, and its detail) and the words wrap together.
	const String clean = body.replace("`", "");
	const String lines = clean.is_empty() ? sub : sub + "\n\n" + clean;
	const Size2 lines_size = font->get_multiline_string_size(lines, HORIZONTAL_ALIGNMENT_LEFT, text_width, font_size);
	const float head_width = font->get_string_size(head, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).width + swatch + 6;
	const float height = pad * 2 + line_height + 2 + lines_size.height;
	const float width = CLAMP(MAX(head_width, lines_size.width) + 2 * pad, 160.0f, max_width);

	// Right of the popup when it fits, else left of it, else under it (or over it when the popup is low): never over the code the
	// popup completes. Kept inside the editor.
	const Size2 area = edit->get_size();
	Point2 pos;
	if (popup.position.x + popup.size.x + 6 + width <= area.width) {
		pos = Point2(popup.position.x + popup.size.x + 6, popup.position.y);
	} else if (popup.position.x - 6 - width >= 0) {
		pos = Point2(popup.position.x - 6 - width, popup.position.y);
	} else {
		pos.x = CLAMP((float)popup.position.x, 0.0f, MAX(0.0f, area.width - width));
		pos.y = popup.position.y + popup.size.y + 6;
		if (pos.y + height > area.height) {
			pos.y = popup.position.y - 6 - height;
		}
	}
	pos.y = CLAMP(pos.y, 0.0f, MAX(0.0f, area.height - height));

	const Ref<StyleBox> style = edit->get_theme_stylebox(SNAME("completion"), SNAME("CodeEdit"));
	const Rect2 rect(pos, Size2(width, height));
	card_rect = rect;
	if (style.is_valid()) {
		style->draw(edit->get_canvas_item(), rect.grow_individual(style->get_margin(SIDE_LEFT), style->get_margin(SIDE_TOP), style->get_margin(SIDE_RIGHT), style->get_margin(SIDE_BOTTOM)));
	}
	// Opaque, so the code under it does not show through: the editor's own colour, a little lighter.
	Color card = edit->get_theme_color(SNAME("background_color"), SNAME("CodeEdit")).lerp(Color(1, 1, 1), 0.07);
	card.a = 1;
	edit->draw_rect(rect, card, true);
	edit->draw_rect(rect, Color(1, 1, 1, 0.12), false, 1.0);

	const Color text = edit->get_theme_color(SNAME("font_color"), SNAME("CodeEdit"));
	Point2 at = pos + Point2(pad, pad + font->get_ascent(font_size));
	if (item.has_color) {
		const Rect2 chip(pos + Point2(pad, pad + 1), Size2(line_height - 2, line_height - 2));
		edit->draw_rect(chip, Color(0.5, 0.5, 0.5), true);
		edit->draw_rect(chip, item.color, true);
		edit->draw_rect(chip, Color(1, 1, 1, 0.4), false, 1.0);
		at.x += swatch + 4;
	}
	edit->draw_string(font, at, head, HORIZONTAL_ALIGNMENT_LEFT, text_width, font_size, _color_for(item.kind));
	at = pos + Point2(pad, pad + line_height + 2 + font->get_ascent(font_size));
	edit->draw_multiline_string(font, at, lines, HORIZONTAL_ALIGNMENT_LEFT, text_width, font_size, -1, Color(text.r, text.g, text.b, 0.8));
}
