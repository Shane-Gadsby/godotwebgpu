/**************************************************************************/
/*  cdp_snippet.cpp                                                       */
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

#include "cdp_snippet.h"

#include "cdp_output.h"

#include "core/core_globals.h"
#include "core/object/class_db.h"
#include "core/object/editor_language.h"
#include "core/object/script_language.h"

namespace HtmlUI {

static const int MAX_LINES = 400;

// ---------------------------------------------------------------------------------------------------------------------
// Reading the text

static bool _is_word_char(char32_t c) {
	return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

// The text of a line with what a string holds and what a comment says blanked out (same length), so a scan sees only code.
static String _code_of(const String &p_line) {
	String out = p_line;
	char32_t quote = 0;
	for (int i = 0; i < out.length(); i++) {
		const char32_t c = out[i];
		if (quote != 0) {
			if (c == '\\' && i + 1 < out.length()) {
				out[i] = ' ';
				out[++i] = ' ';
			} else if (c == quote) {
				quote = 0;
			} else {
				out[i] = ' ';
			}
			continue;
		}
		if (c == '#') {
			for (int j = i; j < out.length(); j++) {
				out[j] = ' ';
			}
			break;
		}
		if (c == '"' || c == '\'') {
			quote = c;
		}
	}
	return out;
}

bool cdp_snippet_is_statements(const String &p_text) {
	static const char *const keywords[] = { "var", "const", "for", "while", "if", "elif", "else", "match", "func", "class", "class_name", "extends", "signal", "enum", "return", "pass", "break", "continue", "assert", "static", "breakpoint", nullptr };
	static const char *const operators[] = { "and", "or", "not", "in", "is", "as", "if", "else", nullptr };
	int depth = 0;
	bool operand = false; // The last token at the top level ended an operand.
	bool first = true;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
			continue;
		}
		if (c == '#') {
			while (i < p_text.length() && p_text[i] != '\n') {
				i++;
			}
			continue;
		}
		if (c == '"' || c == '\'') {
			const bool triple = i + 2 < p_text.length() && p_text[i + 1] == c && p_text[i + 2] == c;
			i += triple ? 3 : 1;
			for (; i < p_text.length(); i++) {
				if (p_text[i] == '\\' && !triple) {
					i++;
				} else if (p_text[i] == c && (!triple || (i + 2 < p_text.length() && p_text[i + 1] == c && p_text[i + 2] == c))) {
					i += triple ? 2 : 0;
					break;
				}
			}
			if (depth == 0) {
				if (operand) {
					return true;
				}
				operand = true;
				first = false;
			}
			continue;
		}
		if (c == '(' || c == '[' || c == '{') {
			if (depth == 0 && operand && c == '{') {
				return true;
			}
			depth++;
			continue;
		}
		if (c == ')' || c == ']' || c == '}') {
			if (depth > 0) {
				depth--;
				if (depth == 0) {
					operand = true;
					first = false;
				}
			}
			continue;
		}
		if (depth > 0) {
			continue;
		}
		if (c == '$' && i + 1 < p_text.length() && p_text[i + 1] == '$') {
			continue; // `$$('x')`: the first is a prefix of the second.
		}
		if (_is_word_char(c) || c == '$') {
			int end = i + 1;
			while (end < p_text.length() && _is_word_char(p_text[end])) {
				end++;
			}
			const String word = p_text.substr(i, end - i);
			i = end - 1;
			if (first) {
				for (int k = 0; keywords[k]; k++) {
					if (word == keywords[k]) {
						return true;
					}
				}
			}
			bool is_operator = false;
			for (int k = 0; operators[k]; k++) {
				is_operator = is_operator || word == operators[k];
			}
			if (is_operator) {
				operand = false;
			} else {
				if (operand) {
					return true;
				}
				operand = true;
			}
			first = false;
			continue;
		}
		// An operator, a dot, a comma or a colon: the next operand is not a second one.
		operand = false;
		first = false;
	}
	return false;
}

bool cdp_snippet_incomplete(const String &p_text) {
	// Brackets and strings over all lines.
	int depth = 0;
	char32_t quote = 0;
	bool triple = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (quote != 0) {
			if (c == '\\' && !triple) {
				i++;
			} else if (c == quote) {
				if (triple) {
					if (i + 2 < p_text.length() && p_text[i + 1] == quote && p_text[i + 2] == quote) {
						quote = 0;
						triple = false;
						i += 2;
					}
				} else {
					quote = 0;
				}
			} else if (c == '\n' && !triple) {
				quote = 0; // A string of one line that is not closed is an error to show, not a line to add.
			}
			continue;
		}
		if (c == '#') {
			while (i < p_text.length() && p_text[i] != '\n') {
				i++;
			}
			continue;
		}
		if (c == '"' || c == '\'') {
			if (i + 2 < p_text.length() && p_text[i + 1] == c && p_text[i + 2] == c) {
				triple = true;
				i += 2;
			}
			quote = c;
			continue;
		}
		if (c == '(' || c == '[' || c == '{') {
			depth++;
		} else if (c == ')' || c == ']' || c == '}') {
			depth--;
		}
	}
	if (quote != 0 && triple) {
		return true;
	}
	if (depth > 0) {
		return true;
	}
	// The last line of code.
	const Vector<String> lines = p_text.split("\n", true);
	for (int i = lines.size() - 1; i >= 0; i--) {
		const String code = _code_of(lines[i]).strip_edges();
		if (code.is_empty()) {
			continue;
		}
		const char32_t last = code[code.length() - 1];
		if (String("+-*/%=<>!&|^~,.:\\([{").contains_char(last)) {
			return true;
		}
		int start = code.length();
		while (start > 0 && _is_word_char(code[start - 1])) {
			start--;
		}
		const String word = code.substr(start);
		return word == "and" || word == "or" || word == "not" || word == "in" || word == "is" || word == "as";
	}
	return false;
}

// What the console's shorthands are in a script: `$0` is `_0`, `$_` the last result, `$('x')` and `$$('x')` the queries of the view.
String cdp_snippet_rewrite(const String &p_text) {
	String out;
	char32_t quote = 0;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (quote != 0) {
			out += c;
			if (c == '\\' && i + 1 < p_text.length()) {
				out += p_text[++i];
			} else if (c == quote) {
				quote = 0;
			}
			continue;
		}
		if (c == '\'' || c == '"') {
			quote = c;
			out += c;
			continue;
		}
		if (c == '#') {
			while (i < p_text.length() && p_text[i] != '\n') {
				out += p_text[i++];
			}
			if (i < p_text.length()) {
				out += '\n';
			}
			continue;
		}
		if (c == '$' && i + 1 < p_text.length()) {
			const char32_t n = p_text[i + 1];
			if (n == '$' && i + 2 < p_text.length() && p_text[i + 2] == '(') {
				out += "_qa";
				i++;
				continue;
			}
			if (n == '(') {
				out += "_q";
				continue;
			}
			if (n >= '0' && n <= '4' && (i + 2 >= p_text.length() || !_is_word_char(p_text[i + 2]))) {
				out += "_";
				out += n;
				i++;
				continue;
			}
			if (n == '_' && (i + 2 >= p_text.length() || !_is_word_char(p_text[i + 2]))) {
				out += "_last";
				i++;
				continue;
			}
		}
		out += c;
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// Making the script

// `var x = 5` at the top of the input: the name is a member the console keeps, and the line assigns it.
static bool _hoist_var(const String &p_line, String &r_name, String &r_assignment) {
	if (!p_line.begins_with("var ")) {
		return false;
	}
	int i = 4;
	while (i < p_line.length() && p_line[i] == ' ') {
		i++;
	}
	const int start = i;
	while (i < p_line.length() && _is_word_char(p_line[i])) {
		i++;
	}
	if (i == start) {
		return false;
	}
	const String name = p_line.substr(start, i - start);
	if (!name.is_valid_ascii_identifier()) {
		return false;
	}
	while (i < p_line.length() && p_line[i] == ' ') {
		i++;
	}
	String init;
	if (i >= p_line.length() || p_line[i] == '#') {
		init = "null";
	} else if (p_line[i] == ':' && i + 1 < p_line.length() && p_line[i + 1] == '=') {
		init = p_line.substr(i + 2);
	} else if (p_line[i] == ':') {
		const int eq = p_line.find_char('=', i);
		init = eq < 0 ? String("null") : p_line.substr(eq + 1);
	} else if (p_line[i] == '=' && !(i + 1 < p_line.length() && p_line[i + 1] == '=')) {
		init = p_line.substr(i + 1);
	} else {
		return false; // `var a, b` and the like are left to the compiler to refuse.
	}
	r_name = name;
	r_assignment = name + " = " + init.strip_edges();
	return true;
}

static bool _first_word_is(const String &p_text, const char *const *p_words) {
	int end = 0;
	while (end < p_text.length() && _is_word_char(p_text[end])) {
		end++;
	}
	const String word = p_text.left(end);
	for (int i = 0; p_words[i]; i++) {
		if (word == p_words[i]) {
			return true;
		}
	}
	return end == 0 && p_text.begins_with("@");
}

// The place of the assignment operator of a line, with the left side of it: `model.gold += 5` is "model.gold". -1: the line assigns nothing.
static int _assignment(const String &p_code, String &r_left) {
	int depth = 0;
	for (int i = 0; i < p_code.length(); i++) {
		const char32_t c = p_code[i];
		if (c == '(' || c == '[' || c == '{') {
			depth++;
		} else if (c == ')' || c == ']' || c == '}') {
			depth--;
		} else if (c == '=' && depth == 0) {
			const char32_t before = i > 0 ? p_code[i - 1] : 0;
			const char32_t after = i + 1 < p_code.length() ? p_code[i + 1] : 0;
			if (after == '=') {
				i++;
				continue;
			}
			if (before == '=' || before == '!' || before == '<' || before == '>' || before == ':') {
				if (before == ':') {
					return -2; // `a := b` declares a local: not an assignment to read back.
				}
				continue;
			}
			int end = i;
			if (before != 0 && String("+-*/%|&^").contains_char(before)) {
				end--;
			}
			r_left = p_code.left(end).strip_edges();
			return i;
		}
	}
	return -1;
}

static bool _is_path(const String &p_text) {
	if (p_text.is_empty()) {
		return false;
	}
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (!(_is_word_char(c) || c == '.' || c == '[' || c == ']' || c == '\'' || c == '"')) {
			return false;
		}
	}
	return true;
}

static ScriptLanguage *_gdscript() {
	for (int i = 0; i < ScriptServer::get_language_count(); i++) {
		ScriptLanguage *l = ScriptServer::get_language(i);
		if (l && l->get_name() == "GDScript") {
			return l;
		}
	}
	return nullptr;
}

static String _source(const Dictionary &p_members, const Vector<String> &p_body, int &r_header) {
	// The input's own indentation goes after ours, so ours is the character it uses (a block typed with spaces would otherwise mix),
	// and the whole file uses the one.
	String indent = "\t";
	for (const String &line : p_body) {
		if (line.begins_with(" ")) {
			indent = "    ";
			break;
		}
	}
	String s = "extends RefCounted\n";
	for (const Variant &key : p_members.keys()) {
		const String name = key;
		if (name.is_valid_ascii_identifier() && name != "_q" && name != "_qa" && name != "_run") {
			s += "var " + name + "\n";
		}
	}
	s += "func _q(selector):\n" + indent + "return view.query_selector(selector) if view != null else null\n";
	s += "func _qa(selector):\n" + indent + "return view.query_selector_all(selector) if view != null else []\n";
	s += "func _run():\n";
	r_header = s.count("\n");
	for (const String &line : p_body) {
		s += indent + line + "\n";
	}
	if (p_body.is_empty()) {
		s += indent + "pass\n";
	}
	return s;
}

// Whether the source compiles; if not, the first error with its line in the input.
static bool _validate(const String &p_source, int p_header, int p_lines, CdpSnippetResult &r_result) {
#ifndef TOOLS_ENABLED
	// An export has no editor language to ask: compile it the way it will run, with the engine's own report of a failure turned off for the
	// try (the console says it does not compile). The line of the error is not known.
	Object *made = ClassDB::instantiate("GDScript");
	Ref<Script> script(Object::cast_to<Script>(made));
	if (script.is_null()) {
		if (made) {
			memdelete(made);
		}
		return true;
	}
	const bool printing = CoreGlobals::print_error_enabled;
	CoreGlobals::print_error_enabled = false;
	script->set_source_code(p_source);
	const bool compiles = script->reload() == OK;
	CoreGlobals::print_error_enabled = printing;
	if (!compiles) {
		r_result.state = SNIPPET_COMPILE_ERROR;
		r_result.message = "The input does not compile.";
	}
	return compiles;
#else
	ScriptLanguage *language = _gdscript();
	const EditorLanguage *editor = language ? language->get_editor_language() : nullptr;
	if (!editor) {
		return true;
	}
	LocalVector<EditorLanguage::Diagnostic> diagnostics;
	if (editor->validate(p_source, String(), &diagnostics, nullptr, nullptr)) {
		return true;
	}
	r_result.state = SNIPPET_COMPILE_ERROR;
	r_result.message = "The input does not compile.";
	for (const EditorLanguage::Diagnostic &diagnostic : diagnostics) {
		if (diagnostic.severity != EditorLanguage::DiagnosticSeverity::ERROR || diagnostic.tags.group) {
			continue;
		}
		r_result.message = diagnostic.message;
		const int line = int(diagnostic.range.start_line) + 1 - p_header; // Ranges are zero based.
		if (line >= 1 && line <= p_lines) {
			r_result.line = line;
			r_result.column = MAX(0, int(diagnostic.range.start_column) - 1); // The tab the line was given.
		}
		break;
	}
	return false;
#endif
}

void cdp_snippet_read_members(const Ref<RefCounted> &p_instance, Dictionary &r_members) {
	if (p_instance.is_null()) {
		return;
	}
	for (const Variant &key : r_members.keys()) {
		bool valid = false;
		const Variant v = p_instance->get(key, &valid);
		if (valid) {
			r_members[key] = v;
		}
	}
}

CdpSnippetResult cdp_snippet_run(const String &p_body, Dictionary &r_members) {
	CdpSnippetResult result;
	if (!ClassDB::class_exists("GDScript") || !_gdscript()) {
		result.message = "GDScript is not available in this game, so the console takes expressions only.";
		return result;
	}
	Vector<String> input = p_body.replace("\r", "").split("\n", true);
	while (!input.is_empty() && input[input.size() - 1].strip_edges().is_empty()) {
		input.remove_at(input.size() - 1);
	}
	if (input.size() > MAX_LINES) {
		result.state = SNIPPET_COMPILE_ERROR;
		result.message = vformat("The input has %d lines; the console takes at most %d.", input.size(), MAX_LINES);
		return result;
	}
	// Lines at the top level that declare a console variable.
	Vector<String> body;
	int declaration_line = -1; // The last line that was a `var`: it declares and has no value.
	for (const String &line : input) {
		String name, assignment;
		if (_hoist_var(line, name, assignment)) {
			declaration_line = body.size();
			if (!result.declared.has(name)) {
				result.declared.push_back(name);
			}
			if (!r_members.has(name)) {
				r_members[name] = Variant();
			}
			body.push_back(assignment);
		} else {
			body.push_back(line);
		}
	}
	// The last line: its value is the result when it is an expression, or an assignment (then the value assigned).
	int last = -1;
	for (int i = body.size() - 1; i >= 0; i--) {
		const String stripped = body[i].strip_edges();
		if (!stripped.is_empty() && !stripped.begins_with("#")) {
			last = i;
			break;
		}
	}
	static const char *const statements[] = { "if", "elif", "else", "for", "while", "match", "var", "const", "func", "class", "class_name", "extends", "signal", "enum", "return", "pass", "break", "continue", "assert", "static", "breakpoint", nullptr };
	struct Candidate {
		Vector<String> lines;
		bool value = false;
	};
	Vector<Candidate> candidates;
	if (last >= 0 && last != declaration_line && !body[last].begins_with(" ") && !body[last].begins_with("\t") && !_first_word_is(body[last].strip_edges(), statements)) {
		String left;
		const int at = _assignment(_code_of(body[last]), left);
		Candidate c;
		c.lines = body;
		c.value = true;
		if (at == -1) {
			c.lines.write[last] = "return " + body[last];
			candidates.push_back(c);
		} else if (at >= 0 && _is_path(left)) {
			c.lines.push_back("return " + left);
			candidates.push_back(c);
		}
	}
	Candidate plain;
	plain.lines = body;
	candidates.push_back(plain);

	// The first candidate that compiles; when none does, the errors of the input as it was typed.
	Candidate chosen;
	String source;
	int header = 0;
	bool found = false;
	CdpSnippetResult errors;
	for (int i = 0; i < candidates.size() && !found; i++) {
		CdpSnippetResult attempt;
		source = _source(r_members, candidates[i].lines, header);
		if (_validate(source, header, body.size(), attempt)) {
			chosen = candidates[i];
			found = true;
		} else if (i == candidates.size() - 1) {
			errors = attempt;
		}
	}
	if (!found) {
		result.state = SNIPPET_COMPILE_ERROR;
		result.message = errors.message;
		result.line = errors.line;
		result.column = errors.column;
		return result;
	}
	Object *made = ClassDB::instantiate("GDScript");
	Ref<Script> script(Object::cast_to<Script>(made));
	if (script.is_null()) {
		if (made) {
			memdelete(made);
		}
		result.message = "GDScript is not available in this game, so the console takes expressions only.";
		return result;
	}
	script->set_source_code(source);
	if (script->reload() != OK) {
		result.state = SNIPPET_COMPILE_ERROR;
		result.message = "The input does not compile; the game's log has the reason.";
		return result;
	}
	Variant made_instance = script->call("new");
	Ref<RefCounted> instance(Object::cast_to<RefCounted>(made_instance.get_validated_object()));
	if (instance.is_null()) {
		result.state = SNIPPET_COMPILE_ERROR;
		result.message = "The input does not make an object.";
		return result;
	}
	for (const Variant &key : r_members.keys()) {
		const String name = key;
		if (name.is_valid_ascii_identifier()) {
			instance->set(name, r_members[key]);
		}
	}
	Variant value;
	Vector<CdpErrorCapture::Error> raised;
	{
		CdpErrorCapture capture;
		Callable::CallError error;
		value = instance->callp("_run", nullptr, 0, error);
		raised = capture.errors;
		if (error.error != Callable::CallError::CALL_OK && raised.is_empty()) {
			result.state = SNIPPET_RUN_ERROR;
			result.message = "The input could not be run.";
			return result;
		}
	}
	// `return list.append(3)`: the call ran, and the engine objects to a value that a call that returns nothing does not have. The analyzer cannot
	// know it of a call on a value with no type, so it is told here: the input had no value, and it is not an error.
	bool no_value = false;
	if (chosen.value && raised.size() == 1 && raised[0].text.contains("returns \"void\"")) {
		raised.clear();
		no_value = true;
	}
	if (!raised.is_empty()) {
		result.state = SNIPPET_RUN_ERROR;
		result.message = raised[0].text;
		if (raised[0].file.is_empty() || !raised[0].file.begins_with("res://")) {
			const int line = raised[0].line - header;
			if (line >= 1 && line <= body.size()) {
				result.line = line;
			}
		}
		cdp_snippet_read_members(instance, r_members);
		return result;
	}
	if (value.get_type() == Variant::OBJECT) {
		Object *o = value.get_validated_object();
		if (o && o->get_class() == "GDScriptFunctionState") {
			result.state = SNIPPET_PENDING;
			result.instance = instance;
			result.waiting = value;
			result.has_value = chosen.value;
			return result;
		}
	}
	cdp_snippet_read_members(instance, r_members);
	result.state = SNIPPET_DONE;
	result.has_value = chosen.value && !no_value;
	result.value = value;
	return result;
}

} // namespace HtmlUI
