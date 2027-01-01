/**************************************************************************/
/*  test_html_ui_cdp_domains.h                                            */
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

// The DevTools server is editor code (editor/cdp/, built only in editor builds).
#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/cdp/cdp_domains.h"
#include "modules/html_ui/editor/cdp/cdp_output.h"
#include "modules/html_ui/editor/cdp/cdp_page.h"
#include "modules/html_ui/editor/cdp/cdp_server.h"
#include "modules/html_ui/editor/cdp/cdp_session.h"
#include "modules/html_ui/editor/cdp/cdp_tree_diff.h"
#include "modules/html_ui/view/html_view.h"

// The domains of the UI main screen's DevTools listener that read the page (editor/cdp/): called through the command table, as the session
// calls them, against a page of a view with no editor behind it. The protocol numbers are the DOM node ids plus one.

namespace TestHtmlUICdpDomains {

using namespace HtmlUI;

class StubPage : public CdpPage {
public:
	HtmlView *view = nullptr;
	String path;
	Vector<CdpSheet> sheets;
	HashMap<String, String> files;
	uint32_t reloads = 1;
	bool runs_expressions = false; // console_runs_expressions(): the page of a game
	CdpOutputLog *output_log = nullptr; // get_output_log(): what the game printed
	NodeId selected = INVALID_NODE;

	virtual int64_t node_to_id(NodeId p_node) override { return view && view->get_dom().is_alive(p_node) ? (int64_t)p_node + 1 : 0; }
	virtual bool id_to_node(int64_t p_id, NodeId &r_node) override {
		if (!view || p_id < 1 || p_id > 100000000 || !view->get_dom().is_alive((NodeId)(p_id - 1))) {
			return false;
		}
		r_node = (NodeId)(p_id - 1);
		return true;
	}
	virtual HtmlView *get_view() override { return view; }
	virtual uint32_t get_document_epoch() const override { return 1; }
	virtual String get_page_url() const override { return "file://" + path; }
	virtual String get_page_title() const override { return path.get_file(); }
	virtual String get_source_outer_html(NodeId) override { return String(); }
	virtual String get_file_text(const String &p_file) override { return files.has(p_file) ? files[p_file] : String(); }
	virtual NodeId get_selected_node() override { return selected; }
	virtual void select_node(NodeId p_node) override { selected = p_node; }
	virtual void highlight_node(NodeId, const CdpHighlightStyle &) override {}
	virtual void hide_highlight() override {}
	virtual void set_inspect_mode(bool) override {}
	virtual void get_sheets(Vector<CdpSheet> &r_sheets) override { r_sheets = sheets; }
	virtual Array get_style_sections(NodeId) override { return Array(); }
	virtual bool get_inline_style(NodeId, String &, bool &) override { return false; }
	virtual bool make_inline_style_edit(NodeId, const String &, CdpFileEdit &, String &) override { return false; }
	virtual String apply_file_edits(const Vector<CdpFileEdit> &, const String &, uint32_t) override { return "no"; }
	Vector<Pair<String, String>> property_edits; // what edit_node_properties() was asked to write
	String property_edit_error;
	virtual String edit_node_properties(NodeId, const Vector<Pair<String, String>> &p_properties, const String &, uint32_t) override {
		property_edits = p_properties;
		return property_edit_error;
	}
	virtual String apply_dom_edit(const CdpDomEdit &, NodeId &) override { return "no"; }
	virtual String undo_dom_edit(bool) override { return "no"; }
	virtual bool get_new_rule_sheet(String &) override { return false; }
	virtual void force_pseudo_state(NodeId, bool, bool, bool) override {}
	virtual void set_grid_overlays(uint32_t, const Vector<CdpGridOverlay> &) override {}
	virtual void set_flex_overlays(uint32_t, const Vector<CdpFlexOverlay> &) override {}
	virtual void clear_overlays(uint32_t) override {}
	virtual CdpEmulation get_emulation(uint32_t) override { return CdpEmulation(); }
	virtual void set_emulation(uint32_t, const CdpEmulation &) override {}
	virtual String get_console_notice() override { return String(); }
	virtual uint32_t get_reload_count() const override { return reloads; }
	virtual bool console_runs_expressions() const override { return runs_expressions; }
	virtual CdpOutputLog *get_output_log() override { return output_log; }
	virtual void session_closed(uint32_t, int) override {}
};

// A view with the page loaded and laid out, a page, a server that is not listening and a session of it.
struct Fixture {
	CdpServer server;
	StubPage page;
	CdpMethodTable methods;
	CdpSession *session = nullptr;
	String dir;

	explicit Fixture(const String &p_html, const String &p_name = "page.html") {
		dir = OS::get_singleton()->get_cache_path().path_join("html_ui_cdp_test_" + itos(OS::get_singleton()->get_process_id()));
		DirAccess::make_dir_recursive_absolute(dir);
		page.path = dir.path_join(p_name);
		page.view = memnew(HtmlView);
		page.view->set_size(Size2(400, 300));
		page.view->set_allowed_roots(PackedStringArray({ "res://", dir }));
		page.view->load_html_string(p_html, page.path);
		page.view->update_now();
		cdp_register_accessibility(methods);
		cdp_register_resources(methods);
		session = memnew(CdpSession(&server, &page, &methods, 7));
	}
	~Fixture() {
		memdelete(session);
		memdelete(page.view);
		DirAccess::remove_absolute(dir.path_join("a.css"));
		DirAccess::remove_absolute(dir.path_join("pic.png"));
		DirAccess::remove_absolute(dir);
	}
	void write(const String &p_name, const String &p_text) {
		Ref<FileAccess> f = FileAccess::open(dir.path_join(p_name), FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(p_text);
	}
	NodeId by_id(const String &p_id) {
		Dom &dom = page.view->get_dom();
		for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
			if (dom.get(n).type == NODE_ELEMENT && String(dom.get(n).id) == p_id) {
				return n;
			}
		}
		return INVALID_NODE;
	}
	CdpResponse call(const String &p_method, const Dictionary &p_params = Dictionary()) {
		CdpResponse r;
		REQUIRE(methods.has(p_method));
		methods[p_method](*session, p_params, r);
		return r;
	}
};

static Dictionary params_of(const String &p_key, const Variant &p_value) {
	Dictionary d;
	d[p_key] = p_value;
	return d;
}

static Dictionary find_node(const Array &p_nodes, const String &p_role, const String &p_name) {
	for (int i = 0; i < p_nodes.size(); i++) {
		const Dictionary n = p_nodes[i];
		if (String(Dictionary(n["role"])["value"]) == p_role && String(Dictionary(n["name"])["value"]) == p_name) {
			return n;
		}
	}
	return Dictionary();
}

static Variant property(const Dictionary &p_node, const String &p_name) {
	const Array props = p_node.get("properties", Array());
	for (int i = 0; i < props.size(); i++) {
		const Dictionary p = props[i];
		if (String(p["name"]) == p_name) {
			return p["value"];
		}
	}
	return Variant();
}

static const char *A11Y_PAGE = "<html lang=\"en\"><head><title>Shop page</title></head><body>"
							   "<h1 id=\"h\">Shop</h1><button id=\"b\" aria-label=\"Buy now\">Buy</button><button id=\"off\" disabled>Off</button>"
							   "<div id=\"d\"></div><div id=\"g\" style=\"display:none\">gone</div><span id=\"s\" aria-hidden=\"true\">secret</span>"
							   "<input id=\"c\" type=\"checkbox\" checked aria-describedby=\"n\"><p id=\"n\">Terms apply</p></body></html>";

TEST_CASE("[HtmlUI][Accessibility][DevTools] the full tree has the roles, names, states and relations the screen reader gets, linked by id") {
	Fixture f(A11Y_PAGE);
	CdpResponse r = f.call("Accessibility.getFullAXTree");
	REQUIRE_FALSE(r.is_error());
	const Array nodes = r.result["nodes"];
	REQUIRE(nodes.size() > 6);
	const Dictionary root = nodes[0];
	CHECK(String(Dictionary(root["role"])["value"]) == "RootWebArea");
	CHECK(String(Dictionary(root["name"])["value"]) == "Shop page");
	CHECK_FALSE(root.has("parentId"));
	HashMap<String, Dictionary> by_id;
	for (int i = 0; i < nodes.size(); i++) {
		const Dictionary n = nodes[i];
		CHECK_FALSE(by_id.has(n["nodeId"]));
		by_id[n["nodeId"]] = n;
	}
	for (int i = 0; i < nodes.size(); i++) {
		const Dictionary n = nodes[i];
		for (const Variant &c : Array(n["childIds"])) {
			REQUIRE(by_id.has(c));
			CHECK(String(by_id[c]["parentId"]) == String(n["nodeId"]));
		}
	}
	const Dictionary heading = find_node(nodes, "heading", "Shop");
	REQUIRE(!heading.is_empty());
	CHECK(int(Dictionary(property(heading, "level"))["value"]) == 1);
	CHECK(int64_t(heading["backendDOMNodeId"]) == f.page.node_to_id(f.by_id("h")));
	const Dictionary buy = find_node(nodes, "button", "Buy now");
	REQUIRE(!buy.is_empty());
	CHECK(bool(Dictionary(property(buy, "focusable"))["value"]));
	const Array sources = Dictionary(buy["name"])["sources"];
	REQUIRE(sources.size() == 1);
	CHECK(String(Dictionary(sources[0])["attribute"]) == "aria-label");
	const Dictionary off = find_node(nodes, "button", "Off");
	REQUIRE(!off.is_empty());
	CHECK(bool(Dictionary(property(off, "disabled"))["value"]));
	const Dictionary checkbox = by_id[String::num_int64(f.page.node_to_id(f.by_id("c")))];
	CHECK(String(Dictionary(checkbox["role"])["value"]) == "checkbox");
	const Dictionary checked = property(checkbox, "checked");
	CHECK(String(checked["type"]) == "tristate");
	CHECK(String(checked["value"]) == "true");
	const Dictionary described = property(checkbox, "describedby");
	const Array related = described["relatedNodes"];
	REQUIRE(related.size() == 1);
	CHECK(int64_t(Dictionary(related[0])["backendDOMNodeId"]) == f.page.node_to_id(f.by_id("n")));
	CHECK(String(Dictionary(related[0])["text"]) == "Terms apply");
	// What the page hides is not in the tree.
	for (int i = 0; i < nodes.size(); i++) {
		const String name = Dictionary(Dictionary(nodes[i])["name"])["value"];
		CHECK(name != "gone");
		CHECK(name != "secret");
	}
}

TEST_CASE("[HtmlUI][Accessibility][DevTools] an element the tree leaves out is an ignored node with its reason, and a bad id is an error") {
	Fixture f(A11Y_PAGE);
	const char *const cases[][2] = { { "g", "notRendered" }, { "s", "ariaHiddenElement" }, { "d", "uninteresting" } };
	for (const auto &c : cases) {
		CdpResponse r = f.call("Accessibility.getPartialAXTree", params_of("nodeId", f.page.node_to_id(f.by_id(c[0]))));
		REQUIRE_FALSE(r.is_error());
		const Array nodes = r.result["nodes"];
		REQUIRE(nodes.size() >= 1);
		const Dictionary n = nodes[0];
		CHECK(bool(n["ignored"]));
		CHECK(String(Dictionary(Array(n["ignoredReasons"])[0])["name"]) == String(c[1]));
		CHECK(int64_t(n["backendDOMNodeId"]) == f.page.node_to_id(f.by_id(c[0])));
		CHECK(n.has("parentId"));
	}
	CHECK(f.call("Accessibility.getPartialAXTree", params_of("nodeId", 9999999)).is_error());
	CHECK(f.call("Accessibility.getChildAXNodes", params_of("id", "nope")).is_error());
	CHECK(f.call("Accessibility.getChildAXNodes", params_of("id", "99999999999999999999")).is_error());
	CHECK(f.call("Accessibility.getChildAXNodes").is_error());
}

TEST_CASE("[HtmlUI][Accessibility][DevTools] getPartialAXTree gives the node with its ancestors, siblings and children; queryAXTree filters by name and role") {
	Fixture f(A11Y_PAGE);
	CdpResponse r = f.call("Accessibility.getPartialAXTree", params_of("nodeId", f.page.node_to_id(f.by_id("b"))));
	Array nodes = r.result["nodes"];
	CHECK(int64_t(Dictionary(nodes[0])["backendDOMNodeId"]) == f.page.node_to_id(f.by_id("b")));
	CHECK(!find_node(nodes, "RootWebArea", "Shop page").is_empty());
	CHECK(!find_node(nodes, "button", "Off").is_empty());
	Dictionary alone;
	alone["nodeId"] = f.page.node_to_id(f.by_id("b"));
	alone["fetchRelatives"] = false;
	CHECK(Array(f.call("Accessibility.getPartialAXTree", alone).result["nodes"]).size() == 1);
	Dictionary q;
	q["role"] = "button";
	CHECK(Array(f.call("Accessibility.queryAXTree", q).result["nodes"]).size() == 2);
	q["accessibleName"] = "Buy now";
	CHECK(Array(f.call("Accessibility.queryAXTree", q).result["nodes"]).size() == 1);
	q["accessibleName"] = "Nothing";
	CHECK(Array(f.call("Accessibility.queryAXTree", q).result["nodes"]).size() == 0);
	Dictionary shallow;
	shallow["depth"] = 0;
	CHECK(Array(f.call("Accessibility.getFullAXTree", shallow).result["nodes"]).size() == 1);
}

TEST_CASE("[HtmlUI][DevTools][Resources] the files of a page: sheets, pictures and fonts, once each, with sizes, a missing file as failed") {
	Fixture f("<html><head><link rel=\"stylesheet\" href=\"a.css\"><style>.x { background: url('pic.png'); } /* url(commented.png) */ .y { src: url(\"data:image/png;base64,AAAA\") }</style></head>"
			  "<body><img src=\"pic.png\" alt=\"p\"><img src=\"missing.png\" alt=\"\"><div style=\"background-image: url(pic.png)\"></div><video poster=\"v.png\"></video></body></html>");
	f.write("a.css", "@font-face { font-family: T; src: url(\"fonts/t.woff2\") format('woff2'); }\n.z { background: url( pic.png ); }");
	f.write("pic.png", "12345");
	CdpSheet s;
	s.kind = CdpSheet::SHEET_FILE;
	s.file = f.dir.path_join("a.css");
	s.text = "@font-face { font-family: T; src: url(\"fonts/t.woff2\") format('woff2'); }\n.z { background: url( pic.png ); }";
	f.page.sheets.push_back(s);
	CdpSheet inline_sheet;
	inline_sheet.kind = CdpSheet::SHEET_STYLE;
	inline_sheet.file = f.page.path;
	inline_sheet.text = ".x { background: url('pic.png'); } /* url(commented.png) */ .y { src: url(\"data:image/png;base64,AAAA\") }";
	f.page.sheets.push_back(inline_sheet);
	CdpResponse r = f.call("Page.getResourceTree");
	REQUIRE_FALSE(r.is_error());
	const Array resources = Dictionary(r.result["frameTree"])["resources"];
	HashMap<String, Dictionary> by_name;
	for (int i = 0; i < resources.size(); i++) {
		const Dictionary d = resources[i];
		const String url = d["url"];
		CHECK_FALSE(by_name.has(url.get_file()));
		by_name[url.get_file()] = d;
	}
	CHECK(by_name.size() == 5); // a.css, pic.png, t.woff2, missing.png, v.png: no data: url, no comment
	REQUIRE(by_name.has("a.css"));
	CHECK(String(by_name["a.css"]["type"]) == "Stylesheet");
	CHECK(int(by_name["pic.png"]["contentSize"]) == 5);
	CHECK(String(by_name["pic.png"]["type"]) == "Image");
	CHECK_FALSE(by_name["pic.png"].has("failed"));
	CHECK(String(by_name["t.woff2"]["type"]) == "Font");
	CHECK(bool(by_name["t.woff2"]["failed"]));
	CHECK(bool(by_name["missing.png"]["failed"]));
	CHECK_FALSE(by_name.has("commented.png"));
}

// The URL DevTools gives a file: a Windows path keeps its drive letter after a third slash (file:///C:/...).
static String file_url_of(const String &p_path) {
	return p_path.begins_with("/") ? "file://" + p_path : "file:///" + p_path;
}

TEST_CASE("[HtmlUI][DevTools][Resources] only the files the page names can be read back") {
	Fixture f("<html><body><img src=\"pic.png\" alt=\"p\"></body></html>");
	f.write("pic.png", "12345");
	f.write("secret.txt", "no");
	Dictionary p;
	p["frameId"] = "f";
	p["url"] = file_url_of(f.dir.path_join("pic.png"));
	CdpResponse r = f.call("Page.getResourceContent", p);
	REQUIRE_FALSE(r.is_error());
	CHECK(bool(r.result["base64Encoded"]));
	CHECK(String(r.result["content"]) == "MTIzNDU=");
	p["url"] = file_url_of(f.dir.path_join("secret.txt"));
	CHECK(f.call("Page.getResourceContent", p).is_error());
	p["url"] = file_url_of(f.dir.path_join("../x"));
	CHECK(f.call("Page.getResourceContent", p).is_error());
	p["url"] = "";
	CHECK(f.call("Page.getResourceContent", p).is_error());
	CHECK(f.call("Page.getResourceContent").is_error());
	DirAccess::remove_absolute(f.dir.path_join("secret.txt"));
}

TEST_CASE("[HtmlUI][DevTools][Resources] a file outside the folders the page may read is failed and cannot be read through DevTools either") {
	Fixture f("<html><body><img src=\"pic.png\" alt=\"p\"><img src=\"/etc/hostname\" alt=\"h\"></body></html>");
	f.write("pic.png", "12345");
	CdpResponse r = f.call("Page.getResourceTree");
	const Array resources = Dictionary(r.result["frameTree"])["resources"];
	String outside_url;
	for (const Variant &v : resources) {
		if (String(Dictionary(v)["url"]).ends_with("/etc/hostname")) {
			outside_url = Dictionary(v)["url"];
			CHECK(bool(Dictionary(v)["failed"]));
		}
	}
	CHECK_FALSE(outside_url.is_empty());
	Dictionary p;
	p["url"] = outside_url;
	CHECK(f.call("Page.getResourceContent", p).is_error());
}

TEST_CASE("[HtmlUI][DevTools][Resources] CSS.getPlatformFontsForNode counts the glyphs of the text in an element, white space collapsed") {
	Fixture f("<html><body><p id=\"p\">  Hello   there  </p><div id=\"d\"><p>inner</p></div></body></html>");
	CdpResponse r = f.call("CSS.getPlatformFontsForNode", params_of("nodeId", f.page.node_to_id(f.by_id("p"))));
	REQUIRE_FALSE(r.is_error());
	const Array fonts = r.result["fonts"];
	REQUIRE(fonts.size() >= 1);
	int64_t glyphs = 0;
	for (const Variant &v : fonts) {
		glyphs += int64_t(Dictionary(v)["glyphCount"]);
		CHECK_FALSE(bool(Dictionary(v)["isCustomFont"]));
	}
	CHECK(glyphs == 11); // "Hello there"
	CHECK(Array(f.call("CSS.getPlatformFontsForNode", params_of("nodeId", f.page.node_to_id(f.by_id("d")))).result["fonts"]).size() == 0);
	CHECK(f.call("CSS.getPlatformFontsForNode", params_of("nodeId", 9999999)).is_error());
}

TEST_CASE("[HtmlUI][DevTools][Game] a page a script changed: what is the same node, what came, went and moved") {
	using HtmlUI::CdpNodeSnapshot;
	using HtmlUI::CdpTreeDiff;
	// A document with the children given, each a place and a generation.
	auto page = [](const Vector<Pair<int, int>> &p_children) {
		Vector<CdpNodeSnapshot> nodes;
		nodes.resize(8);
		for (CdpNodeSnapshot &n : nodes) {
			n.alive = false;
			n.listed = false;
		}
		CdpNodeSnapshot &root = nodes.write[0];
		root.alive = root.listed = true;
		HtmlUI::NodeId previous = HtmlUI::INVALID_NODE;
		for (const Pair<int, int> &c : p_children) {
			CdpNodeSnapshot &n = nodes.write[c.first];
			n.alive = n.listed = true;
			n.type = HtmlUI::NODE_ELEMENT;
			n.tag = "p";
			n.generation = c.second;
			n.parent = 0;
			if (previous == HtmlUI::INVALID_NODE) {
				nodes.write[0].first_child = c.first;
			} else {
				nodes.write[previous].next = c.first;
			}
			previous = c.first;
		}
		return nodes;
	};
	const Vector<CdpNodeSnapshot> before = page({ { 1, 1 }, { 2, 1 }, { 3, 1 }, { 4, 1 } });
	CdpTreeDiff diff;
	diff.compute_same_document(before, page({ { 1, 1 }, { 2, 1 }, { 3, 1 }, { 4, 1 } }));
	REQUIRE(diff.ok);
	for (int i = 0; i <= 4; i++) {
		CHECK(diff.old_of_new[i] == (HtmlUI::NodeId)i);
	}
	// 2 went and another node took its place in the arena; 5 is new.
	diff.compute_same_document(before, page({ { 1, 1 }, { 2, 2 }, { 3, 1 }, { 5, 1 }, { 4, 1 } }));
	CHECK(diff.old_of_new[2] == HtmlUI::INVALID_NODE);
	CHECK(diff.new_of_old[2] == HtmlUI::INVALID_NODE);
	CHECK(diff.old_of_new[5] == HtmlUI::INVALID_NODE);
	CHECK(diff.old_of_new[3] == 3);
	CHECK(diff.old_of_new[4] == 4);
	// The last one moved to the front: it alone is sent again.
	diff.compute_same_document(before, page({ { 4, 1 }, { 1, 1 }, { 2, 1 }, { 3, 1 } }));
	CHECK(diff.old_of_new[4] == HtmlUI::INVALID_NODE);
	CHECK(diff.old_of_new[1] == 1);
	CHECK(diff.old_of_new[2] == 2);
	CHECK(diff.old_of_new[3] == 3);
	diff.compute_same_document(Vector<CdpNodeSnapshot>(), before);
	CHECK_FALSE(diff.ok);
}

} // namespace TestHtmlUICdpDomains

#endif // TOOLS_ENABLED
