/**************************************************************************/
/*  test_html_ui_navigation_names.h                                       */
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

#include "tests/test_macros.h"

#include "modules/html_ui/language/lang_document.h"
#include "modules/html_ui/language/lang_navigation.h"
#include "modules/html_ui/language/lang_script_refs.h"
#include "modules/html_ui/language/project_index.h"

// Rename of a script's handlers and variables, of components (with the file), of tag pairs and of font families with spaces
// (task 315), on the pure part.

namespace TestHtmlUINavigationNames {

using namespace HtmlUI;

static const char *SCREEN = R"TXT(<div class="panel">
  <button on:click="_on_pick(item)">Pick</button>
  <p>{{ score }} points</p>
  <my-card title="a"></my-card>
  <my-card title="b"/>
  <section><span>x</span></section>
</div>
)TXT";

static const char *SCREEN_GD = R"TXT(extends Control
var score = 0
func _on_pick(event):
	score += 1
	print("score is a word") # score in a comment
	other.score = 3
	self.score = 4
	var path = $score/score
	_on_pick(null)
	update_label()
func update_label():
	var s = """
	score in a triple quoted string
	"""
	s += 'score'
)TXT";

static const char *CARD = R"TXT(<div class="card"><slot></slot></div>
)TXT";

static const char *STYLE = R"TXT(@font-face { font-family: "Open Sans"; src: url(fonts/os.ttf); }
@font-face { font-family: Fancy; src: url(fonts/f.ttf); }
.panel { font-family: Open Sans, serif; }
my-card { font-family: Fancy; }
)TXT";

static const char *SCENE = R"TXT([gd_scene load_steps=3 format=3]

[ext_resource type="HtmlDocument" path="res://components/my-card.html" id="1_a"]
[ext_resource type="HtmlDocument" path="res://screen.html" id="2_b"]

[node name="Root" type="Control"]
)TXT";

static const char *LOADER_GD = R"TXT(extends Node
func _ready():
	var v = $View
	v.register_component("my-card", "res://components/my-card.html")
)TXT";

struct Project {
	Ref<ProjectIndex> index;
	HashMap<String, String> texts;

	Project() {
		index.instantiate();
		ProjectIndexConfig config;
		config.components_folder = "res://components/";
		index->set_config(config);
		texts["res://screen.html"] = SCREEN;
		texts["res://screen.gd"] = SCREEN_GD;
		texts["res://components/my-card.html"] = CARD;
		texts["res://style.css"] = STYLE;
		texts["res://main.tscn"] = SCENE;
		texts["res://loader.gd"] = LOADER_GD;
		texts["res://fonts/os.ttf"] = "";
		texts["res://fonts/f.ttf"] = "";
		Vector<Ref<LangDocument>> docs;
		for (const KeyValue<String, String> &kv : texts) {
			docs.push_back(LangDocument::analyse(kv.key, kv.value));
		}
		index->update_documents(docs);
	}
	Ref<ProjectIndexSnapshot> snapshot() const { return index->get_snapshot(); }
};

static String renamed(const Project &p_project, const LangRenamePlan &p_plan, const String &p_file) {
	Vector<LangEdit> edits;
	for (const LangRenameSite &s : p_plan.sites) {
		if (s.edit.file == p_file) {
			edits.push_back(s.edit);
		}
	}
	return lang_apply_edits(p_project.texts[p_file], edits);
}

TEST_CASE("[HtmlUI][Navigation][Names] the uses of a name in a script: not comments, strings, node paths or other objects' members") {
	const Vector<LangRange> uses = lang_find_script_name_uses(SCREEN_GD, "score");
	// `var score`, `score += 1`, `self.score`; not the string, the comment, `other.score`, `$score/score`, the triple quoted text.
	CHECK(uses.size() == 3);
	const String text = SCREEN_GD;
	for (const LangRange &r : uses) {
		CHECK(text.substr(r.begin, r.length()) == "score");
	}
	CHECK(text.substr(uses[0].begin - 4, 4) == "var ");
	CHECK(text.substr(uses[2].begin - 5, 5) == "self.");
	CHECK(lang_find_script_name_uses(SCREEN_GD, "scor").is_empty()); // whole words only
	CHECK(lang_find_script_name_uses("", "x").is_empty());
}

TEST_CASE("[HtmlUI][Navigation][Names] rename a handler: the func, the page's on: and the script's own calls") {
	Project p;
	const Ref<ProjectIndexSnapshot> s = p.snapshot();
	const LangRenamePlan plan = lang_plan_rename(**s, SYMBOL_HANDLER, "_on_pick", "_on_choose");
	REQUIRE(plan.ok);
	const String page = renamed(p, plan, "res://screen.html");
	CHECK(page.contains("on:click=\"_on_choose(item)\""));
	const String script = renamed(p, plan, "res://screen.gd");
	CHECK(script.contains("func _on_choose(event):"));
	CHECK(script.contains("\t_on_choose(null)"));
	CHECK(!script.contains("_on_pick"));
	bool found_script_use = false;
	bool found_declaration = false;
	for (const LangRenameSite &site : plan.sites) {
		if (site.edit.file == "res://screen.gd") {
			found_script_use = found_script_use || site.in_script;
			found_declaration = found_declaration || site.is_declaration;
		}
	}
	CHECK(found_script_use); // The call is found by the line scan: the preview marks it.
	CHECK(found_declaration);
	// A name that is another func of the project is refused; so is an invalid one.
	CHECK(!lang_plan_rename(**s, SYMBOL_HANDLER, "_on_pick", "update_label").ok);
	CHECK(!lang_plan_rename(**s, SYMBOL_HANDLER, "_on_pick", "2fast").ok);
	CHECK(lang_plan_rename(**s, SYMBOL_HANDLER, "_on_pick", "bad name").error.contains("cannot contain"));
}

TEST_CASE("[HtmlUI][Navigation][Names] rename a script variable: the declaration, {{ }} in pages and the script's own reads") {
	Project p;
	const Ref<ProjectIndexSnapshot> s = p.snapshot();
	// Started from the page's model name or the script's variable, it is the same rename.
	for (LangSymbolKind kind : { SYMBOL_MODEL, SYMBOL_MEMBER }) {
		const LangRenamePlan plan = lang_plan_rename(**s, kind, "score", "points");
		REQUIRE(plan.ok);
		CHECK(renamed(p, plan, "res://screen.html").contains("{{ points }} points"));
		const String script = renamed(p, plan, "res://screen.gd");
		CHECK(script.contains("var points = 0"));
		CHECK(script.contains("\tpoints += 1"));
		CHECK(script.contains("self.points = 4"));
		CHECK(script.contains("other.score = 3")); // another object's member
		CHECK(script.contains("print(\"score is a word\") # score in a comment"));
		CHECK(script.contains("$score/score"));
	}
	CHECK(lang_plan_rename(**s, SYMBOL_MEMBER, "score", "update_label").ok); // a var and a func of one name are not the same name
}

TEST_CASE("[HtmlUI][Navigation][Names] rename a component: the tags, the registration, the file and what names the file") {
	Project p;
	const Ref<ProjectIndexSnapshot> s = p.snapshot();
	const LangRenamePlan plan = lang_plan_rename(**s, SYMBOL_COMPONENT, "my-card", "info-card");
	REQUIRE(plan.ok);
	REQUIRE(plan.file_renames.size() == 1);
	CHECK(plan.file_renames[0].from == "res://components/my-card.html");
	CHECK(plan.file_renames[0].to == "res://components/info-card.html");
	const String page = renamed(p, plan, "res://screen.html");
	CHECK(page.contains("<info-card title=\"a\"></info-card>"));
	CHECK(page.contains("<info-card title=\"b\"/>"));
	CHECK(renamed(p, plan, "res://style.css").contains("info-card { font-family: Fancy; }"));
	CHECK(renamed(p, plan, "res://loader.gd").contains("register_component(\"info-card\", \"res://components/info-card.html\")"));
	CHECK(renamed(p, plan, "res://main.tscn").contains("path=\"res://components/info-card.html\""));
	// A tag needs a hyphen and lower case; a tag that exists, or a file that exists, is refused.
	CHECK(!lang_plan_rename(**s, SYMBOL_COMPONENT, "my-card", "card").ok);
	CHECK(!lang_plan_rename(**s, SYMBOL_COMPONENT, "my-card", "Info-Card").ok);
	CHECK(!lang_plan_rename(**s, SYMBOL_COMPONENT, "my-card", "my-card").ok);
}

TEST_CASE("[HtmlUI][Navigation][Names] a tag and its end tag are renamed as a pair") {
	const Ref<LangDocument> doc = LangDocument::analyse("res://screen.html", SCREEN);
	const String text = SCREEN;
	const int in_start = text.find("<section>") + 3;
	const LangTagPair pair = lang_find_tag_pair(**doc, in_start);
	REQUIRE(pair.valid);
	CHECK(pair.name == "section");
	CHECK(text.substr(pair.end.begin, pair.end.length()) == "section");
	// The end tag finds the same pair.
	CHECK(lang_find_tag_pair(**doc, text.find("</section>") + 4).start == pair.start);
	const LangRenamePlan plan = lang_plan_tag_pair_rename(**doc, pair, "article");
	REQUIRE(plan.ok);
	Vector<LangEdit> edits;
	for (const LangRenameSite &site : plan.sites) {
		edits.push_back(site.edit);
	}
	CHECK(lang_apply_edits(text, edits).contains("<article><span>x</span></article>"));
	CHECK(!lang_plan_tag_pair_rename(**doc, pair, "bad name").ok);
	CHECK(!lang_plan_tag_pair_rename(**doc, pair, "section").ok);
	// A tag with no end tag, or the caret in text, has no pair.
	CHECK(!lang_find_tag_pair(**doc, text.find("Pick")).valid);
	CHECK(!lang_find_tag_pair(**doc, text.find("<my-card title=\"b\"/>") + 3).valid);
}

TEST_CASE("[HtmlUI][Navigation][Names] a font family of several words is a rename target, quoted where it was written bare") {
	Project p;
	const Ref<ProjectIndexSnapshot> s = p.snapshot();
	const LangRenamePlan words = lang_plan_rename(**s, SYMBOL_FONT_FAMILY, "Open Sans", "Noto Sans");
	REQUIRE(words.ok);
	const String css = renamed(p, words, "res://style.css");
	CHECK(css.contains("font-family: \"Noto Sans\"; src: url(fonts/os.ttf)")); // was quoted: stays so
	CHECK(css.contains(".panel { font-family: 'Noto Sans', serif; }")); // was bare: quoted now
	// One word to several, several to one.
	const LangRenamePlan to_words = lang_plan_rename(**s, SYMBOL_FONT_FAMILY, "Fancy", "My Font");
	REQUIRE(to_words.ok);
	CHECK(renamed(p, to_words, "res://style.css").contains("font-family: 'My Font'; src: url(fonts/f.ttf)"));
	const LangRenamePlan to_word = lang_plan_rename(**s, SYMBOL_FONT_FAMILY, "Open Sans", "Plain");
	REQUIRE(to_word.ok);
	CHECK(renamed(p, to_word, "res://style.css").contains(".panel { font-family: Plain, serif; }"));
	// Spaces are for fonts only, single ones, and not at the ends.
	CHECK(!lang_plan_rename(**s, SYMBOL_CLASS, "panel", "two words").ok);
	CHECK(!lang_plan_rename(**s, SYMBOL_FONT_FAMILY, "Fancy", " Padded").ok);
	CHECK(!lang_plan_rename(**s, SYMBOL_FONT_FAMILY, "Fancy", "Two  Spaces").ok);
	CHECK(!lang_plan_rename(**s, SYMBOL_FONT_FAMILY, "Fancy", "Say \"hi\"").ok);
}

} // namespace TestHtmlUINavigationNames

#endif // TOOLS_ENABLED
