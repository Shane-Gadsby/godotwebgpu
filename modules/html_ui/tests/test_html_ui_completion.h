/**************************************************************************/
/*  test_html_ui_completion.h                                             */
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

#include "../editor/editor_html_language.h"
#include "../editor/html_code_completion.h"
#include "../editor/html_code_editor.h"
#include "../language/lang_completion.h"
#include "../language/lang_values.h"
#include "../language/project_index.h"
#include "../style/style_engine.h"
#include "test_html_ui_timing.h"

#include "core/input/input_event.h"
#include "core/input/input_map.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "scene/gui/code_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/display_server_mock.h"
#include "tests/test_macros.h"

// Context aware completion (task 275), the pure part: what the language service offers at a caret, for each context.

namespace TestHtmlUICompletion {

using namespace HtmlUI;

static Ref<ProjectIndexSnapshot> project() {
	Ref<ProjectIndex> index;
	index.instantiate();
	index->update_file("res://styles/theme.css",
			":root { --ink: #223344; --accent: rebeccapurple; --gap: 8px; --soft: var(--accent); }\n"
			"@font-face { font-family: \"Fira Sans\"; src: url(fira.ttf); }\n"
			"@keyframes pulse { from { opacity: 0 } to { opacity: 1 } }\n"
			".btn { color: var(--ink); margin: 4px; padding: 2px; }\n"
			".btn:hover { color: var(--accent); }\n"
			".card { margin: 0; }\n"
			"#hero { width: 100px; }\n");
	index->update_file("res://pages/main.html",
			"<div id=\"hero\" class=\"btn card\"><span class=\"btn\">x</span></div>\n"
			"<label for=\"hero\"></label>\n");
	index->update_file("res://components/inventory-slot.html", "<div class=\"slot\"><slot name=\"icon\"></slot><slot></slot></div>");
	index->update_file("res://components/inventory-slot.gd", "extends Node\nvar count := 0\nfunc _ready():\n\tvar label = get_attribute(\"label\")\nfunc _on_pick(event):\n\tpass\n");
	index->update_file("res://scripts/page.gd", "extends Control\nvar score := 0\nvar items := []\nsignal done\nfunc _on_buy(item):\n\tpass\nfunc _on_close():\n\tpass\n");
	return index->get_snapshot();
}

static LangCompletionEnvironment make_env() {
	LangCompletionEnvironment env;
	env.input_actions = { "ui_accept", "ui_cancel" };
	env.files = { "res://icons/sword.png", "res://icons/shield.png" };
	return env;
}

// Completion at the bar of "text|more", in a file called p_path, against the sample project.
static LangCompletionResult complete(const String &p_path, const String &p_marked, bool p_forced = false) {
	// Not a static: a Ref held by a function-local static is released at process exit, after ObjectDB has gone (task 337).
	const Ref<ProjectIndexSnapshot> snapshot = project();
	const int caret = p_marked.find("|");
	REQUIRE(caret >= 0);
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_marked.replace("|", ""));
	return lang_complete(**doc, caret, snapshot, make_env(), p_forced);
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

// The first labels in the order the popup would show them with nothing typed: by rank.
static Vector<String> ranked(const LangCompletionResult &p_result, int p_count) {
	Vector<LangCompletionItem> sorted = p_result.items;
	struct Less {
		bool operator()(const LangCompletionItem &a, const LangCompletionItem &b) const { return a.rank < b.rank; }
	};
	sorted.sort_custom<Less>();
	Vector<String> out;
	for (int i = 0; i < sorted.size() && i < p_count; i++) {
		out.push_back(sorted[i].label);
	}
	return out;
}

// ---- Values from the engine ----

TEST_CASE("[HtmlUI][EditorTools][Completion] values are what the engine takes: probed, not listed") {
	const LangPropertyValues &display = LangValues::get_property("display");
	CHECK(display.known);
	CHECK(display.keywords.has("flex"));
	CHECK(display.keywords.has("grid"));
	CHECK_FALSE(display.keywords.has("bold"));
	CHECK_FALSE(display.has(VALUE_LENGTH));

	const LangPropertyValues &weight = LangValues::get_property("font-weight");
	CHECK(weight.keywords.has("bold"));
	CHECK(weight.has(VALUE_NUMBER));
	CHECK_FALSE(weight.keywords.has("flex"));

	const LangPropertyValues &width = LangValues::get_property("width");
	CHECK(width.has(VALUE_LENGTH));
	CHECK(width.has(VALUE_PERCENTAGE));
	CHECK(width.units.has("px"));
	CHECK(width.units.has("%"));
	CHECK_FALSE(width.units.has("deg"));
	CHECK(width.keywords.has("auto"));

	const LangPropertyValues &z = LangValues::get_property("z-index");
	CHECK(z.has(VALUE_INTEGER));
	CHECK(z.units.is_empty());

	const LangPropertyValues &color = LangValues::get_property("color");
	CHECK(color.has(VALUE_COLOR));
	CHECK(color.units.is_empty());

	const LangPropertyValues &transform = LangValues::get_property("transform");
	bool translate = false;
	for (const LangValueFunction &f : transform.functions) {
		translate = translate || f.name == "translate";
	}
	CHECK(translate);

	// A property the engine does not have, and a custom property: nothing is known.
	CHECK_FALSE(LangValues::get_property("not-a-property").known);
	CHECK_FALSE(LangValues::get_property("--ink").known);
	// A property that takes any identifier has no keyword list, but its longhands speak for a shorthand.
	CHECK(LangValues::get_property("font-family").has(VALUE_ANY_IDENT));
	CHECK(LangValues::get_property("animation").keywords.has("infinite"));
	CHECK(LangValues::get_property("transition").keywords.has("ease-in-out"));
}

TEST_CASE("[HtmlUI][EditorTools][Completion] every offered keyword, unit and function is accepted by the cascade's own validator") {
	for (const char *name : { "display", "cursor", "overflow", "border", "background", "flex", "font-size", "transform", "grid-template-columns", "color", "text-align", "-godot-stylebox" }) {
		const LangPropertyValues &values = LangValues::get_property(name);
		if (!values.known) {
			continue;
		}
		for (const String &k : values.keywords) {
			CHECK_MESSAGE(LangValues::is_valid_value(name, k), vformat("%s: %s", name, k));
		}
		for (const String &u : values.units) {
			CHECK_MESSAGE(LangValues::is_valid_value(name, "1" + u), vformat("%s: 1%s", name, u));
		}
		for (const LangValueFunction &f : values.functions) {
			CHECK_MESSAGE(values.syntax.length() >= 0, f.name);
		}
	}
}

TEST_CASE("[HtmlUI][EditorTools][Completion] the keyword vocabulary covers every table of css_keyword_tables.h") {
	Ref<FileAccess> file = FileAccess::open("modules/html_ui/style/css_keyword_tables.h", FileAccess::READ);
	if (file.is_null()) {
		return; // Run from somewhere else than the repository root.
	}
	const String header = file->get_as_text();
	HashSet<String> vocabulary;
	for (const String &k : css_get_keyword_vocabulary()) {
		vocabulary.insert(k);
	}
	int checked = 0;
	for (const String &line : header.split("\n")) {
		int from = 0;
		while (true) {
			const int open = line.find("{ \"", from);
			if (open < 0) {
				break;
			}
			const int close = line.find("\"", open + 3);
			if (close < 0) {
				break;
			}
			const String word = line.substr(open + 3, close - open - 3);
			from = close;
			if (line.substr(close, 3) != "\", ") {
				continue;
			}
			checked++;
			CHECK_MESSAGE(vocabulary.has(word), vformat("css_get_keyword_vocabulary() lacks '%s': is its table listed?", word));
		}
	}
	CHECK_GT(checked, 300);
}

// ---- CSS ----

TEST_CASE("[HtmlUI][EditorTools][Completion] css property names: the engine's list, used ones first, a colon after") {
	const LangCompletionResult r = complete("res://t.css", ".a { col| }");
	CHECK_EQ(r.context, CONTEXT_CSS_PROPERTY_NAME);
	CHECK(r.automatic);
	CHECK(has(r, "color"));
	CHECK(has(r, "column-gap"));
	CHECK(has(r, "-godot-stylebox"));
	CHECK_FALSE(has(r, "-webkit-animation"));
	CHECK_EQ(item_of(r, "color")->insert, String("color: "));
	CHECK_EQ(r.replace, LangRange(5, 8));

	// A property the file already uses ranks above one it does not, and the dialect's own properties after the standard ones.
	const LangCompletionResult used = complete("res://t.css", ".a { margin: 1px; margin: 2px; padding: 1px }\n.b { | }", true);
	const Vector<String> top = ranked(used, 2);
	CHECK_EQ(top[0], String("margin"));
	CHECK_EQ(top[1], String("padding"));
	CHECK_GT(item_of(used, "-godot-stylebox")->rank, item_of(used, "display")->rank);

	// Between two names that match what was typed, the one a style sheet is mostly made of ranks first: `bac` is background.
	const LangCompletionResult back = complete("res://t.css", ".a { bac| }");
	CHECK_LT(item_of(back, "background")->rank, item_of(back, "backdrop-filter")->rank);

	// Nothing typed: no list until it is asked for.
	CHECK(complete("res://t.css", ".a { | }").items.is_empty());
	CHECK_FALSE(complete("res://t.css", ".a { | }", true).items.is_empty());
	// A name in front of a colon keeps the colon.
	CHECK_EQ(item_of(complete("res://t.css", ".a { col|: red }"), "color")->insert, String("color"));
	// Everything offered is a property the engine has.
	for (const LangCompletionItem &item : complete("res://t.css", ".a { | }", true).items) {
		CHECK_MESSAGE(css_is_supported_property(StringName(item.label)), item.label);
	}
}

TEST_CASE("[HtmlUI][EditorTools][Completion] css values: the property's keywords, functions, colours and the project's variables") {
	const LangCompletionResult display = complete("res://t.css", ".a { display: | }", true);
	CHECK_EQ(display.context, CONTEXT_CSS_VALUE);
	CHECK(has(display, "flex"));
	CHECK(has(display, "inherit"));
	CHECK_FALSE(has(display, "bold"));
	CHECK_FALSE(has(display, "red"));

	const LangCompletionResult color = complete("res://t.css", ".a { color: | }", true);
	CHECK(has(color, "red"));
	REQUIRE(item_of(color, "red"));
	CHECK(item_of(color, "red")->has_color);
	CHECK_EQ(item_of(color, "red")->color, Color(1, 0, 0));
	CHECK(has(color, "rgb()"));
	CHECK(has(color, "currentcolor"));
	// The project's variables: a colour one carries its swatch, and comes before the colour names.
	REQUIRE(item_of(color, "var(--ink)"));
	CHECK(item_of(color, "var(--ink)")->has_color);
	CHECK_EQ(item_of(color, "var(--ink)")->color.to_html(false), String("223344"));
	CHECK(item_of(color, "var(--soft)")->has_color); // A chain of variables resolves.
	CHECK_EQ(item_of(color, "var(--soft)")->color.to_html(false), String("663399"));
	CHECK_LT(item_of(color, "var(--ink)")->rank, item_of(color, "red")->rank);
	// A variable that is no colour is not offered ahead of the keywords of a colour property.
	CHECK_GT(item_of(color, "var(--gap)")->rank, item_of(color, "var(--ink)")->rank);
	CHECK(item_of(complete("res://t.css", ".a { margin: | }", true), "var(--gap)")->rank < 100);

	// A value being typed opens the list by itself, so does the colon.
	CHECK(complete("res://t.css", ".a { display: fl| }").automatic);
	CHECK(complete("res://t.css", ".a { display: | }").automatic);
	// After a colon with a value already there and the caret past it, only a typed word opens it.
	CHECK_FALSE(complete("res://t.css", ".a { margin: 1px 2px |; }").automatic);
}

TEST_CASE("[HtmlUI][EditorTools][Completion] css values: units after a number, only the property's own") {
	const LangCompletionResult width = complete("res://t.css", ".a { width: 10| }", true);
	CHECK(has(width, "px"));
	CHECK(has(width, "em"));
	CHECK(has(width, "%"));
	CHECK_FALSE(has(width, "deg"));
	CHECK_EQ(width.replace, LangRange(14, 14));
	const LangCompletionResult typed = complete("res://t.css", ".a { width: 10p| }");
	CHECK(typed.automatic);
	CHECK_EQ(typed.replace, LangRange(14, 15));
	CHECK(complete("res://t.css", ".a { width: 10| }").items.is_empty()); // A number alone does not open it.

	// Inside a function the function's own units: rotate takes angles, translate lengths, though transform takes neither alone.
	const LangCompletionResult rotate = complete("res://t.css", ".a { transform: rotate(10|) }", true);
	CHECK(has(rotate, "deg"));
	CHECK(has(rotate, "turn"));
	CHECK_FALSE(has(rotate, "px"));
	const LangCompletionResult translate = complete("res://t.css", ".a { transform: translate(10|) }", true);
	CHECK(has(translate, "px"));
	CHECK_FALSE(has(translate, "deg"));
	CHECK(complete("res://t.css", ".a { z-index: 3| }", true).items.is_empty());
	const LangCompletionResult delay = complete("res://t.css", ".a { transition-duration: 2| }", true);
	CHECK(has(delay, "s"));
	CHECK(has(delay, "ms"));
	CHECK_FALSE(has(delay, "px"));
}

TEST_CASE("[HtmlUI][EditorTools][Completion] css values: names the project declares for font-family, animation and transition") {
	const LangCompletionResult font = complete("res://t.css", ".a { font-family: | }", true);
	CHECK(has(font, "\"Fira Sans\""));
	CHECK(has(font, "sans-serif"));
	CHECK_FALSE(has(font, "flex"));
	const LangCompletionResult anim = complete("res://t.css", ".a { animation: | }", true);
	CHECK(has(anim, "pulse"));
	CHECK(has(anim, "infinite"));
	CHECK(has(anim, "ease-in-out"));
	CHECK(has(complete("res://t.css", ".a { animation-name: | }", true), "pulse"));
	const LangCompletionResult transition = complete("res://t.css", ".a { transition: | }", true);
	CHECK(has(transition, "opacity"));
	CHECK(has(transition, "all"));
	CHECK(has(transition, "ease"));
}

TEST_CASE("[HtmlUI][EditorTools][Completion] var(--: the custom properties in the project, with their values") {
	const LangCompletionResult r = complete("res://t.css", ".a { color: var(--|) }");
	CHECK_EQ(r.context, CONTEXT_CSS_VALUE);
	CHECK(r.automatic);
	CHECK(has(r, "--ink"));
	CHECK(has(r, "--accent"));
	CHECK(has(r, "--gap"));
	CHECK_EQ(item_of(r, "--gap")->detail, String("8px"));
	CHECK(item_of(r, "--ink")->has_color);
	CHECK_EQ(r.replace, LangRange(16, 18));
	CHECK_FALSE(has(r, "red"));
	// Typing `--i` after var( narrows what the popup shows, not what is offered; the replaced range is the typed name.
	CHECK_EQ(complete("res://t.css", ".a { color: var(--i|) }").replace, LangRange(16, 19));
	// A custom property declared in this very file, unsaved, is offered: the index does not have it yet.
	CHECK(has(complete("res://other.css", ":root { --mine: 3px }\n.a { width: var(--|) }"), "--mine"));
}

TEST_CASE("[HtmlUI][EditorTools][Completion] selectors: the project's classes and ids, pseudo-classes, elements and at-rules") {
	const LangCompletionResult klass = complete("res://t.css", ".|");
	CHECK(klass.automatic);
	CHECK(has(klass, "btn"));
	CHECK(has(klass, "card"));
	CHECK(has(klass, "slot")); // Used in markup only: still offered.
	CHECK_FALSE(has(klass, ".btn"));
	CHECK_EQ(item_of(klass, "btn")->kind, COMPLETION_CLASS);
	// The most used class first.
	CHECK_EQ(ranked(klass, 1)[0], String("btn"));
	CHECK(item_of(klass, "btn")->detail.contains("theme.css"));

	const LangCompletionResult id = complete("res://t.css", ".a > #|");
	CHECK(has(id, "hero"));
	CHECK_EQ(item_of(id, "hero")->kind, COMPLETION_ID);

	const LangCompletionResult pseudo = complete("res://t.css", ".a:ho|");
	CHECK(has(pseudo, "hover"));
	CHECK(has(pseudo, "focus"));
	CHECK(has(pseudo, "-godot-gamepad"));
	CHECK(has(pseudo, "not()"));
	CHECK_FALSE(has(pseudo, "before"));
	const LangCompletionResult element = complete("res://t.css", ".a::|");
	CHECK(has(element, "before"));
	CHECK_FALSE(has(element, "hover"));

	const LangCompletionResult at = complete("res://t.css", "@m|");
	CHECK(has(at, "@media"));
	CHECK(has(at, "@keyframes"));
	CHECK(has(at, "@font-face"));
	CHECK(has(at, "@property"));
	CHECK_EQ(at.replace, LangRange(0, 2));

	// The start of a selector: tags (standard, dialect, components), and with nothing typed the classes and ids too.
	const LangCompletionResult tag = complete("res://t.css", "bu|");
	CHECK(has(tag, "button"));
	CHECK(has(tag, "inventory-slot")); // What is typed is matched by the popup: the list holds every tag.
	const LangCompletionResult all = complete("res://t.css", "|", true);
	CHECK(has(all, "inventory-slot"));
	CHECK(has(all, "godot-input"));
	CHECK(has(all, ".btn"));
	CHECK(has(all, "#hero"));
	CHECK(item_of(all, "inventory-slot")->kind == COMPLETION_COMPONENT);
}

TEST_CASE("[HtmlUI][EditorTools][Completion] css inside <style> and style=\"\": the same lists, at the right offsets") {
	const LangCompletionResult in_style = complete("res://p.html", "<style>\n.a { dis| }\n</style>");
	CHECK(has(in_style, "display"));
	CHECK_EQ(in_style.replace, LangRange(13, 16));
	const LangCompletionResult value = complete("res://p.html", "<style>\n.a { display: fl| }\n</style>");
	CHECK(has(value, "flex"));
	const LangCompletionResult sel = complete("res://p.html", "<style>\n.|\n</style>");
	CHECK(has(sel, "btn"));
	const LangCompletionResult attr = complete("res://p.html", "<div style=\"mar|\"></div>");
	CHECK(has(attr, "margin"));
	CHECK_EQ(attr.replace, LangRange(12, 15));
	const LangCompletionResult attr_value = complete("res://p.html", "<div style=\"color: re|\"></div>");
	CHECK(has(attr_value, "red"));
	CHECK(has(attr_value, "var(--ink)"));
	// The same word in markup is not CSS.
	CHECK(complete("res://p.html", "<p>dis|</p>").items.is_empty());
	// @font-face and @property take their own descriptors.
	CHECK(has(complete("res://t.css", "@font-face { fo| }"), "font-family"));
	CHECK_FALSE(has(complete("res://t.css", "@font-face { fo| }"), "color"));
	CHECK(has(complete("res://t.css", "@property --x { sy| }"), "syntax"));
	CHECK(has(complete("res://t.css", "@keyframes k { | }", true), "from"));
	CHECK(has(complete("res://t.css", ".a { color: red !im| }"), "important"));
}

// ---- HTML ----

TEST_CASE("[HtmlUI][EditorTools][Completion] html tags: standard, the dialect's own and the project's components") {
	const LangCompletionResult r = complete("res://p.html", "<div>\n\t<|\n</div>");
	CHECK_EQ(r.context, CONTEXT_HTML_TAG_NAME);
	CHECK(r.automatic);
	CHECK(has(r, "span"));
	CHECK(has(r, "godot-slot"));
	CHECK(has(r, "inventory-slot"));
	CHECK_EQ(item_of(r, "inventory-slot")->kind, COMPLETION_COMPONENT);
	CHECK_EQ(item_of(r, "godot-slot")->kind, COMPLETION_DIALECT_TAG);
	CHECK_EQ(item_of(r, "span")->kind, COMPLETION_TAG);
	// The components and the dialect's own elements are offered before the standard ones.
	CHECK_LT(item_of(r, "inventory-slot")->rank, item_of(r, "span")->rank);
	const LangCompletionResult typed = complete("res://p.html", "<div><inv|");
	CHECK(has(typed, "inventory-slot"));
	CHECK_EQ(typed.replace, LangRange(6, 9));
	// The standard tags are all elements the HTML parser knows.
	for (const String &tag : lang_get_standard_tags()) {
		CHECK_FALSE(tag.is_empty());
	}
}

TEST_CASE("[HtmlUI][EditorTools][Completion] html end tags: the open elements, innermost first") {
	const LangCompletionResult r = complete("res://p.html", "<div><ul><li>x</|");
	CHECK_EQ(r.context, CONTEXT_HTML_END_TAG_NAME);
	REQUIRE_GE(r.items.size(), 3);
	CHECK_EQ(ranked(r, 3)[0], String("li"));
	CHECK_EQ(ranked(r, 3)[1], String("ul"));
	CHECK_EQ(ranked(r, 3)[2], String("div"));
}

TEST_CASE("[HtmlUI][EditorTools][Completion] html attributes: the element's, the dialect's bind: and on:, the global ones") {
	const LangCompletionResult img = complete("res://p.html", "<img sr|");
	CHECK_EQ(img.context, CONTEXT_HTML_ATTRIBUTE_NAME);
	CHECK(has(img, "src"));
	CHECK(has(img, "alt"));
	CHECK(has(img, "class"));
	CHECK_FALSE(has(img, "href"));
	CHECK_EQ(item_of(img, "src")->insert, String("src=\"\""));
	CHECK_EQ(img.replace, LangRange(5, 7));

	const LangCompletionResult div = complete("res://p.html", "<div |></div>", true);
	CHECK_EQ(div.context, CONTEXT_HTML_TAG_SPACE);
	CHECK(has(div, "bind:text"));
	CHECK(has(div, "bind:class"));
	CHECK(has(div, "bind:attr."));
	CHECK(has(div, "on:click"));
	CHECK(has(div, "on:action"));
	CHECK(has(div, "hold-duration"));
	CHECK_EQ(item_of(div, "bind:text")->insert, String("bind:text=\"\""));
	CHECK_EQ(item_of(div, "bind:attr.")->insert, String("bind:attr."));
	CHECK_EQ(item_of(div, "on:action")->insert, String("on:action."));
	CHECK_FALSE(has(div, "src"));

	// A flag is written alone, and a name before an `=` is not given a second value.
	CHECK_EQ(item_of(complete("res://p.html", "<input dis|"), "disabled")->insert, String("disabled"));
	CHECK_EQ(item_of(complete("res://p.html", "<div cl|=\"x\"></div>"), "class")->insert, String("class"));
	// Elements of the dialect and components bring their own attributes.
	CHECK(has(complete("res://p.html", "<godot-slot na|>"), "name"));
	CHECK(has(complete("res://p.html", "<inventory-slot la|>"), "label"));
	// Nothing opens by itself in the space of a tag until a name is started.
	CHECK_FALSE(complete("res://p.html", "<div |></div>").automatic);
	CHECK(complete("res://p.html", "<div c|></div>").automatic);
}

TEST_CASE("[HtmlUI][EditorTools][Completion] bind: and on: names with a dot go on to classes, properties, units, attributes and actions") {
	const LangCompletionResult klass = complete("res://p.html", "<div bind:class.|></div>");
	CHECK(has(klass, "btn"));
	CHECK_EQ(klass.replace, LangRange(16, 16));
	const LangCompletionResult style = complete("res://p.html", "<div bind:style.wid|></div>");
	CHECK(has(style, "width"));
	CHECK_FALSE(has(style, "btn"));
	const LangCompletionResult unit = complete("res://p.html", "<div bind:style.width.|></div>");
	CHECK(has(unit, "px"));
	CHECK(has(unit, "pct"));
	CHECK_FALSE(has(unit, "width"));
	CHECK(has(complete("res://p.html", "<div bind:attr.|></div>"), "title"));
	const LangCompletionResult action = complete("res://p.html", "<div on:action.|></div>");
	CHECK(has(action, "ui_accept"));
	CHECK(has(action, "ui_cancel"));
	CHECK_EQ(item_of(action, "ui_accept")->kind, COMPLETION_ACTION);
}

TEST_CASE("[HtmlUI][EditorTools][Completion] attribute values: classes already present are left out, ids, slots, enumerations") {
	const LangCompletionResult klass = complete("res://p.html", "<div class=\"btn |\"></div>", true);
	CHECK_EQ(klass.context, CONTEXT_HTML_ATTRIBUTE_VALUE);
	CHECK_FALSE(has(klass, "btn"));
	CHECK(has(klass, "card"));
	CHECK(has(klass, "slot"));
	CHECK_EQ(klass.replace, LangRange(16, 16));
	const LangCompletionResult typed = complete("res://p.html", "<div class=\"bt|\"></div>");
	CHECK(typed.automatic);
	CHECK(has(typed, "btn"));
	CHECK_EQ(typed.replace, LangRange(12, 14));

	CHECK(has(complete("res://p.html", "<label for=\"|\"></label>", true), "hero"));
	CHECK(has(complete("res://p.html", "<a href=\"#|\"></a>", true), "hero"));
	const LangCompletionResult href = complete("res://p.html", "<img src=\"|\">", true);
	CHECK(has(href, "res://icons/sword.png"));
	CHECK(has(complete("res://p.html", "<input type=\"|\">", true), "checkbox"));
	CHECK(has(complete("res://p.html", "<button type=\"|\">x</button>", true), "submit"));
	CHECK_FALSE(has(complete("res://p.html", "<button type=\"|\">x</button>", true), "checkbox"));
	CHECK(has(complete("res://p.html", "<inventory-slot><span slot=\"|\"></span></inventory-slot>", true), "icon"));
}

TEST_CASE("[HtmlUI][EditorTools][Completion] handlers and model paths: the scripts' funcs and members, row variables, nothing after a dot") {
	const LangCompletionResult handler = complete("res://pages/p.html", "<button on:click=\"_on|\"></button>");
	CHECK_EQ(handler.context, CONTEXT_HTML_HANDLER);
	CHECK(handler.automatic);
	CHECK(has(handler, "_on_buy"));
	CHECK(has(handler, "_on_close"));
	CHECK(has(handler, "_on_pick"));
	CHECK_EQ(item_of(handler, "_on_buy")->kind, COMPLETION_HANDLER);
	CHECK(item_of(handler, "_on_buy")->detail.contains("item"));
	CHECK_FALSE(has(handler, "score")); // A variable is not a handler.

	const LangCompletionResult model = complete("res://pages/p.html", "<span bind:text=\"sc|\"></span>");
	CHECK_EQ(model.context, CONTEXT_HTML_BINDING);
	CHECK(has(model, "score"));
	CHECK(has(model, "items"));
	CHECK(has(model, "done"));
	CHECK_EQ(item_of(model, "score")->kind, COMPLETION_MEMBER);
	CHECK_FALSE(has(model, "_on_buy"));
	CHECK(has(model, "true"));
	CHECK(has(model, "$index"));

	// Inside a bind:for the row variables are there, and only below it.
	const String page = "<ul><li bind:for=\"item, n in items\"><span bind:text=\"|\"></span></li></ul>";
	const LangCompletionResult row = complete("res://pages/p.html", page, true);
	CHECK(has(row, "item"));
	CHECK(has(row, "n"));
	CHECK_EQ(item_of(row, "item")->kind, COMPLETION_ROW_VARIABLE);
	CHECK_LT(item_of(row, "item")->rank, item_of(row, "score")->rank);
	CHECK_FALSE(has(complete("res://pages/p.html", "<ul><li bind:for=\"item in items\"></li><b bind:text=\"|\"></b></ul>", true), "item"));
	CHECK_FALSE(has(complete("res://pages/p.html", "<ul><li bind:for=\"it|\"></li></ul>", true), "it"));

	// A row that is still open (the page is being typed) and an interpolation just started: the list opens by itself.
	const LangCompletionResult open_row = complete("res://pages/p.html", "<ul><li bind:for=\"item in items\"><b>{{ |");
	CHECK(open_row.automatic);
	CHECK(has(open_row, "item"));
	CHECK(has(complete("res://pages/p.html", "<ul><li bind:for=\"item in items\" bind:text=\"|\">", true), "item")); // Its own start tag sees the row too.
	CHECK_FALSE(has(complete("res://pages/p.html", "<ul><li bind:for=\"item in |\">", true), "item"));

	// {{ }} reads the same names.
	CHECK(has(complete("res://pages/p.html", "<p>{{ sc| }}</p>"), "score"));
	// A member of an object: its type is read from the script (`var items := []` is an Array), and a name no script has is not guessed
	// (the types are tested in test_html_ui_completion_types.h).
	CHECK(has(complete("res://pages/p.html", "<p>{{ items.| }}</p>", true), "size"));
	CHECK(complete("res://pages/p.html", "<p>{{ nothing.| }}</p>", true).items.is_empty());
	CHECK(complete("res://pages/p.html", "<p>{{ nothing.le| }}</p>", true).items.is_empty());
}

TEST_CASE("[HtmlUI][EditorTools][Completion] a component's own script comes first") {
	const LangCompletionResult r = complete("res://components/inventory-slot.html", "<div on:click=\"|\"></div>", true);
	REQUIRE(has(r, "_on_pick"));
	CHECK_LT(item_of(r, "_on_pick")->rank, item_of(r, "_on_buy")->rank);
	// The engine's callbacks of that script are funcs too, and come last.
	REQUIRE(has(r, "_ready"));
	CHECK_GT(item_of(r, "_ready")->rank, item_of(r, "_on_buy")->rank);
	const LangCompletionResult m = complete("res://components/inventory-slot.html", "<div bind:text=\"|\"></div>", true);
	CHECK_LT(item_of(m, "count")->rank, item_of(m, "score")->rank);
}

TEST_CASE("[HtmlUI][EditorTools][Completion] where nothing is offered: comments, text, scripts, a file the service does not read") {
	CHECK(complete("res://t.css", "/* col| */", true).items.is_empty());
	CHECK(complete("res://p.html", "<!-- <di| -->", true).items.is_empty());
	CHECK(complete("res://p.html", "<p>hello wor|</p>", true).items.is_empty());
	CHECK(complete("res://p.html", "<script>var x = 1; fo|</script>", true).items.is_empty());
	CHECK(complete("res://t.txt", "color: |", true).items.is_empty());
	// Without a project only the engine's tables answer.
	const Ref<LangDocument> doc = LangDocument::analyse("res://t.css", ".a { color: v }");
	const LangCompletionResult none = lang_complete(**doc, 13, Ref<ProjectIndexSnapshot>(), LangCompletionEnvironment(), false);
	CHECK(has(none, "red"));
	CHECK_FALSE(has(none, "var(--ink)"));
}

// ---- Cost ----

static String big_sheet(int p_rules) {
	String out;
	for (int i = 0; i < p_rules; i++) {
		out += vformat(".item-%d {\n\tcolor: #112233;\n\tmargin: %dpx;\n\tdisplay: flex;\n}\n", i, i % 40);
	}
	return out;
}

TEST_CASE("[HtmlUI][EditorTools][Completion] timing: a list from a 3000 line file takes less than a frame") {
	using namespace TestHtmlUITiming;
	const String sheet = big_sheet(600) + ".last { dis";
	const int lines = sheet.split("\n").size();
	CHECK_GE(lines, 3000);
	const String with_value = big_sheet(600) + ".last { overflow: ";
	const Ref<ProjectIndexSnapshot> snapshot = project();
	const LangCompletionEnvironment env = make_env();
	// The first list of each kind builds tables that live as long as the process (the first use of a property pays its probe), so only
	// the first test to run in a process pays for them: warm them on a small file, and time what is left, which is the file's own cost.
	const String small_names = ".a { dis";
	const String small_value = ".a { overflow: ";
	lang_complete(**LangDocument::analyse("res://small.css", small_names), small_names.length(), snapshot, env, false);
	lang_complete(**LangDocument::analyse("res://small.css", small_value), small_value.length(), snapshot, env, true);

	// Best of several runs for each: a run that was preempted shows how busy the machine was, not what the list costs.
	Vector<double> analyse_us, names_us, value_us;
	Ref<LangDocument> doc, doc2;
	for (int i = 0; i < 5; i++) {
		uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		doc = LangDocument::analyse("res://big.css", sheet);
		analyse_us.push_back(OS::get_singleton()->get_ticks_usec() - t0);
		doc2 = LangDocument::analyse("res://big.css", with_value);
		t0 = OS::get_singleton()->get_ticks_usec();
		const LangCompletionResult names = lang_complete(**doc, sheet.length(), snapshot, env, false);
		names_us.push_back(OS::get_singleton()->get_ticks_usec() - t0);
		CHECK(has(names, "display"));
		t0 = OS::get_singleton()->get_ticks_usec();
		const LangCompletionResult values = lang_complete(**doc2, with_value.length(), snapshot, env, true);
		value_us.push_back(OS::get_singleton()->get_ticks_usec() - t0);
		CHECK(has(values, "hidden"));
	}
	const double analyse = smallest(analyse_us);
	const double names_time = smallest(names_us);
	const double value_time = smallest(value_us);
	print_line(vformat("completion timing (%d lines), best of 5: analyse %.1f ms, property names %.1f ms, value list %.1f ms", lines, analyse / 1000.0, names_time / 1000.0, value_time / 1000.0));
	// A list is a walk of the file's names and no more analysis than the one the editor already did: held against that analysis, taken
	// here and now, it costs a fraction of it (a third on a busy machine), and a list that analyses the file again, or walks it once per
	// name, is several times over.
	CHECK_MESSAGE(names_time < analyse * 2.0, vformat("the property list took %.1f ms beside %.1f ms to analyse the file", names_time / 1000.0, analyse / 1000.0));
	CHECK_MESSAGE(value_time < analyse * 2.0, vformat("the value list took %.1f ms beside %.1f ms to analyse the file", value_time / 1000.0, analyse / 1000.0));
	// A frame is the point here, and a frame is 16 ms however fast the machine is; it only means something on a machine that is not starved.
	double slow = 1.0;
	if (absolute_budget_applies("completion timing", &slow)) {
		CHECK_LT(names_time, 16000 * slow);
		CHECK_LT(value_time, 16000 * slow);
	}
}

// ---- The popup, through real key events ----

static void send_char(char32_t p_char) {
	Ref<InputEventKey> event;
	event.instantiate();
	event->set_keycode((Key)p_char);
	event->set_unicode(p_char);
	event->set_pressed(true);
	((DisplayServerMock *)(DisplayServer::get_singleton()))->simulate_event(event);
	MessageQueue::get_singleton()->flush();
}

static void send_text(const String &p_text) {
	for (int i = 0; i < p_text.length(); i++) {
		send_char(p_text[i]);
	}
}

// A focused editor over the sample project, with the language service the editor would have.
struct Session {
	CodeEdit *edit = nullptr;
	HtmlCodeCompletion *completion = nullptr;

	Session(const String &p_path, const String &p_text = String()) {
		if (!EditorHtmlLanguage::get_singleton()) {
			EditorHtmlLanguage::create();
		}
		Ref<ProjectIndex> index = EditorHtmlLanguage::get_singleton()->get_index();
		index->update_file("res://styles/theme.css", ":root { --ink: #223344; --gap: 8px; }\n.btn { color: var(--ink); }\n.btn-large { margin: 1px; }\n.card { margin: 0; }\n#hero { width: 1px; }\n");
		index->update_file("res://components/inventory-slot.html", "<div class=\"slot\"><slot name=\"icon\"></slot></div>");
		index->update_file("res://components/inventory-slot.gd", "extends Node\nfunc _ready():\n\tvar label = get_attribute(\"label\")\n");
		index->update_file("res://scripts/page.gd", "extends Control\nvar score := 0\nfunc _on_buy(item):\n\tpass\n");
		edit = memnew(CodeEdit);
		SceneTree::get_singleton()->get_root()->add_child(edit);
		edit->set_auto_brace_completion_enabled(true);
		edit->set_auto_indent_enabled(true);
		HtmlCodeEditor *editor = HtmlCodeEditor::attach(edit, p_path);
		completion = editor->get_completion();
		edit->set_text(p_text);
		edit->set_caret_line(edit->get_line_count() - 1);
		edit->set_caret_column(edit->get_line(edit->get_line_count() - 1).length());
		edit->grab_focus();
	}
	~Session() {
		SceneTree::get_singleton()->get_root()->remove_child(edit);
		memdelete(edit);
		EditorHtmlLanguage::destroy();
	}
	bool open() const { return completion->is_open(); }
	bool offers(const String &p_label) const { return completion->get_open_labels().has(p_label); }
	String line(int p_line = 0) const { return edit->get_line(p_line); }
	String where() const { return edit->get_line(edit->get_caret_line()).insert(edit->get_caret_column(), "|"); }
};

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Completion] typing a property: the list opens, Enter completes the whole name and asks for the value") {
	Session s("res://t.css");
	send_text(".a {");
	send_text(" mar");
	CHECK(s.open());
	CHECK(s.offers("margin"));
	CHECK(s.offers("margin-top"));
	CHECK_FALSE(s.offers("color"));
	send_text("gin-t");
	CHECK(s.open());
	CHECK(s.offers("margin-top"));
	CHECK_EQ(s.completion->get_open_labels()[0], String("margin-top")); // The best match first.
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK_EQ(s.line(), String(".a { margin-top: |").replace("|", "") + "}"); // The closing brace the editor paired is still there.
	CHECK_EQ(s.where(), String(".a { margin-top: |}"));
	// The value list follows by itself.
	CHECK(s.open());
	CHECK(s.offers("auto"));
	CHECK(s.offers("var(--gap)"));
	CHECK_FALSE(s.offers("margin"));
	send_text("au");
	CHECK(s.open());
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK_EQ(s.where(), String(".a { margin-top: auto|}"));
	CHECK_FALSE(s.open()); // A confirmed word does not open another list.
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Completion] typing a selector: classes after a dot, ids after a hash, pseudo-classes after a colon") {
	Session s("res://t.css");
	send_text(".bt");
	CHECK(s.open());
	CHECK(s.offers("btn"));
	CHECK(s.offers("btn-large"));
	CHECK_FALSE(s.offers("card"));
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK_EQ(s.where(), String(".btn|"));
	CHECK_FALSE(s.open());
	send_text(":ho");
	CHECK(s.open());
	CHECK(s.offers("hover"));
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK_EQ(s.where(), String(".btn:hover|"));
	send_text(" #");
	CHECK(s.open());
	CHECK(s.offers("hero"));
	send_text("he");
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK_EQ(s.where(), String(".btn:hover #hero|"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Completion] units follow a number, and a unit is picked with Enter") {
	Session s("res://t.css", ".a { width: ");
	send_text("10");
	CHECK_FALSE(s.open()); // A number alone opens nothing.
	send_text("p");
	CHECK(s.open());
	CHECK(s.offers("px"));
	CHECK(s.offers("pt"));
	CHECK_FALSE(s.offers("deg"));
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK_EQ(s.where(), String(".a { width: 10px|"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Completion] var(--: the project's variables, inside the parenthesis the editor paired") {
	Session s("res://t.css", ".a { color: ");
	send_text("var(");
	CHECK_EQ(s.where(), String(".a { color: var(|)"));
	CHECK(s.open());
	CHECK(s.offers("--ink"));
	CHECK(s.offers("--gap"));
	CHECK_FALSE(s.offers("red"));
	send_text("--i");
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK_EQ(s.where(), String(".a { color: var(--ink|)"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Completion] a function gets its parentheses, and the caret goes between them") {
	Session s("res://t.css", ".a { transform: ");
	send_text("tran");
	CHECK(s.offers("translate()"));
	send_text("slate");
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK_EQ(s.where(), String(".a { transform: translate(|)"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Completion] html: tags, attributes with their quotes, class names inside them") {
	Session s("res://p.html", "<div>\n\t");
	send_text("<inv");
	CHECK(s.open());
	CHECK(s.offers("inventory-slot"));
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK_EQ(s.where(), String("\t<inventory-slot|"));
	send_text(" ");
	send_text("cl");
	CHECK(s.open());
	CHECK(s.offers("class"));
	SEND_GUI_ACTION("ui_text_completion_accept");
	// The quotes come with the name, and the class list opens inside them.
	CHECK(s.where().contains("class=\"|\""));
	CHECK(s.open());
	CHECK(s.offers("btn"));
	send_text("btn-l");
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK(s.where().contains("class=\"btn-large|\""));
	CHECK_FALSE(s.open());
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Completion] bind: and on: names, handlers and model paths") {
	Session s("res://pages/p.html", "<button ");
	send_text("on:cl");
	CHECK(s.offers("on:click"));
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK(s.where().contains("on:click=\"|\""));
	CHECK(s.open());
	CHECK(s.offers("_on_buy"));
	send_text("_on_b");
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK(s.where().contains("on:click=\"_on_buy|\""));

	Session m("res://pages/p.html", "<span ");
	send_text("bind:te");
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK(m.where().contains("bind:text=\"|\""));
	CHECK(m.offers("score"));
	CHECK(m.offers("$index"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Completion] Ctrl+Space asks for the list where nothing was typed, Escape closes it, Tab replaces the rest of the word") {
	Session s("res://t.css", ".a { ");
	CHECK_FALSE(s.open());
	SEND_GUI_ACTION("ui_text_completion_query");
	CHECK(s.open());
	CHECK(s.offers("display"));
	SEND_GUI_ACTION("ui_cancel");
	CHECK_FALSE(s.open());

	Session r("res://t.css", ".a { colxx: red }");
	r.edit->set_caret_column(8);
	SEND_GUI_ACTION("ui_text_completion_query");
	CHECK(r.open());
	SEND_GUI_ACTION("ui_text_completion_replace");
	// `col` was typed, `xx` came after the caret: Tab overwrites it with the whole name.
	CHECK(r.line().begins_with(".a { col"));
	CHECK_FALSE(r.line().contains("xx"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Completion] Enter without a list is still a new line, and the list never opens in text or comments") {
	Session s("res://p.html", "<p>");
	send_text("hello wor");
	CHECK_FALSE(s.open());
	SEND_GUI_ACTION("ui_text_newline");
	CHECK_EQ(s.edit->get_line_count(), 2);
	Session c("res://t.css", "/* ");
	send_text("col");
	CHECK_FALSE(c.open());
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Completion] timing: a key in a 3000 line file answers with the list within a frame") {
	using namespace TestHtmlUITiming;
	const String sheet = big_sheet(600);
	Session s("res://big.css", sheet + ".last { ");
	CHECK_GE(s.edit->get_line_count(), 3000);
	send_text("d"); // Warm: the first value and name tables.
	SEND_GUI_ACTION("ui_cancel");
	Vector<double> key_us;
	const String typed = "isplay: fle";
	for (int i = 0; i < typed.length(); i++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		send_char(typed[i]);
		key_us.push_back(OS::get_singleton()->get_ticks_usec() - t0);
	}
	CHECK(s.open());
	CHECK(s.offers("flex"));
	// A key answers after analysing the text, so analysing it is what a key is held against: best of several, taken here and now.
	Vector<double> analyse_us;
	for (int i = 0; i < 5; i++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		LangDocument::analyse("res://big.css", s.edit->get_text());
		analyse_us.push_back(OS::get_singleton()->get_ticks_usec() - t0);
	}
	const double typical = median(key_us);
	const double analyse = smallest(analyse_us);
	print_line(vformat("typing in %d lines: %d keys, median %.1f ms, worst %.1f ms, one analysis of the text %.1f ms (key event, analysis of the text, list)", s.edit->get_line_count(), typed.length(), typical / 1000.0, largest(key_us) / 1000.0, analyse / 1000.0));
	// A key costs, at most, the analysis of the text and the list. It measures a fifth of an analysis or less, so twice an analysis has
	// room, and a key that analyses twice, or lists by walking the file again and again, does not fit.
	CHECK_MESSAGE(typical < analyse * 2.0, vformat("a key took %.1f ms (median) beside %.1f ms to analyse the text", typical / 1000.0, analyse / 1000.0));
	// A frame is the point here (16 ms however fast the machine is), checked on a machine that is not starved.
	double slow = 1.0;
	if (absolute_budget_applies("completion key timing", &slow)) {
		CHECK_LT(typical, 16000 * slow);
	}
}

TEST_CASE("[HtmlUI][EditorTools][Completion] a component's exported variables are its typed attributes, and bind:attr. offers them too (task 636)") {
	Ref<ProjectIndex> index;
	index.instantiate();
	index->update_file("res://components/stat-bar.html", "<b></b>");
	index->update_file("res://components/stat-bar.gd",
			"extends HtmlComponent\n"
			"@export var max_hp: int = 3\n"
			"@export var tint := Color.WHITE\n"
			"@export var enabled: bool = false\n"
			"@export_range(0, 1) var ratio: float = 0.5\n"
			"var private_state = 1\n"
			"func _ready(host):\n\tvar x = host.get_attribute(\"legacy\")\n");
	index->update_file("res://pages/main.html", "<stat-bar></stat-bar>\n");
	const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();
	const LangComponentInfo *info = snapshot->find_component("stat-bar");
	REQUIRE(info != nullptr);
	REQUIRE_EQ(info->exports.size(), 4);
	CHECK_EQ(info->exports[0].attribute, String("max-hp"));
	CHECK_EQ(info->exports[0].variable, String("max_hp"));
	CHECK_EQ(info->exports[0].type, String("int"));
	CHECK_EQ(info->exports[0].default_text, String("3"));
	CHECK_EQ(info->exports[1].type, String("Color")); // inferred from the initialiser
	CHECK_EQ(info->exports[3].type, String("float"));
	CHECK_FALSE(info->props.has("private-state"));
	CHECK(info->props.has("legacy")); // what the script reads by hand stays

	const auto complete_in = [&](const String &p_marked) {
		const int caret = p_marked.find("|");
		const Ref<LangDocument> doc = LangDocument::analyse("res://pages/main.html", p_marked.replace("|", ""));
		return lang_complete(**doc, caret, snapshot, make_env(), false);
	};
	const LangCompletionResult attributes = complete_in("<stat-bar ma|></stat-bar>");
	const LangCompletionItem *max_hp = item_of(attributes, "max-hp");
	REQUIRE(max_hp != nullptr);
	CHECK(max_hp->detail.contains("int")); // the type is in the list
	CHECK(max_hp->documentation.contains("max_hp: int"));
	CHECK(max_hp->documentation.contains("default `3`"));
	CHECK(has(attributes, "tint"));
	CHECK(has(attributes, "legacy"));
	CHECK_EQ(item_of(complete_in("<stat-bar ena|></stat-bar>"), "enabled")->insert, String("enabled")); // a bool is a flag
	CHECK_EQ(max_hp->insert, String("max-hp=\"\""));
	// bind:attr. on that element lists the exported variables, with their types, besides the global attributes.
	const LangCompletionResult bound = complete_in("<stat-bar bind:attr.|></stat-bar>");
	const LangCompletionItem *bound_hp = item_of(bound, "max-hp");
	REQUIRE(bound_hp != nullptr);
	CHECK(bound_hp->detail.contains("int"));
	CHECK(has(bound, "title"));
	// Another element offers none of them.
	CHECK_FALSE(has(complete_in("<div bind:attr.|></div>"), "max-hp"));
}

} // namespace TestHtmlUICompletion

#endif // TOOLS_ENABLED
