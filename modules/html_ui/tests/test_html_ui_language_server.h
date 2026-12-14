/**************************************************************************/
/*  test_html_ui_language_server.h                                        */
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
#include "core/io/json.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/language/lang_document.h"
#include "modules/html_ui/language/lang_server.h"

// The HTML/CSS language server (task 286, language/lang_server.cpp) without a process: LangServer takes decoded messages and hands back
// what it would send. webgpu_tests/html_language_server/run_tests.py drives the real thing over standard input and output; these are the
// same rules checked in process, where a failure points at a line.

namespace TestHtmlUILanguageServer {

using namespace HtmlUI;

static Variant json(const String &p_text) {
	return JSON::parse_string(p_text);
}

// One side of a conversation with a server: requests get the next id, answers are found by it.
struct Talk {
	LangServer server;
	int next_id = 1;
	Vector<Variant> seen; // Everything the server sent and the test has not looked at.

	void collect() {
		for (const Variant &v : server.take_output()) {
			seen.push_back(v);
		}
	}
	Dictionary request(const String &p_method, const String &p_params_json, bool p_flush = true) {
		const int id = next_id++;
		Dictionary message = json(vformat("{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"%s\"}", id, p_method));
		if (!p_params_json.is_empty()) {
			message["params"] = json(p_params_json);
		}
		server.handle_message(message);
		if (p_flush) {
			server.flush();
		}
		collect();
		for (int i = 0; i < seen.size(); i++) {
			const Dictionary d = seen[i];
			if (d.has("id") && d["id"].get_type() != Variant::NIL && (int)d["id"] == id && !d.has("method")) {
				seen.remove_at(i);
				return d;
			}
		}
		return Dictionary();
	}
	void notify(const String &p_method, const String &p_params_json) {
		Dictionary message = json(vformat("{\"jsonrpc\":\"2.0\",\"method\":\"%s\"}", p_method));
		message["params"] = json(p_params_json);
		server.handle_message(message);
	}
	// The publishDiagnostics notifications for a uri that arrived, oldest first.
	Vector<Dictionary> diagnostics(const String &p_uri) {
		collect();
		Vector<Dictionary> out;
		Vector<Variant> rest;
		for (const Variant &v : seen) {
			const Dictionary d = v;
			if (d.get("method", "") == "textDocument/publishDiagnostics" && Dictionary(d["params"])["uri"] == p_uri) {
				out.push_back(Dictionary(d["params"]));
			} else {
				rest.push_back(v);
			}
		}
		seen = rest;
		return out;
	}
	int error_code(const Dictionary &p_response) {
		return p_response.has("error") ? (int)Dictionary(p_response["error"])["code"] : 0;
	}
	Variant result(const Dictionary &p_response) {
		return p_response.get("result", Variant());
	}
};

static String make_project(const String &p_name) {
	const String root = OS::get_singleton()->get_user_data_dir().path_join(p_name);
	Ref<DirAccess> dir = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (dir->dir_exists(root)) {
		DirAccess::open(root)->erase_contents_recursive();
	}
	DirAccess::make_dir_recursive_absolute(root);
	return root;
}

static void write_file(const String &p_path, const String &p_text) {
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

static void start(Talk &r_talk, const String &p_root, const String &p_options = "{}") {
	const Dictionary init = r_talk.request("initialize", vformat("{\"rootUri\":\"%s\",\"capabilities\":{\"textDocument\":{\"rename\":{\"prepareSupport\":true}}},\"initializationOptions\":%s}", LangServer::path_to_uri(p_root), p_options));
	REQUIRE(r_talk.error_code(init) == 0);
	r_talk.notify("initialized", "{}");
	r_talk.server.flush();
	r_talk.collect();
	r_talk.seen.clear(); // The log line about the scan.
}

static String open_text(Talk &r_talk, const String &p_uri, const String &p_text, int p_version = 1) {
	Dictionary document;
	document["uri"] = p_uri;
	document["languageId"] = "html";
	document["version"] = p_version;
	document["text"] = p_text;
	Dictionary params;
	params["textDocument"] = document;
	Dictionary message;
	message["jsonrpc"] = "2.0";
	message["method"] = "textDocument/didOpen";
	message["params"] = params;
	r_talk.server.handle_message(message);
	return p_uri;
}

static String position_json(const String &p_text, const String &p_needle, int p_delta = 0) {
	// UTF-16 column of the first occurrence of p_needle plus p_delta characters.
	const int at = p_text.find(p_needle) + p_delta;
	int line = 0;
	int start = 0;
	for (int i = 0; i < at; i++) {
		if (p_text[i] == '\n') {
			line++;
			start = i + 1;
		}
	}
	int column = 0;
	for (int i = start; i < at; i++) {
		column += p_text[i] > 0xFFFF ? 2 : 1;
	}
	return vformat("{\"line\":%d,\"character\":%d}", line, column);
}

TEST_CASE("[HtmlUI][LanguageServer] URIs and paths convert both ways, with escapes, and other schemes are kept") {
	CHECK(LangServer::uri_to_path("file:///home/a/b.html") == "/home/a/b.html");
	CHECK(LangServer::uri_to_path("file:///home/a%20b/%C3%A9.css") == String::utf8("/home/a b/\u00e9.css"));
	CHECK(LangServer::path_to_uri(String::utf8("/home/a b/\u00e9.css")) == "file:///home/a%20b/%C3%A9.css");
	CHECK(LangServer::uri_to_path("file:///C:/proj/a.css") == "C:/proj/a.css");
	CHECK(LangServer::path_to_uri("C:/proj/a.css") == "file:///C:/proj/a.css");
	CHECK(LangServer::uri_to_path("file://localhost/x/y.css") == "/x/y.css");
	CHECK(LangServer::uri_to_path("untitled:Untitled-1") == "untitled:Untitled-1");
	CHECK(LangServer::path_to_uri("untitled:Untitled-1") == "untitled:Untitled-1");
	for (const String &path : { String("/a/b/c.html"), String::utf8("/a b/#x/\u65e5\u672c.css"), String("/with%percent/q?.html") }) {
		CHECK(LangServer::uri_to_path(LangServer::path_to_uri(path)) == path);
	}
}

TEST_CASE("[HtmlUI][LanguageServer] the lifecycle: nothing before initialize, one initialize, shutdown, then only exit") {
	Talk talk;
	Dictionary r = talk.request("textDocument/hover", "{}");
	CHECK(talk.error_code(r) == LangServer::ERROR_SERVER_NOT_INITIALIZED);
	talk.notify("textDocument/didOpen", "{\"textDocument\":{\"uri\":\"file:///x.css\",\"version\":1,\"text\":\"a{}\"}}");
	r = talk.request("initialize", "{\"capabilities\":{}}");
	REQUIRE(talk.error_code(r) == 0);
	const Dictionary caps = Dictionary(Dictionary(r["result"])["capabilities"]);
	CHECK((int)Dictionary(caps["textDocumentSync"])["change"] == 2);
	CHECK(caps["renameProvider"] == Variant(true)); // The client did not say it can prepare.
	CHECK(talk.error_code(talk.request("initialize", "{}")) == LangServer::ERROR_INVALID_REQUEST);
	CHECK(talk.error_code(talk.request("nothing/here", "{}")) == LangServer::ERROR_METHOD_NOT_FOUND);
	r = talk.request("godotHtml/status", "");
	CHECK((int)Dictionary(r["result"])["openBuffers"] == 0); // The didOpen before initialize was ignored.
	CHECK(talk.result(talk.request("shutdown", "")) == Variant());
	CHECK(talk.error_code(talk.request("godotHtml/status", "")) == LangServer::ERROR_INVALID_REQUEST);
	CHECK(!talk.server.is_exit_requested());
	talk.notify("exit", "{}");
	CHECK(talk.server.is_exit_requested());
	CHECK(talk.server.get_exit_code() == 0);

	Talk no_shutdown;
	no_shutdown.notify("exit", "{}");
	CHECK(no_shutdown.server.get_exit_code() == 1);
}

TEST_CASE("[HtmlUI][LanguageServer] bad messages get the JSON-RPC error and the server carries on") {
	Talk talk;
	start(talk, make_project("lsp_bad"));
	talk.server.handle_message(json("[1,2]"));
	talk.server.handle_message(Variant(5));
	talk.server.handle_parse_error("nope");
	talk.collect();
	REQUIRE(talk.seen.size() == 3);
	CHECK(talk.error_code(talk.seen[0]) == LangServer::ERROR_INVALID_REQUEST);
	CHECK(talk.error_code(talk.seen[1]) == LangServer::ERROR_INVALID_REQUEST);
	CHECK(talk.error_code(talk.seen[2]) == LangServer::ERROR_PARSE);
	CHECK(Dictionary(talk.seen[2])["id"].get_type() == Variant::NIL);
	talk.seen.clear();

	// A float id that is a whole number comes back as an integer (JSON numbers are doubles once parsed).
	Dictionary message = json("{\"jsonrpc\":\"2.0\",\"id\":7.0,\"method\":\"godotHtml/status\"}");
	talk.server.handle_message(message);
	talk.collect();
	REQUIRE(talk.seen.size() == 1);
	CHECK(Dictionary(talk.seen[0])["id"].get_type() == Variant::INT);
	CHECK(JSON::stringify(talk.seen[0]).contains("\"id\":7,"));
	talk.seen.clear();
	talk.server.handle_message(json("{\"jsonrpc\":\"2.0\",\"id\":7.5,\"method\":\"godotHtml/status\"}"));
	talk.collect();
	CHECK(talk.error_code(talk.seen[0]) == LangServer::ERROR_INVALID_REQUEST);
	talk.seen.clear();

	const String uri = "file:///nowhere/a.css";
	CHECK(talk.error_code(talk.request("textDocument/hover", "{\"position\":{\"line\":0,\"character\":0}}")) == LangServer::ERROR_INVALID_PARAMS);
	CHECK(talk.error_code(talk.request("textDocument/hover", vformat("{\"textDocument\":{\"uri\":\"%s\"}}", uri))) == LangServer::ERROR_REQUEST_FAILED); // The file cannot be read.
	(void)open_text(talk, uri, "a { color: red; }\n");
	CHECK(talk.error_code(talk.request("textDocument/hover", vformat("{\"textDocument\":{\"uri\":\"%s\"}}", uri))) == LangServer::ERROR_INVALID_PARAMS); // No position.
	CHECK(talk.error_code(talk.request("textDocument/hover", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":{\"line\":\"x\",\"character\":1}}", uri))) == LangServer::ERROR_INVALID_PARAMS);
	// Positions past the text are clamped.
	CHECK(talk.error_code(talk.request("textDocument/hover", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":{\"line\":99,\"character\":99}}", uri))) == 0);
	CHECK(talk.error_code(talk.request("textDocument/hover", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":{\"line\":-4,\"character\":-4}}", uri))) == 0);
}

TEST_CASE("[HtmlUI][LanguageServer] incremental changes count UTF-16 columns and several changes apply in order") {
	Talk talk;
	start(talk, make_project("lsp_sync"));
	const String uri = LangServer::path_to_uri(OS::get_singleton()->get_user_data_dir().path_join("lsp_sync/a.html"));
	// The emoji is two UTF-16 units, so the `class` after it is at column 12 for the client and 11 for a code point count.
	const String text = String::utf8("<p>\U0001F600</p><div class=\"a\"></div>\n");
	(void)open_text(talk, uri, text);
	talk.server.flush();
	Vector<Dictionary> first = talk.diagnostics(uri);
	REQUIRE(first.size() == 1);
	CHECK(Array(first[0]["diagnostics"]).is_empty());

	// Insert a duplicate attribute after the emoji, by the client's columns.
	const String insert_at = position_json(text, "class=\"a\"", 9);
	talk.notify("textDocument/didChange", vformat("{\"textDocument\":{\"uri\":\"%s\",\"version\":2},\"contentChanges\":[{\"range\":{\"start\":%s,\"end\":%s},\"text\":\" class=\\\"b\\\"\"}]}", uri, insert_at, insert_at));
	talk.server.flush();
	Vector<Dictionary> second = talk.diagnostics(uri);
	REQUIRE(second.size() == 1);
	CHECK((int)second[0]["version"] == 2);
	const Array found = second[0]["diagnostics"];
	REQUIRE(found.size() == 1);
	const Dictionary item = found[0];
	CHECK(item["code"] == "html.duplicate-attribute");
	CHECK((int)Dictionary(Dictionary(item["range"])["start"])["character"] == 24); // `<p>`, the emoji (2 units), `</p>`, `<div `, `class="a"`, a space: the new attribute, counted in UTF-16 units.

	// A burst is one analysis and one publish: three changes, one flush.
	for (int i = 0; i < 3; i++) {
		talk.notify("textDocument/didChange", vformat("{\"textDocument\":{\"uri\":\"%s\",\"version\":%d},\"contentChanges\":[{\"range\":{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":0,\"character\":0}},\"text\":\"<!-- %d -->\"}]}", uri, 3 + i, i));
	}
	talk.server.flush();
	Vector<Dictionary> burst = talk.diagnostics(uri);
	CHECK(burst.size() == 1);
	CHECK((int)burst[0]["version"] == 5);
	// ... and nothing is sent again when nothing changed.
	talk.server.flush();
	CHECK(talk.diagnostics(uri).is_empty());
	// A change that leaves the diagnostics as they were is not published either.
	talk.notify("textDocument/didChange", vformat("{\"textDocument\":{\"uri\":\"%s\",\"version\":6},\"contentChanges\":[{\"range\":{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":0,\"character\":0}},\"text\":\"\\n\"}]}", uri));
	talk.server.flush();
	Vector<Dictionary> moved = talk.diagnostics(uri);
	CHECK(moved.size() == 1); // The problem is a line lower now: that is a change.
	talk.notify("textDocument/didChange", vformat("{\"textDocument\":{\"uri\":\"%s\",\"version\":7},\"contentChanges\":[{\"text\":\"%s\"}]}", uri, "<p>one</p>\\n<p>two</p>"));
	talk.server.flush();
	CHECK(talk.diagnostics(uri).size() == 1);
}

TEST_CASE("[HtmlUI][LanguageServer] a request that analyses a changed buffer first does not swallow its diagnostics") {
	Talk talk;
	start(talk, make_project("lsp_pending"));
	const String uri = LangServer::path_to_uri(OS::get_singleton()->get_user_data_dir().path_join("lsp_pending/a.css"));
	(void)open_text(talk, uri, "a { color: red; }\n");
	talk.server.flush();
	REQUIRE(talk.diagnostics(uri).size() == 1);
	talk.notify("textDocument/didChange", vformat("{\"textDocument\":{\"uri\":\"%s\",\"version\":2},\"contentChanges\":[{\"text\":\"a { frobnicate: 1; }\\n\"}]}", uri));
	// The request lands in the same batch, before the flush, and needs the new text: it analyses the buffer on the spot.
	const Dictionary r = talk.request("textDocument/documentSymbol", vformat("{\"textDocument\":{\"uri\":\"%s\"}}", uri), false);
	CHECK(talk.error_code(r) == 0);
	talk.server.flush();
	const Vector<Dictionary> d = talk.diagnostics(uri);
	REQUIRE(d.size() == 1);
	CHECK((int)d[0]["version"] == 2);
	CHECK(Array(d[0]["diagnostics"]).size() == 1);
}

TEST_CASE("[HtmlUI][LanguageServer] definition of a component tag is its template, from the start tag, the end tag and a style sheet") {
	const String root = make_project("lsp_components");
	write_file(root.path_join("components/inventory-slot.html"), "<div class=\"slot\"><slot></slot></div>\n");
	write_file(root.path_join("ui/page.html"), "<section>\n<inventory-slot>x</inventory-slot>\n<p>y</p>\n</section>\n");
	write_file(root.path_join("ui/style.css"), "inventory-slot { display: block; }\n");

	Talk talk;
	start(talk, root);
	const String page_uri = LangServer::path_to_uri(root.path_join("ui/page.html"));
	const String css_uri = LangServer::path_to_uri(root.path_join("ui/style.css"));
	const String template_uri = LangServer::path_to_uri(root.path_join("components/inventory-slot.html"));
	const String page = FileAccess::get_file_as_string(root.path_join("ui/page.html"));
	const String css = FileAccess::get_file_as_string(root.path_join("ui/style.css"));

	const auto lands_in_template = [&](const String &p_uri, const String &p_text, const String &p_needle, int p_delta, const String &p_method) {
		const Dictionary r = talk.request(p_method, vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s}", p_uri, position_json(p_text, p_needle, p_delta)));
		const Array locations = talk.result(r);
		return locations.size() == 1 && Dictionary(locations[0])["uri"] == template_uri;
	};
	CHECK(lands_in_template(page_uri, page, "<inventory-slot", 4, "textDocument/definition"));
	CHECK(lands_in_template(page_uri, page, "</inventory-slot", 5, "textDocument/definition"));
	CHECK(lands_in_template(page_uri, page, "<inventory-slot", 4, "textDocument/declaration"));
	CHECK(lands_in_template(css_uri, css, "inventory-slot {", 3, "textDocument/definition"));
	// A tag that is no component answers nothing, and the template itself has the tag's name only as its file.
	CHECK(talk.result(talk.request("textDocument/definition", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s}", page_uri, position_json(page, "<section", 2)))) == Variant());
}

TEST_CASE("[HtmlUI][LanguageServer] definition, references, highlights, rename and the minimal hover over a project on disk") {
	const String root = make_project("lsp_nav");
	write_file(root.path_join("ui/style.css"), ".card { display: flex; color: var(--brand); }\n:root { --brand: #c00; }\n.card:hover { color: red; }\n");
	write_file(root.path_join("ui/main.html"), "<div class=\"card\" id=\"main\"><a href=\"#main\">x</a></div>\n");
	write_file(root.path_join("ui/main.gd"), "func start_game():\n\tpass\n");
	write_file(root.path_join(".godot/skipped.css"), ".card { color: blue; }\n");
	write_file(root.path_join("ignored/.gdignore"), "");
	write_file(root.path_join("ignored/skipped.css"), ".card { color: blue; }\n");

	Talk talk;
	start(talk, root);
	Dictionary status = talk.request("godotHtml/status", "");
	CHECK((int)Dictionary(status["result"])["documents"] == 3); // Dot folders and .gdignore folders are not entered.

	const String html_uri = LangServer::path_to_uri(root.path_join("ui/main.html"));
	const String css_uri = LangServer::path_to_uri(root.path_join("ui/style.css"));
	const String html = FileAccess::get_file_as_string(root.path_join("ui/main.html"));
	const String css = FileAccess::get_file_as_string(root.path_join("ui/style.css"));

	Dictionary r = talk.request("textDocument/definition", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s}", html_uri, position_json(html, "card", 1)));
	Array locations = talk.result(r);
	REQUIRE(locations.size() == 2); // Two rules declare .card.
	CHECK(Dictionary(locations[0])["uri"] == css_uri);

	r = talk.request("textDocument/definition", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s}", html_uri, position_json(html, "#main", 3)));
	locations = talk.result(r);
	REQUIRE(locations.size() == 1);
	CHECK(Dictionary(locations[0])["uri"] == html_uri);
	CHECK(talk.result(talk.request("textDocument/definition", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s}", html_uri, position_json(html, "<div", 1)))) == Variant());

	r = talk.request("textDocument/references", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s,\"context\":{\"includeDeclaration\":false}}", css_uri, position_json(css, ".card", 2)));
	CHECK(Array(talk.result(r)).size() == 1); // The usage in the page.
	r = talk.request("textDocument/references", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s,\"context\":{\"includeDeclaration\":true}}", css_uri, position_json(css, ".card", 2)));
	CHECK(Array(talk.result(r)).size() == 3);
	r = talk.request("textDocument/documentHighlight", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s}", css_uri, position_json(css, ".card", 2)));
	CHECK(Array(talk.result(r)).size() == 2); // Same file only.

	r = talk.request("textDocument/prepareRename", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s}", css_uri, position_json(css, "--brand", 3)));
	CHECK(Dictionary(talk.result(r))["placeholder"] == "--brand");
	r = talk.request("textDocument/rename", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s,\"newName\":\"--accent\"}", css_uri, position_json(css, "--brand", 3)));
	REQUIRE(talk.error_code(r) == 0);
	const Dictionary changes = Dictionary(talk.result(r))["changes"];
	REQUIRE(changes.has(css_uri));
	CHECK(Array(changes[css_uri]).size() == 2);
	r = talk.request("textDocument/rename", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s,\"newName\":\"accent\"}", css_uri, position_json(css, "--brand", 3)));
	CHECK(talk.error_code(r) == LangServer::ERROR_REQUEST_FAILED); // A custom property needs its dashes.
	r = talk.request("textDocument/prepareRename", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s}", html_uri, position_json(html, "<div", 1)));
	CHECK(talk.result(r) == Variant());

	r = talk.request("textDocument/hover", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s}", css_uri, position_json(css, "display", 2)));
	const String hover = Dictionary(Dictionary(talk.result(r))["contents"])["value"];
	CHECK(hover.contains("`display`"));
	CHECK(hover.contains("Initial value: `inline`"));
	CHECK(hover.contains("Inherited: no"));
	CHECK(hover.contains("Support:"));
	// A property the engine does not know says so.
	(void)open_text(talk, css_uri, "a { frobnicate: 1; }\n", 2);
	r = talk.request("textDocument/hover", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":{\"line\":0,\"character\":6}}", css_uri));
	CHECK(String(Dictionary(Dictionary(talk.result(r))["contents"])["value"]).contains("ignored"));
}

TEST_CASE("[HtmlUI][LanguageServer] document symbols nest") {
	const String root = make_project("lsp_empty");
	write_file(root.path_join("a.html"), "<div><p>x</p></div>\n");
	Talk talk;
	start(talk, root);
	const String uri = LangServer::path_to_uri(root.path_join("a.html"));
	const Dictionary r = talk.request("textDocument/documentSymbol", vformat("{\"textDocument\":{\"uri\":\"%s\"}}", uri));
	const Array symbols = talk.result(r);
	REQUIRE(symbols.size() == 1);
	CHECK(Dictionary(symbols[0])["name"] == "div");
	CHECK(Array(Dictionary(symbols[0])["children"]).size() == 1);
}

static bool has_label(const Array &p_items, const String &p_label) {
	for (int i = 0; i < p_items.size(); i++) {
		if (Dictionary(p_items[i])["label"] == p_label) {
			return true;
		}
	}
	return false;
}

TEST_CASE("[HtmlUI][LanguageServer] completion, formatting, code actions and workspace symbols are the editor's own (task 322)") {
	const String root = make_project("lsp_features");
	write_file(root.path_join("ui/style.css"), ".card { color: red; }\n.card-title { color: blue; }\n");
	write_file(root.path_join("ui/main.html"), "<link rel=\"stylesheet\" href=\"style.css\">\n<div class=\"card nothing-styles-this\">x</div>\n");
	write_file(root.path_join("ui/messy.css"), "a{color:red}\n");
	Talk talk;
	start(talk, root);
	const String css_uri = LangServer::path_to_uri(root.path_join("ui/style.css"));
	const String html_uri = LangServer::path_to_uri(root.path_join("ui/main.html"));
	const String messy_uri = LangServer::path_to_uri(root.path_join("ui/messy.css"));
	CHECK(Dictionary(talk.result(talk.request("godotHtml/status", "")))["documents"] == Variant(3));

	// Completion: a property being typed, by the editor's own completion, replacing the typed part.
	(void)open_text(talk, css_uri, ".card { disp }\n", 2);
	Dictionary r = talk.request("textDocument/completion", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":{\"line\":0,\"character\":12},\"context\":{\"triggerKind\":1}}", css_uri));
	REQUIRE(talk.error_code(r) == 0);
	const Array items = Dictionary(talk.result(r))["items"];
	CHECK(has_label(items, "display"));
	for (int i = 0; i < items.size(); i++) {
		const Dictionary item = items[i];
		if (item["label"] == "display") {
			const Dictionary edit = item["textEdit"];
			CHECK(int(Dictionary(Dictionary(edit["range"])["start"])["character"]) == 8);
			CHECK(int(Dictionary(Dictionary(edit["range"])["end"])["character"]) == 12);
			CHECK(int(item["kind"]) == 10);
		}
	}
	// A class in a page names the classes the project's sheets declare.
	(void)open_text(talk, html_uri, "<link rel=\"stylesheet\" href=\"style.css\">\n<div class=\"ca\">x</div>\n", 2);
	r = talk.request("textDocument/completion", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":{\"line\":1,\"character\":14},\"context\":{\"triggerKind\":1}}", html_uri));
	CHECK(has_label(Dictionary(talk.result(r))["items"], "card"));

	// Formatting: the formatter of Reformat Code; a formatted file answers no edits.
	r = talk.request("textDocument/formatting", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"options\":{}}", messy_uri));
	REQUIRE(talk.error_code(r) == 0);
	const Array formatting = talk.result(r);
	REQUIRE(formatting.size() == 1);
	CHECK_MESSAGE(String(Dictionary(formatting[0])["newText"]).contains("color: red"), String(Dictionary(formatting[0])["newText"]));
	CHECK(String(Dictionary(formatting[0])["newText"]).contains("\n"));
	(void)open_text(talk, messy_uri, String(Dictionary(formatting[0])["newText"]), 2);
	CHECK(Array(talk.result(talk.request("textDocument/formatting", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"options\":{}}", messy_uri)))).is_empty());
	// Only the lines asked for.
	(void)open_text(talk, messy_uri, "a{color:red}\nb{color:blue}\n", 3);
	r = talk.request("textDocument/rangeFormatting", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"range\":{\"start\":{\"line\":1,\"character\":0},\"end\":{\"line\":1,\"character\":12}},\"options\":{}}", messy_uri));
	REQUIRE(talk.error_code(r) == 0);
	const Array ranged = talk.result(r);
	REQUIRE(ranged.size() == 1);
	// The edit leaves the first rule alone: in a style sheet it starts where that rule ends (Rider puts a blank line before the rule it lays out).
	const Dictionary ranged_start = Dictionary(Dictionary(ranged[0])["range"])["start"];
	CHECK_MESSAGE((int(ranged_start["line"]) == 1 || (int(ranged_start["line"]) == 0 && int(ranged_start["character"]) >= 12)), Variant(ranged_start));
	CHECK_FALSE(String(Dictionary(ranged[0])["newText"]).contains("red"));

	// Code actions: the quick fixes of the editor, including the one that writes a rule into the linked sheet.
	(void)open_text(talk, html_uri, "<link rel=\"stylesheet\" href=\"style.css\">\n<div class=\"card nothing-styles-this\">x</div>\n", 3);
	r = talk.request("textDocument/codeAction", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"range\":{\"start\":{\"line\":1,\"character\":20},\"end\":{\"line\":1,\"character\":24}},\"context\":{\"diagnostics\":[]}}", html_uri));
	REQUIRE(talk.error_code(r) == 0);
	const Array actions = talk.result(r);
	bool in_sheet = false;
	for (int i = 0; i < actions.size(); i++) {
		const Dictionary action = actions[i];
		CHECK(action["kind"] == "quickfix");
		if (String(action["title"]).begins_with("Create the rule '.nothing-styles-this' in style.css")) {
			const Dictionary changes = Dictionary(action["edit"])["changes"];
			in_sheet = changes.has(css_uri) && !changes.has(html_uri);
		}
	}
	CHECK(in_sheet);

	// Workspace symbols: the names of the project, fuzzy matched.
	(void)open_text(talk, css_uri, ".card { color: red; }\n.card-title { color: blue; }\n", 3);
	r = talk.request("workspace/symbol", "{\"query\":\"cardt\"}");
	REQUIRE(talk.error_code(r) == 0);
	const Array symbols = talk.result(r);
	bool found = false;
	for (int i = 0; i < symbols.size(); i++) {
		found = found || Dictionary(symbols[i])["name"] == ".card-title";
	}
	CHECK(found);
}

TEST_CASE("[HtmlUI][LanguageServer] handlers, script variables and components are renamed (task 322)") {
	const String root = make_project("lsp_rename");
	write_file(root.path_join("ui/page.html"), "<button on:click=\"_pick\">{{ score }}</button><my-card></my-card>\n");
	write_file(root.path_join("ui/page.gd"), "var score = 0\nfunc _pick(event):\n\tscore += 1\n");
	write_file(root.path_join("ui/components/my-card.html"), "<div>c</div>\n");
	write_file(root.path_join("project.godot"), "config_version=5\n[html_ui]\ncomponents/folder=\"res://ui/components\"\n");
	Talk talk;
	start(talk, root);
	const String html_uri = LangServer::path_to_uri(root.path_join("ui/page.html"));
	const String gd_uri = LangServer::path_to_uri(root.path_join("ui/page.gd"));
	const String html = FileAccess::get_file_as_string(root.path_join("ui/page.html"));

	Dictionary r = talk.request("textDocument/rename", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s,\"newName\":\"_choose\"}", html_uri, position_json(html, "_pick", 2)));
	REQUIRE(talk.error_code(r) == 0);
	Dictionary changes = Dictionary(talk.result(r))["changes"];
	CHECK(Array(changes[html_uri]).size() == 1);
	CHECK(Array(changes[gd_uri]).size() == 1);
	r = talk.request("textDocument/rename", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s,\"newName\":\"points\"}", html_uri, position_json(html, "score", 2)));
	REQUIRE(talk.error_code(r) == 0);
	changes = Dictionary(talk.result(r))["changes"];
	CHECK(Array(changes[html_uri]).size() == 1);
	CHECK(Array(changes[gd_uri]).size() == 2); // the declaration and `score += 1`
	// A component's rename moves its file: a client that cannot rename files is told so.
	r = talk.request("textDocument/rename", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s,\"newName\":\"info-card\"}", html_uri, position_json(html, "my-card", 2)));
	CHECK(talk.error_code(r) == LangServer::ERROR_REQUEST_FAILED);

	Talk files;
	const Dictionary init = files.request("initialize", vformat("{\"rootUri\":\"%s\",\"capabilities\":{\"workspace\":{\"workspaceEdit\":{\"documentChanges\":true,\"resourceOperations\":[\"rename\"]}}}}", LangServer::path_to_uri(root)));
	REQUIRE(files.error_code(init) == 0);
	files.notify("initialized", "{}");
	files.server.flush();
	r = files.request("textDocument/rename", vformat("{\"textDocument\":{\"uri\":\"%s\"},\"position\":%s,\"newName\":\"info-card\"}", html_uri, position_json(html, "my-card", 2)));
	REQUIRE(files.error_code(r) == 0);
	const Array operations = Dictionary(files.result(r))["documentChanges"];
	bool renamed_file = false;
	bool edited_page = false;
	for (int i = 0; i < operations.size(); i++) {
		const Dictionary op = operations[i];
		if (op.get("kind", "") == "rename") {
			renamed_file = String(op["oldUri"]).ends_with("my-card.html") && String(op["newUri"]).ends_with("info-card.html");
		} else if (Dictionary(op["textDocument"])["uri"] == html_uri) {
			edited_page = Array(op["edits"]).size() == 2;
		}
	}
	CHECK(renamed_file);
	CHECK(edited_page);
}

TEST_CASE("[HtmlUI][LanguageServer] the unresolved usages option reports names nothing declares, and is off by default") {
	const String root = make_project("lsp_unresolved");
	write_file(root.path_join("a.css"), ".known { color: red; }\n");
	const String page = "<div class=\"known unknown\"></div>\n";
	{
		Talk talk;
		start(talk, root);
		const String uri = open_text(talk, LangServer::path_to_uri(root.path_join("a.html")), page);
		talk.server.flush();
		const Vector<Dictionary> d = talk.diagnostics(uri);
		REQUIRE(d.size() == 1);
		CHECK(Array(d[0]["diagnostics"]).is_empty());
	}
	{
		Talk talk;
		start(talk, root, "{\"unresolvedUsages\":\"information\"}");
		const String uri = open_text(talk, LangServer::path_to_uri(root.path_join("a.html")), page);
		talk.server.flush();
		const Vector<Dictionary> d = talk.diagnostics(uri);
		REQUIRE(d.size() == 1);
		const Array found = d[0]["diagnostics"];
		REQUIRE(found.size() == 1);
		CHECK(Dictionary(found[0])["code"] == "index.unresolved-class");
		CHECK((int)Dictionary(found[0])["severity"] == 3);
	}
}

TEST_CASE("[HtmlUI][LanguageServer] analysing a page with a style attribute on every element takes time in proportion to its size") {
	// emit_tokens() used to copy every token of the file so far once per style attribute: 6,000 of them took about three seconds
	// instead of about a tenth of one, so a typist in a long page waited on every key.
	// Time in proportion to size is a ratio, so it is measured as one: a page a quarter of the size, right before, on this machine as it
	// is now. A linear analysis takes four times as long on the big page, a quadratic one sixteen; the best of three runs of each keeps a
	// preempted run out of it (an absolute 400 ms was 8 times what a quiet machine takes and failed under load).
	auto page_of = [](int p_count) {
		String page = "<body>\n";
		for (int i = 0; i < p_count; i++) {
			page += vformat("<div style=\"margin: %dpx\" class=\"row\">Item %d</div>\n", i % 7, i);
		}
		return page + "</body>\n";
	};
	auto best_us = [](const String &p_page, int p_count) {
		uint64_t best = UINT64_MAX;
		for (int run = 0; run < 3; run++) {
			const uint64_t start = OS::get_singleton()->get_ticks_usec();
			Ref<LangDocument> doc = LangDocument::analyse("/x/page.html", p_page);
			best = MIN(best, OS::get_singleton()->get_ticks_usec() - start);
			CHECK(doc->get_sheets().size() == p_count);
			CHECK(doc->get_diagnostics().is_empty());
		}
		return double(best);
	};
	const String small_page = page_of(1500);
	const String page = page_of(6000);
	const double small_us = best_us(small_page, 1500);
	const double took_us = best_us(page, 6000);
	print_line(vformat("[language server perf] analysing %d KB with 6000 style attributes: %.1f ms; a quarter of it: %.1f ms (%.1f times)", page.length() / 1000, took_us / 1000.0, small_us / 1000.0, took_us / small_us));
	CHECK_MESSAGE(took_us < small_us * 8.0, "analysis is not linear any more");
}

} // namespace TestHtmlUILanguageServer

#endif // TOOLS_ENABLED
