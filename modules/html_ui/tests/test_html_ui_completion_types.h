/**************************************************************************/
/*  test_html_ui_completion_types.h                                       */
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

#include "../dom/html_dom.h"
#include "../dom/html_parser.h"
#include "../language/lang_catalog.h"
#include "../language/lang_completion.h"
#include "../language/lang_media.h"
#include "../language/lang_model.h"
#include "../language/lang_script.h"
#include "../language/project_index.h"
#include "../style/style_engine.h"

#include "core/io/image_loader.h"
#include "tests/test_macros.h"

// Completion that asks the engine and the project's scripts (task 314): the media features `@media (` may name, the members of an
// object (`item.`), the files an attribute names, and the standard tag and attribute lists checked against what the engine parses.

namespace TestHtmlUICompletionTypes {

using namespace HtmlUI;

static Ref<ProjectIndexSnapshot> shop_project() {
	Ref<ProjectIndex> index;
	index.instantiate();
	index->update_file("res://scripts/shop.gd",
			"class_name Shop\n"
			"extends Control\n"
			"\n"
			"class Item:\n"
			"\tvar name := \"\"\n"
			"\tvar price: int = 0\n"
			"\tvar tags: Array[String] = []\n"
			"\tvar pos := Vector2(1, 2)\n"
			"\tfunc total(count: int) -> int:\n"
			"\t\treturn count * price\n"
			"\n"
			"var items: Array[Item] = []\n"
			"var stock = [{\"label\": \"a\", \"qty\": 1}, {\"label\": \"b\", \"qty\": 2}]\n"
			"var player: Player\n"
			"var user = {\n"
			"\t\"name\": \"x\",\n"
			"\thp = 3,\n"
			"}\n"
			"var tint := Color.RED\n"
			"var score := 0\n"
			"func best() -> Item:\n"
			"\treturn null\n"
			"func _on_buy(item):\n"
			"\tpass\n");
	index->update_file("res://scripts/player.gd",
			"class_name Player\n"
			"extends Node2D\n"
			"var health := 100\n"
			"var inventory: Array[Item] = []\n"
			"func heal(amount: int) -> void:\n"
			"\tpass\n");
	index->update_file("res://scripts/braced.gdb",
			"class_name Braced\n"
			"extends Node\n"
			"class Row {\n"
			"\tvar label := \"\"\n"
			"\tvar count: int = 0\n"
			"}\n"
			"var rows: Array[Row] = []\n");
	return index->get_snapshot();
}

static LangCompletionResult complete(const String &p_marked, const LangCompletionEnvironment &p_env = LangCompletionEnvironment(), const String &p_path = "res://pages/shop.html", bool p_forced = false) {
	Ref<ProjectIndexSnapshot> snapshot = shop_project(); // never a static Ref: freed after ObjectDB (TASKS.md trap 145)
	const int caret = p_marked.find("|");
	REQUIRE(caret >= 0);
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_marked.replace("|", ""));
	return lang_complete(**doc, caret, snapshot, p_env, p_forced);
}

static bool has(const LangCompletionResult &p_result, const String &p_label) {
	for (const LangCompletionItem &item : p_result.items) {
		if (item.label == p_label) {
			return true;
		}
	}
	return false;
}

static const LangCompletionItem *item_of(const LangCompletionResult &p_result, const String &p_label) {
	for (const LangCompletionItem &item : p_result.items) {
		if (item.label == p_label) {
			return &item;
		}
	}
	return nullptr;
}

// ---- Media features ----

TEST_CASE("[HtmlUI][EditorTools][Completion] @media ( offers the features the engine evaluates, and only those") {
	const LangCompletionResult r = complete("@media (|", LangCompletionEnvironment(), "res://t.css", true);
	CHECK_EQ(r.context, CONTEXT_CSS_AT_RULE_PRELUDE);
	CHECK(has(r, "prefers-color-scheme"));
	CHECK(has(r, "hover"));
	CHECK(has(r, "orientation"));
	CHECK(has(r, "-godot-input"));
	CHECK(has(r, "min-width"));
	CHECK(has(r, "max-height"));
	CHECK_EQ(item_of(r, "min-width")->kind, COMPLETION_MEDIA_FEATURE);
	// A feature the engine does not evaluate makes the condition false without a word: never offered.
	CHECK_FALSE(has(r, "nav-controls"));
	CHECK_FALSE(has(r, "video-dynamic-range"));
	// Only a number is prefixed: min-orientation is nonsense.
	CHECK_FALSE(has(r, "min-orientation"));
	CHECK_FALSE(has(r, "min-hover"));
	// Typing narrows nothing here (the popup matches), but the list opens by itself for a word being typed.
	const LangCompletionResult typed = complete("@media (min-wi|", LangCompletionEnvironment(), "res://t.css");
	CHECK(typed.automatic);
	CHECK(has(typed, "min-width"));
	CHECK_EQ(typed.replace, LangRange(8, 14));
}

TEST_CASE("[HtmlUI][EditorTools][Completion] the media feature list is what css_media_query_matches() evaluates, both ways") {
	REQUIRE_GT(LangMedia::get_features().size(), 20);
	for (const LangMediaFeature &f : LangMedia::get_features()) {
		const bool evaluated = LangMedia::evaluates("(" + f.name + ")") || LangMedia::evaluates("(min-" + f.name + ": 0)") || LangMedia::evaluates("(min-" + f.name + ": 0dppx)");
		CHECK_MESSAGE(evaluated, f.name);
		// A ranged feature takes its prefixes, and a discrete one does not.
		if (f.ranged) {
			CHECK_MESSAGE(f.values.is_empty(), f.name);
		}
	}
	// What the list left out, the engine does not evaluate, in any spelling.
	REQUIRE_FALSE(LangMedia::get_rejected_candidates().is_empty());
	for (const String &n : LangMedia::get_rejected_candidates()) {
		CHECK_MESSAGE(!LangMedia::evaluates("(" + n + ")"), n);
		CHECK_MESSAGE(!LangMedia::evaluates("(min-" + n + ": 0)"), n);
	}
	CHECK_FALSE(LangMedia::evaluates("(not-a-feature)"));
	CHECK_FALSE(LangMedia::evaluates("(min-not-a-feature: 0)"));
}

TEST_CASE("[HtmlUI][EditorTools][Completion] @media values come from what the feature answers with") {
	const LangCompletionResult scheme = complete("@media (prefers-color-scheme: |", LangCompletionEnvironment(), "res://t.css", true);
	CHECK(has(scheme, "light"));
	CHECK(has(scheme, "dark"));
	CHECK_FALSE(has(scheme, "reduce"));
	const LangCompletionResult contrast = complete("@media (prefers-contrast: |", LangCompletionEnvironment(), "res://t.css", true);
	CHECK(has(contrast, "more"));
	CHECK(has(contrast, "less"));
	CHECK(has(contrast, "custom"));
	const LangCompletionResult input = complete("@media (-godot-input: |", LangCompletionEnvironment(), "res://t.css", true);
	CHECK(has(input, "gamepad"));
	CHECK(has(input, "keyboard"));
	CHECK(has(complete("@media (orientation: p|", LangCompletionEnvironment(), "res://t.css"), "portrait"));
	CHECK(has(complete("@media (hover: |", LangCompletionEnvironment(), "res://t.css", true), "hover"));
	// A numeric feature has no keywords.
	CHECK(complete("@media (min-width: |", LangCompletionEnvironment(), "res://t.css", true).items.is_empty());
	// In a <style> block of a page the same.
	CHECK(has(complete("<style>@media (prefers-reduced-motion: |</style>", LangCompletionEnvironment(), "res://p.html", true), "reduce"));
}

TEST_CASE("[HtmlUI][EditorTools][Completion] @media: types and joining words, and nothing once the rule has a block") {
	const LangCompletionResult start = complete("@media |", LangCompletionEnvironment(), "res://t.css", true);
	CHECK(has(start, "screen"));
	CHECK(has(start, "not"));
	const LangCompletionResult joined = complete("@media (min-width: 600px) |", LangCompletionEnvironment(), "res://t.css", true);
	CHECK(has(joined, "and"));
	CHECK(has(joined, "or"));
	const LangCompletionResult second = complete("@media (min-width: 600px) and (|", LangCompletionEnvironment(), "res://t.css", true);
	CHECK(has(second, "max-width"));
	// Inside the block it is a declaration.
	const LangCompletionResult block = complete("@media (min-width: 600px) { .a { dis| } }", LangCompletionEnvironment(), "res://t.css");
	CHECK(has(block, "display"));
	CHECK_FALSE(has(block, "prefers-color-scheme"));
	// Another at-rule has its own prelude.
	CHECK_FALSE(has(complete("@supports (|", LangCompletionEnvironment(), "res://t.css", true), "prefers-color-scheme"));
}

// ---- What the scripts say of a type ----

TEST_CASE("[HtmlUI][EditorTools][Completion] the script scan reads types, dictionary keys and inner classes") {
	LangScriptInfo info;
	lang_scan_script(
			"class_name Shop\nextends Control\n"
			"class Item extends RefCounted:\n\tvar name := \"\"\n\tvar price: int = 0\n\tfunc total(count: int) -> int:\n\t\treturn count\n"
			"var items: Array[Item] = []\nvar pos := Vector2(1, 2)\nvar d = {\n\t\"a\": 1,\n\tb = 2,\n}\nvar rows = [{\"x\": 1}]\nvar n = 3\nvar f = 1.5\nvar s = \"t\"\nvar c := Color.RED\nvar inst := Item.new()\n"
			"func best() -> Item:\n\tpass\n",
			info);
	CHECK_EQ(info.class_name, String("Shop"));
	CHECK_EQ(info.extends_name, String("Control"));
	REQUIRE_EQ(info.classes.size(), 1);
	CHECK_EQ(info.classes[0].name, String("Item"));
	CHECK_EQ(info.classes[0].extends_name, String("RefCounted"));
	REQUIRE_EQ(info.classes[0].items.size(), 3);
	CHECK_EQ(info.classes[0].items[1].type, String("int"));
	CHECK_EQ(info.classes[0].items[2].type, String("int"));
	const auto item = [&](const String &p_name) -> const LangScriptItem * {
		for (const LangScriptItem &i : info.items) {
			if (i.name == p_name) {
				return &i;
			}
		}
		return nullptr;
	};
	CHECK_EQ(item("items")->type, String("Array[Item]"));
	CHECK_EQ(item("pos")->type, String("Vector2"));
	CHECK_EQ(item("d")->type, String("Dictionary"));
	CHECK(item("d")->keys == Vector<String>({ "a", "b" }));
	CHECK_EQ(item("rows")->type, String("Array[Dictionary]"));
	CHECK(item("rows")->element_keys == Vector<String>({ "x" }));
	CHECK_EQ(item("n")->type, String("int"));
	CHECK_EQ(item("f")->type, String("float"));
	CHECK_EQ(item("s")->type, String("String"));
	CHECK_EQ(item("c")->type, String("const:Color"));
	CHECK_EQ(item("inst")->type, String("Item"));
	CHECK_EQ(item("best")->type, String("Item"));
	// A line indented under a func is not a member of anything.
	LangScriptInfo nested;
	lang_scan_script("func f():\n\tvar local = 1\nvar top = 2\n", nested);
	REQUIRE_EQ(nested.items.size(), 2);
	CHECK_EQ(nested.items[1].name, String("top"));
}

TEST_CASE("[HtmlUI][EditorTools][Completion] item.| offers the members of the row's type, from the script's declarations") {
	const LangCompletionResult item = complete("<ul><li bind:for=\"item in items\" bind:text=\"item.|\"></li></ul>");
	CHECK_EQ(item.context, CONTEXT_HTML_BINDING);
	CHECK(item.automatic);
	CHECK(has(item, "name"));
	CHECK(has(item, "price"));
	CHECK(has(item, "tags"));
	CHECK(has(item, "pos"));
	CHECK(has(item, "total"));
	CHECK_EQ(item_of(item, "total")->kind, COMPLETION_METHOD);
	CHECK_EQ(item_of(item, "total")->insert, String("total()"));
	CHECK_EQ(item_of(item, "price")->kind, COMPLETION_MEMBER);
	CHECK_EQ(item_of(item, "price")->detail, String("int"));
	// Not what the page's own script has, and not the engine's callbacks.
	CHECK_FALSE(has(item, "score"));
	CHECK_FALSE(has(item, "_ready"));
	// The typed part is what follows the dot.
	const LangCompletionResult typed = complete("<ul><li bind:for=\"item in items\" bind:text=\"item.pr|\"></li></ul>");
	CHECK(has(typed, "price"));
	CHECK_EQ(typed.replace.length(), 2);
	// A String member has the String's methods.
	CHECK(has(complete("<ul><li bind:for=\"item in items\" bind:text=\"item.name.|\"></li></ul>"), "to_upper"));
	// The row's index is an int, and an int has no members.
	CHECK(complete("<ul><li bind:for=\"item, i in items\" bind:text=\"i.|\"></li></ul>").items.is_empty());
	CHECK_FALSE(has(complete("<ul><li bind:for=\"item in items\" bind:text=\"score.|\"></li></ul>"), "price"));
}

TEST_CASE("[HtmlUI][EditorTools][Completion] a path follows members, indexing and calls to the type it ends in") {
	// A built-in type: the members and methods the engine's Variant says.
	const LangCompletionResult pos = complete("<li bind:for=\"item in items\" bind:text=\"item.pos.|\"></li>");
	CHECK(has(pos, "x"));
	CHECK(has(pos, "y"));
	CHECK(has(pos, "length"));
	CHECK_EQ(item_of(pos, "x")->detail, String("float"));
	// An element of a typed array, then a String's methods.
	CHECK(has(complete("<li bind:for=\"item in items\" bind:text=\"item.tags[0].|\"></li>"), "to_upper"));
	// A nested row loops over a member of the outer one.
	const LangCompletionResult nested = complete("<li bind:for=\"item in items\"><b bind:for=\"t in item.tags\" bind:text=\"t.|\"></b></li>");
	CHECK(has(nested, "to_upper"));
	CHECK(has(nested, "length"));
	// A call of a func that says what it returns.
	const LangCompletionResult best = complete("<p bind:text=\"best().|\"></p>");
	CHECK(has(best, "price"));
	// A class by class_name, and what it extends natively.
	const LangCompletionResult player = complete("<p bind:text=\"player.|\"></p>");
	CHECK(has(player, "health"));
	CHECK(has(player, "heal"));
	CHECK(has(player, "position")); // Node2D's
	CHECK(has(player, "get_parent")); // Node's
	// A class named in another script's declaration, read through its class_name.
	CHECK(has(complete("<p bind:for=\"it in player.inventory\" bind:text=\"it.|\"></p>"), "price"));
	// A dictionary literal's keys; a color constant's channels.
	const LangCompletionResult user = complete("<p bind:text=\"user.|\"></p>");
	CHECK(has(user, "name"));
	CHECK(has(user, "hp"));
	CHECK_EQ(item_of(user, "name")->detail, String("member"));
	CHECK(has(complete("<p bind:text=\"tint.|\"></p>"), "r"));
	// The dictionaries of an array literal.
	const LangCompletionResult row = complete("<p bind:for=\"row in stock\" bind:text=\"row.|\"></p>");
	CHECK(has(row, "label"));
	CHECK(has(row, "qty"));
	// The event of a handler is an HtmlEvent.
	const LangCompletionResult event = complete("<button on:click=\"$event.|\"></button>");
	CHECK_EQ(event.context, CONTEXT_HTML_HANDLER);
	CHECK_FALSE(event.items.is_empty());
	// A handler sees the row too.
	CHECK(has(complete("<li bind:for=\"item in items\"><button on:click=\"item.|\"></button></li>"), "price"));
	// A braced script's inner class is read the same.
	CHECK(has(complete("<li bind:for=\"r in rows\" bind:text=\"r.|\"></li>"), "label"));
}

TEST_CASE("[HtmlUI][EditorTools][Completion] where the type is not known, nothing is offered after the dot") {
	CHECK(complete("<p bind:text=\"nothing.|\"></p>").items.is_empty());
	CHECK(complete("<p bind:text=\"score.|\"></p>").items.is_empty()); // An int has no members.
	CHECK(complete("<li bind:for=\"item in nothing\" bind:text=\"item.|\"></li>").items.is_empty());
	CHECK(complete("<p bind:text=\"player.missing.|\"></p>").items.is_empty());
	CHECK(complete("<p bind:text=\"user.name.|\"></p>").items.is_empty());
	// A path that is not a path.
	CHECK(complete("<p bind:text=\"(a + b).|\"></p>").items.is_empty());
}

TEST_CASE("[HtmlUI][EditorTools][Completion] the model types: resolve, element_of and members_of") {
	const LangModelContext context = LangModelContext::from_snapshot(shop_project(), "res://pages/shop.html");
	CHECK_EQ(LangModel::resolve(context, "items").name, String("Array"));
	CHECK_EQ(LangModel::resolve(context, "items").element, String("Item"));
	CHECK_EQ(LangModel::resolve(context, "items[2]").name, String("Item"));
	CHECK_EQ(LangModel::resolve(context, "items[2].pos").name, String("Vector2"));
	CHECK_EQ(LangModel::resolve(context, "items[ 1 + 1 ].price").name, String("int"));
	CHECK_EQ(LangModel::resolve(context, "best().pos.x").name, String("float"));
	CHECK_EQ(LangModel::resolve(context, "player.health").name, String("int"));
	CHECK_FALSE(LangModel::resolve(context, "player.nothing").is_known());
	CHECK_FALSE(LangModel::resolve(context, "").is_known());
	CHECK_FALSE(LangModel::resolve(context, "items.").is_known());
	CHECK(LangModel::is_builtin_type("Vector2"));
	CHECK_FALSE(LangModel::is_builtin_type("Item"));
	CHECK_FALSE(LangModel::is_builtin_type("Node"));
	// Typed arrays of the engine keep their element: Node.get_children() is Array[Node].
	LangModelContext with_node;
	with_node.variables["n"] = LangModel::type_from_text("Node");
	CHECK_EQ(LangModel::resolve(with_node, "n.get_children()").element, String("Node"));
	CHECK_EQ(LangModel::resolve(with_node, "n.get_children()[0].name").name, String("StringName"));
}

// ---- Files ----

static LangCompletionEnvironment files_env() {
	LangCompletionEnvironment env;
	env.files = { "res://a/theme.css", "res://a/pic.png", "res://a/clip.ogv", "res://a/sound.ogg", "res://a/page.html", "res://a/anim.json", "res://a/icon.svg", "res://a/data.bin" };
	return env;
}

static Vector<String> files_first(const LangCompletionResult &p_result) {
	Vector<LangCompletionItem> sorted = p_result.items;
	struct Less {
		bool operator()(const LangCompletionItem &a, const LangCompletionItem &b) const { return a.rank < b.rank; }
	};
	sorted.sort_custom<Less>();
	Vector<String> out;
	for (const LangCompletionItem &i : sorted) {
		out.push_back(i.label);
	}
	return out;
}

// Where a label is in a list, or past the end when it is not there (so a missing file is never "first").
static int position(const Vector<String> &p_list, const String &p_label) {
	const int at = p_list.find(p_label);
	return at < 0 ? 100000 : at;
}

TEST_CASE("[HtmlUI][EditorTools][Completion] src and href offer the files the element is for first, then the rest") {
	const Vector<String> img = files_first(complete("<img src=\"|\">", files_env(), "res://pages/shop.html", true));
	REQUIRE_EQ(img.size(), 8);
	CHECK(position(img, "res://a/pic.png") < 2);
	CHECK(position(img, "res://a/icon.svg") < 2);
	CHECK(position(img, "res://a/theme.css") >= 2); // Still offered: an unusual file may be what is meant.
	CHECK_EQ(item_of(complete("<img src=\"|\">", files_env(), "res://pages/shop.html", true), "res://a/pic.png")->detail, String("image"));
	CHECK_EQ(item_of(complete("<img src=\"|\">", files_env(), "res://pages/shop.html", true), "res://a/theme.css")->detail, String("file"));
	const Vector<String> link = files_first(complete("<link rel=\"stylesheet\" href=\"|\">", files_env(), "res://pages/shop.html", true));
	CHECK_EQ(link[0], String("res://a/theme.css"));
	const Vector<String> icon = files_first(complete("<link rel=\"icon\" href=\"|\">", files_env(), "res://pages/shop.html", true));
	CHECK(position(icon, "res://a/pic.png") < 2);
	CHECK(position(icon, "res://a/theme.css") >= 2);
	CHECK_EQ(files_first(complete("<video src=\"|\"></video>", files_env(), "res://pages/shop.html", true))[0], String("res://a/clip.ogv"));
	CHECK_EQ(files_first(complete("<audio src=\"|\"></audio>", files_env(), "res://pages/shop.html", true))[0], String("res://a/sound.ogg"));
	CHECK_EQ(files_first(complete("<video><source src=\"|\"></video>", files_env(), "res://pages/shop.html", true))[0], String("res://a/clip.ogv"));
	CHECK(position(files_first(complete("<video poster=\"|\"></video>", files_env(), "res://pages/shop.html", true)), "res://a/pic.png") < 2);
	CHECK_EQ(files_first(complete("<a href=\"|\">x</a>", files_env(), "res://pages/shop.html", true))[0], String("res://a/page.html"));
	CHECK_EQ(files_first(complete("<lottie src=\"|\"></lottie>", files_env(), "res://pages/shop.html", true))[0], String("res://a/anim.json"));
	// An element with no preference keeps the plain list.
	const LangCompletionResult any = complete("<div src=\"|\"></div>", files_env(), "res://pages/shop.html", true);
	for (const LangCompletionItem &i : any.items) {
		CHECK_EQ(i.detail, String("file"));
	}
}

TEST_CASE("[HtmlUI][EditorTools][Completion] the extensions an attribute prefers are ones the engine reads") {
	List<String> loaders;
	ImageLoader::get_recognized_extensions(&loaders);
	REQUIRE_FALSE(loaders.is_empty());
	for (const String &ext : lang_get_file_extensions("image").split(" ")) {
		bool known = false;
		for (const String &l : loaders) {
			known = known || l.to_lower() == ext;
		}
		CHECK_MESSAGE(known, ext);
	}
	CHECK_EQ(lang_get_file_extensions("video"), String("ogv"));
	CHECK_EQ(lang_get_file_extensions("style sheet"), String("css"));
	CHECK_EQ(lang_get_file_extensions("nothing"), String());
}

// ---- The built-in tag and attribute lists against the engine ----

static String parse_as_template_child(const String &p_tag, const String &p_source) {
	Dom dom;
	REQUIRE(html_parse_document("<template id=t></template>", dom) == OK);
	NodeId context = INVALID_NODE;
	for (NodeId n = 0; n != INVALID_NODE; n = dom.next_in_tree_order(n, 0)) {
		if (dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == "template") {
			context = n;
			break;
		}
	}
	REQUIRE(context != INVALID_NODE);
	Vector<NodeId> nodes;
	REQUIRE(html_parse_fragment(p_source, dom, context, nodes) == OK);
	for (NodeId n : nodes) {
		if (dom.get(n).type == NODE_ELEMENT && String(dom.get(n).tag) == p_tag) {
			return dom.serialize(n);
		}
	}
	return String();
}

TEST_CASE("[HtmlUI][EditorTools][Completion] every standard tag is an element the engine's parser keeps") {
	// The elements the parser drops or moves out of a fragment: the document's own, which a fragment cannot hold.
	const Vector<String> document_elements = { "html", "head", "body" };
	int checked = 0;
	for (const String &tag : lang_get_standard_tags()) {
		if (document_elements.has(tag)) {
			continue;
		}
		const String parsed = parse_as_template_child(tag, "<" + tag + ">x</" + tag + ">");
		const String message = "<" + tag + "> does not survive the parser";
		CHECK_MESSAGE(!parsed.is_empty(), message);
		checked++;
	}
	CHECK_GT(checked, 90);
	// The control: a name the parser does not keep as an element is caught by the same check (a `<frame>` is dropped outside a frameset).
	CHECK(parse_as_template_child("frame", "<frame>x</frame>").is_empty());
}

TEST_CASE("[HtmlUI][EditorTools][Completion] every element the engine's user agent style sheet names is offered") {
	Vector<String> offered = lang_get_standard_tags();
	for (const LangElementInfo &el : LangCatalog::get_elements()) {
		offered.push_back(el.name);
	}
	// The type selectors of the user agent style sheet.
	String ua = css_get_ua_stylesheet_text();
	REQUIRE_FALSE(ua.is_empty());
	// Without the comments, whose words are not selectors.
	while (ua.contains("/*") && ua.find("*/", ua.find("/*")) > 0) {
		const int open = ua.find("/*");
		ua = ua.left(open) + ua.substr(ua.find("*/", open) + 2);
	}
	// Styled for old pages and deliberately not offered (obsolete in HTML), and an element the engine makes for itself.
	const Vector<String> not_offered = { "acronym", "big", "center", "dir", "listing", "plaintext", "strike", "tt", "xmp", "godot-virtual-cursor" };
	int named = 0;
	for (const String &rule : ua.split("}")) {
		const int brace = rule.find("{");
		if (brace < 0) {
			continue;
		}
		for (String selector : rule.left(brace).split(",")) {
			selector = selector.strip_edges();
			const int space = selector.find(" ");
			// A type selector on its own or as the first compound: `ul`, `table`, `ruby`.
			String first = space >= 0 ? selector.left(space) : selector;
			const int cut = MIN(MIN(first.find(":") < 0 ? first.length() : first.find(":"), first.find("[") < 0 ? first.length() : first.find("[")), MIN(first.find(".") < 0 ? first.length() : first.find("."), first.find("#") < 0 ? first.length() : first.find("#")));
			first = first.left(cut);
			if (first.is_empty() || first == "*" || first.begins_with("@") || first.begins_with("-") || first.begins_with("/")) {
				continue;
			}
			bool simple = true;
			for (int i = 0; i < first.length() && simple; i++) {
				simple = (first[i] >= 'a' && first[i] <= 'z') || (first[i] >= '0' && first[i] <= '9') || first[i] == '-';
			}
			if (!simple) {
				continue;
			}
			if (not_offered.has(first)) {
				continue;
			}
			named++;
			const String message = "the user agent style sheet names <" + first + ">, which completion does not offer";
			CHECK_MESSAGE(offered.has(first), message);
		}
	}
	CHECK_GT(named, 40);
}

TEST_CASE("[HtmlUI][EditorTools][Completion] every standard attribute of the built-in lists reaches the engine's tree on its element") {
	const Vector<String> pairs = lang_get_standard_attributes();
	REQUIRE_GT(pairs.size(), 100);
	for (const String &pair : pairs) {
		const Vector<String> parts = pair.split(" ");
		const String tag = parts[0] == "*" ? String("div") : parts[0];
		const String attribute = parts[1];
		if (attribute.begins_with("aria-") || attribute.begins_with("data-")) {
			continue;
		}
		// An element that needs a parent the fragment gives it.
		Dom dom;
		REQUIRE(html_parse_document("<template id=t></template>", dom) == OK);
		NodeId context = INVALID_NODE;
		for (NodeId n = 0; n != INVALID_NODE; n = dom.next_in_tree_order(n, 0)) {
			if (dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == "template") {
				context = n;
				break;
			}
		}
		Vector<NodeId> nodes;
		REQUIRE(html_parse_fragment("<" + tag + " " + attribute + "=\"1\"></" + tag + ">", dom, context, nodes) == OK);
		bool found = false;
		for (NodeId n : nodes) {
			if (dom.get(n).type == NODE_ELEMENT && String(dom.get(n).tag) == tag) {
				found = dom.has_attribute(n, StringName(attribute));
			}
		}
		CHECK_MESSAGE(found, pair);
	}
	// A global attribute is offered with every tag it may be on.
	CHECK(lang_get_standard_attributes().has("* class"));
	CHECK(lang_get_standard_attributes().has("img src"));
	CHECK_FALSE(lang_get_standard_attributes().has("img href"));
}

} // namespace TestHtmlUICompletionTypes

#endif // TOOLS_ENABLED
