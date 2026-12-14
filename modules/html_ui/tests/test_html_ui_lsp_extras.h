/**************************************************************************/
/*  test_html_ui_lsp_extras.h                                             */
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

#include "test_html_ui_language_server.h"

#include "modules/html_ui/language/lang_problems.h"

// Task 364's leftovers of the language service: variable and keyframes quick fixes that write to a linked style sheet, and the
// semantic tokens the LSP serves.

namespace TestHtmlUILspExtras {

using namespace HtmlUI;
using namespace TestHtmlUILanguageServer;

static const char *PAGE = "<link rel=\"stylesheet\" href=\"theme.css\">\n"
						  "<link rel=\"stylesheet\" href=\"plain.css\">\n"
						  "<style>.a { color: var(--brand); animation: pulse 1s; }</style>\n"
						  "<div class=\"a\">x</div>\n";

static const char *THEME = ":root {\n\t--accent: red;\n}\n.b { color: blue; }\n";
static const char *PLAIN = ".c { color: green; }\n";

static Ref<ProjectIndex> make_index() {
	Ref<ProjectIndex> index;
	index.instantiate();
	Vector<Ref<LangDocument>> docs;
	docs.push_back(LangDocument::analyse("res://q/page.html", PAGE));
	docs.push_back(LangDocument::analyse("res://q/theme.css", THEME));
	docs.push_back(LangDocument::analyse("res://q/plain.css", PLAIN));
	index->update_documents(docs);
	return index;
}

static String applied(const String &p_text, const LangFileEdit &p_edit) {
	return p_text.substr(0, p_edit.edit.begin) + p_edit.edit.replacement + p_text.substr(p_edit.edit.end);
}

TEST_CASE("[HtmlUI][Problems][Files] an undeclared variable can be declared in the :root of a linked sheet, or in a new one when the sheet has none") {
	const Ref<ProjectIndex> index = make_index();
	const Ref<ProjectIndexSnapshot> s = index->get_snapshot();
	const Ref<LangDocument> page = s->get_document("res://q/page.html");
	const Vector<LangDiagnostic> problems = lang_find_problems(**page, s.ptr());
	const LangDiagnostic *brand = nullptr;
	for (const LangDiagnostic &d : problems) {
		if (d.code == "css.unknown-variable") {
			brand = &d;
		}
	}
	REQUIRE(brand != nullptr);
	bool in_theme = false, in_plain = false, in_page = false;
	for (const LangQuickFix &f : lang_quick_fixes(**page, s.ptr(), *brand)) {
		if (f.title == "Declare '--brand' in :root of theme.css") {
			in_theme = true;
			REQUIRE(f.file_edits.size() == 1);
			CHECK(f.file_edits[0].file == "res://q/theme.css");
			// Inside the :root rule that is there, below its other declaration.
			CHECK(applied(THEME, f.file_edits[0]) == ":root {\n\t--accent: red;\n\t--brand: ;\n}\n.b { color: blue; }\n");
		} else if (f.title == "Declare '--brand' in :root of plain.css") {
			in_plain = true;
			REQUIRE(f.file_edits.size() == 1);
			CHECK(applied(PLAIN, f.file_edits[0]) == ".c { color: green; }\n\n:root {\n\t--brand: ;\n}\n");
		} else if (f.title == "Declare '--brand' in :root") {
			in_page = true;
			CHECK(f.file_edits.is_empty());
		}
	}
	CHECK(in_theme);
	CHECK(in_plain);
	CHECK(in_page);
}

TEST_CASE("[HtmlUI][Problems][Files] an animation with no @keyframes can get them in a linked sheet") {
	const Ref<ProjectIndex> index = make_index();
	const Ref<ProjectIndexSnapshot> s = index->get_snapshot();
	const Ref<LangDocument> page = s->get_document("res://q/page.html");
	const LangDiagnostic *pulse = nullptr;
	const Vector<LangDiagnostic> problems = lang_find_problems(**page, s.ptr());
	for (const LangDiagnostic &d : problems) {
		if (d.code == "css.unknown-keyframes") {
			pulse = &d;
		}
	}
	REQUIRE(pulse != nullptr);
	bool found = false;
	for (const LangQuickFix &f : lang_quick_fixes(**page, s.ptr(), *pulse)) {
		if (f.title == "Create @keyframes 'pulse' in theme.css") {
			found = true;
			REQUIRE(f.file_edits.size() == 1);
			CHECK(f.file_edits[0].file == "res://q/theme.css");
			CHECK(applied(THEME, f.file_edits[0]) == String(THEME) + "\n@keyframes pulse {\n\tfrom { }\n\tto { }\n}\n");
		}
	}
	CHECK(found);
}

TEST_CASE("[HtmlUI][LanguageServer] semantic tokens: the legend, the delta encoding, a comment split at its line ends, a range (task 364)") {
	const String root = make_project("lsp_semantic");
	write_file(root.path_join("s.css"), ".card { color: red; }\n");
	Talk talk;
	const Dictionary init = talk.request("initialize", vformat("{\"rootUri\":\"%s\",\"capabilities\":{}}", LangServer::path_to_uri(root)));
	REQUIRE(talk.error_code(init) == 0);
	const Dictionary provider = Dictionary(Dictionary(Dictionary(talk.result(init))["capabilities"])["semanticTokensProvider"]);
	const Array types = Dictionary(provider["legend"])["tokenTypes"];
	REQUIRE(types.size() > 6);
	CHECK(bool(provider["full"]));
	talk.notify("initialized", "{}");
	talk.server.flush();
	talk.collect();
	talk.seen.clear();
	const String uri = LangServer::path_to_uri(root.path_join("s.css"));
	const String text = ".card { color: red; /* a\nb */ }\n--x";
	(void)open_text(talk, uri, ".card { color: red; /* a\nb */ }\n", 2);
	Dictionary r = talk.request("textDocument/semanticTokens/full", vformat("{\"textDocument\":{\"uri\":\"%s\"}}", uri));
	REQUIRE(talk.error_code(r) == 0);
	const Array data = Dictionary(talk.result(r))["data"];
	REQUIRE(data.size() % 5 == 0);
	REQUIRE(data.size() >= 20);
	auto type_name = [&](int p_token) { return String(types[int(data[p_token * 5 + 3])]); };
	// `.card` first: line 0, column 0, five characters, a class (the dot is part of it). The deltas are against the token before.
	CHECK(int(data[0]) == 0);
	CHECK(int(data[1]) == 0);
	CHECK(int(data[2]) == 5);
	CHECK(type_name(0) == "class");
	// `color` is a property, `red` a keyword of the value, on the same line: columns are relative to the token before.
	CHECK(type_name(1) == "property");
	CHECK(int(data[5]) == 0);
	CHECK(int(data[6]) == 8); // ".card { " is eight characters from the start of `.card`.
	CHECK(type_name(2) == "enumMember");
	// The comment crosses a line end, so it is two tokens: `/* a` on line 0 and `b */` on line 1.
	int comments = 0;
	int comment_lines = 0;
	for (int i = 0; i < data.size() / 5; i++) {
		if (type_name(i) == "comment") {
			comments++;
			comment_lines += int(data[i * 5]);
		}
	}
	CHECK(comments == 2);
	CHECK(comment_lines == 1);
	// A range gives the tokens inside it only, positions absolute from the start of the document.
	r = talk.request("textDocument/semanticTokens/range", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"range\":{\"start\":{\"line\":1,\"character\":0},\"end\":{\"line\":1,\"character\":4}}}", uri));
	REQUIRE(talk.error_code(r) == 0);
	const Array ranged = Dictionary(talk.result(r))["data"];
	CHECK(ranged.size() == 5);
	CHECK(int(ranged[0]) == 1);
	CHECK(String(types[int(ranged[3])]) == "comment");
	// A file the server does not know is an error, not an empty answer.
	r = talk.request("textDocument/semanticTokens/full", "{\"textDocument\":{\"uri\":\"file:///nowhere/none.css\"}}");
	CHECK(talk.error_code(r) != 0);
	(void)text;
}

TEST_CASE("[HtmlUI][LanguageServer] renaming a component also renames the res:// paths that name its file, though the index is keyed by absolute paths (task 364)") {
	const String root = make_project("lsp_res_paths");
	write_file(root.path_join("ui/page.html"), "<my-card></my-card>\n");
	write_file(root.path_join("ui/other.html"), "<img src=\"res://ui/components/my-card.html\"><img src=\"components/my-card.html?x#y\">\n");
	write_file(root.path_join("ui/components/my-card.html"), "<div>c</div>\n");
	write_file(root.path_join("project.godot"), "config_version=5\n[html_ui]\ncomponents/folder=\"res://ui/components\"\n");
	Talk talk;
	const Dictionary init = talk.request("initialize", vformat("{\"rootUri\":\"%s\",\"capabilities\":{\"workspace\":{\"workspaceEdit\":{\"documentChanges\":true,\"resourceOperations\":[\"rename\"]}}}}", LangServer::path_to_uri(root)));
	REQUIRE(talk.error_code(init) == 0);
	talk.notify("initialized", "{}");
	talk.server.flush();
	talk.collect();
	talk.seen.clear();
	const String page_uri = LangServer::path_to_uri(root.path_join("ui/page.html"));
	const String other_uri = LangServer::path_to_uri(root.path_join("ui/other.html"));
	const String page = FileAccess::get_file_as_string(root.path_join("ui/page.html"));
	const Dictionary r = talk.request("textDocument/rename", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s,\"newName\":\"info-card\"}", page_uri, position_json(page, "my-card", 2)));
	REQUIRE(talk.error_code(r) == 0);
	const Array operations = Dictionary(talk.result(r))["documentChanges"];
	Array other_edits;
	for (int i = 0; i < operations.size(); i++) {
		const Dictionary op = operations[i];
		if (op.has("textDocument") && Dictionary(op["textDocument"])["uri"] == other_uri) {
			other_edits = op["edits"];
		}
	}
	// Both ways of naming the file: the res:// path and the relative one with its ?query and #fragment.
	REQUIRE(other_edits.size() == 2);
	for (int i = 0; i < other_edits.size(); i++) {
		CHECK(Dictionary(other_edits[i])["newText"] == "info-card.html");
	}
}

} // namespace TestHtmlUILspExtras

#endif // TOOLS_ENABLED
