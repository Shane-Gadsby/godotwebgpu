/**************************************************************************/
/*  test_html_ui_web_types.h                                              */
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

#include "modules/html_ui/language/lang_catalog.h"
#include "modules/html_ui/language/lang_dialect.h"
#include "modules/html_ui/language/lang_document.h"
#include "modules/html_ui/language/lang_ide_files.h"
#include "modules/html_ui/language/lang_web_types.h"
#include "modules/html_ui/language/project_index.h"
#include "modules/html_ui/style/style_engine.h"

// The files other editors read about the dialect: Web-Types for Rider and WebStorm, custom data for VS Code, and the package.json that
// links the first. They are made from the engine's own tables and the project index (nothing listed by hand), so these tests check
// what the tables hold, and that a component, a property or a pseudo-class that is added shows up without anyone editing the generator.
// The format itself (JetBrains' schema, VS Code's) is validated against the vendored schemas by tests/web_types/run.sh.

namespace TestHtmlUIWebTypes {

using namespace HtmlUI;

static Dictionary dict(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value) : Dictionary();
}

static Array array(const Variant &p_value) {
	return p_value.get_type() == Variant::ARRAY ? Array(p_value) : Array();
}

static Variant parse(const String &p_text) {
	return JSON::parse_string(p_text);
}

// The contribution with this name in a list, an empty Dictionary for none.
static Dictionary find_named(const Array &p_list, const String &p_name) {
	for (const Variant &v : p_list) {
		const Dictionary d = dict(v);
		if (d.has("name") && String(d["name"]) == p_name) {
			return d;
		}
	}
	return Dictionary();
}

static Vector<String> names_of(const Array &p_list) {
	Vector<String> names;
	for (const Variant &v : p_list) {
		names.push_back(String(dict(v).get("name", String())));
	}
	return names;
}

static Ref<ProjectIndexSnapshot> make_snapshot() {
	Ref<ProjectIndex> index;
	index.instantiate();
	Vector<Ref<LangDocument>> docs;
	const Vector<Pair<String, String>> sources = {
		{ "res://components/inventory-slot.html", "<div class=\"slot\"><slot name=\"icon\"></slot><slot></slot><span bind:text=\"label\"></span></div>\n" },
		{ "res://components/inventory-slot.gd", "extends HtmlComponent\n\nvar label := \"\"\n\nfunc _ready(el):\n\tvar c = el.get_attribute(\"count\")\n\nfunc _attribute_changed(name, old_value, new_value):\n\tif name == \"count\":\n\t\tpass\n" },
		{ "res://components/plain-card.html", "<div class=\"card\"><slot></slot></div>\n" },
		{ "res://page.html", "<inventory-slot count=\"3\"></inventory-slot>\n" },
	};
	for (const Pair<String, String> &s : sources) {
		docs.push_back(LangDocument::analyse(s.first, s.second));
	}
	index->update_documents(docs);
	return index->get_snapshot();
}

static Dictionary web_types_of(const Ref<ProjectIndexSnapshot> &p_snapshot, const LangWebTypesOptions &p_options = LangWebTypesOptions()) {
	return dict(parse(LangWebTypes::generate_web_types(LangDialect::build(p_snapshot), p_options)));
}

static Array contributions(const Dictionary &p_root, const String &p_namespace, const String &p_kind) {
	return array(dict(dict(p_root["contributions"])[p_namespace]).get(p_kind, Array()));
}

TEST_CASE("[HtmlUI][WebTypes] the Web-Types file is JSON with the fields JetBrains' IDEs need") {
	const Dictionary root = web_types_of(Ref<ProjectIndexSnapshot>());
	REQUIRE(!root.is_empty());
	CHECK(String(root["$schema"]) == "https://json.schemastore.org/web-types");
	CHECK(String(root["name"]) == "godot-html-ui");
	CHECK(!String(root["version"]).is_empty());
	CHECK(String(root["description-markup"]) == "markdown");
	const Dictionary c = dict(root["contributions"]);
	CHECK(c.has("html"));
	CHECK(c.has("css"));
	// The same project makes the same bytes, so an IDE is not made to read an unchanged file again.
	const LangDialect dialect = LangDialect::build(Ref<ProjectIndexSnapshot>());
	CHECK(LangWebTypes::generate_web_types(dialect) == LangWebTypes::generate_web_types(dialect));
}

TEST_CASE("[HtmlUI][WebTypes] the dialect's elements and the attributes they read are listed, with words and a link") {
	const Dictionary root = web_types_of(Ref<ProjectIndexSnapshot>());
	const Array elements = contributions(root, "html", "elements");
	for (const LangElementInfo &e : LangCatalog::get_elements()) {
		const Dictionary element = find_named(elements, e.name);
		INFO(e.name);
		REQUIRE(!element.is_empty());
		CHECK(!String(element["description"]).is_empty());
		CHECK(String(element["doc-url"]).begins_with("https://"));
		for (const LangNameDoc &a : e.attributes) {
			CHECK(!find_named(array(element["attributes"]), a.name).is_empty());
		}
	}
	CHECK(!find_named(elements, "godot-slot").is_empty());
	CHECK(!find_named(elements, "godot-input").is_empty());
	CHECK(!find_named(array(find_named(elements, "godot-input")["attributes"]), "action").is_empty());
	// Attributes that stand alone say so, or the IDE asks for a value (`<lottie loop>` is how it is written).
	const Dictionary loop = find_named(array(find_named(elements, "lottie")["attributes"]), "loop");
	REQUIRE(!loop.is_empty());
	CHECK(String(dict(loop["value"])["kind"]) == "no-value");
	CHECK(!dict(find_named(array(find_named(elements, "lottie")["attributes"]), "src")).has("value"));
}

TEST_CASE("[HtmlUI][WebTypes] every bind: kind, and on: with the common events, are attributes; the rest are matched by a pattern") {
	const Dictionary root = web_types_of(Ref<ProjectIndexSnapshot>());
	const Array attributes = contributions(root, "html", "attributes");
	for (const LangBindingKind &kind : LangCatalog::get_binding_kinds()) {
		INFO(kind.name);
		if (kind.takes_suffix) {
			// The name that completion offers, and a pattern that accepts what is written after the dot.
			Dictionary pattern_one;
			for (const Variant &v : attributes) {
				const Dictionary d = dict(v);
				if (d.has("pattern") && String(d["pattern"]).begins_with("bind:" + kind.name + "\\.")) {
					pattern_one = d;
				}
			}
			CHECK(!pattern_one.is_empty());
		}
		if (!kind.takes_suffix || kind.suffix_is_optional) {
			CHECK(!find_named(attributes, "bind:" + kind.name).is_empty());
		} else {
			CHECK(!find_named(attributes, "bind:" + kind.name + ".").is_empty());
		}
	}
	for (const String &event : LangCatalog::get_event_names()) {
		INFO(event);
		const Dictionary a = find_named(attributes, "on:" + event);
		CHECK(!a.is_empty());
		CHECK(!String(a["description"]).is_empty());
	}
	const Dictionary any_event = find_named(attributes, "on:<event>");
	REQUIRE(!any_event.is_empty());
	CHECK(bool(any_event["hide-from-completion"]));
	CHECK(String(any_event["pattern"]).begins_with("on:"));
	CHECK(!find_named(attributes, "hold-duration").is_empty());
}

TEST_CASE("[HtmlUI][WebTypes] every -godot-* property the engine supports is a CSS property, with its facts, and none is added by hand") {
	const Dictionary root = web_types_of(Ref<ProjectIndexSnapshot>());
	const Array properties = contributions(root, "css", "properties");
	Vector<String> expected;
	for (const StringName &name : css_get_supported_properties()) {
		if (String(name).begins_with("-godot-")) {
			expected.push_back(name);
		}
	}
	CHECK(expected.size() > 5);
	for (const String &name : expected) {
		INFO(name);
		const Dictionary p = find_named(properties, name);
		REQUIRE(!p.is_empty());
		const String description = p["description"];
		CHECK(description.contains("Initial value: `"));
		CHECK(description.contains("Inherited: "));
		CHECK(String(p["doc-url"]).contains("/tutorials/ui/html_ui/supported_css.html"));
	}
	// And nothing else with that prefix: a property that is not in the engine's table is not offered.
	for (const String &name : names_of(properties)) {
		if (name.begins_with("-godot-")) {
			CHECK(expected.has(name));
		}
	}
	// The standard properties are the IDE's own.
	CHECK(find_named(properties, "display").is_empty());
	// The theme's items, matched by a pattern.
	const Dictionary theme = find_named(properties, "--theme-<name>");
	REQUIRE(!theme.is_empty());
	CHECK(String(theme["pattern"]) == "--theme-.+");
}

TEST_CASE("[SceneTree][HtmlUI][WebTypes] the items of the default theme are named --theme-<Type>-<item> properties, sorted, colours, constants and font sizes only") {
	const Array properties = contributions(web_types_of(Ref<ProjectIndexSnapshot>()), "css", "properties");
	// A colour, a constant and a font size, named so they complete and carry words.
	const Dictionary colour = find_named(properties, "--theme-Button-font_color");
	REQUIRE(!colour.is_empty());
	CHECK(String(colour["description"]).contains("colour"));
	CHECK(String(colour["description"]).contains("`Button`"));
	CHECK_FALSE(colour.has("pattern"));
	const Dictionary constant = find_named(properties, "--theme-BoxContainer-separation");
	REQUIRE(!constant.is_empty());
	CHECK(String(constant["description"]).contains("constant"));
	const Dictionary font_size = find_named(properties, "--theme-Button-font_size");
	REQUIRE(!font_size.is_empty());
	CHECK(String(font_size["description"]).contains("font size"));
	// Styleboxes, fonts and icons are no value for var(): not listed.
	CHECK(find_named(properties, "--theme-Button-normal").is_empty());
	CHECK(find_named(properties, "--theme-Button-font").is_empty());
	// Sorted, no name twice.
	Vector<String> theme_names;
	for (const String &name : names_of(properties)) {
		if (name.begins_with("--theme-") && name != "--theme-<name>") {
			theme_names.push_back(name);
		}
	}
	CHECK_GT(theme_names.size(), 200);
	Vector<String> sorted = theme_names;
	sorted.sort();
	CHECK(sorted == theme_names);
	for (int i = 1; i < theme_names.size(); i++) {
		CHECK_NE(theme_names[i], theme_names[i - 1]);
	}
}

TEST_CASE("[HtmlUI][WebTypes] the -godot-* properties in properties.json are the ones in the file (a new one appears with no code change)") {
	const String path = "modules/html_ui/style/properties.json";
	if (!FileAccess::exists(path)) {
		MESSAGE("properties.json is not beside the working directory; the table check above covers it");
		return;
	}
	const Dictionary json = dict(parse(FileAccess::get_file_as_string(path)));
	Vector<String> in_json;
	for (const Variant &v : array(json["properties"])) {
		const String name = dict(v).get("name", String());
		if (name.begins_with("-godot-")) {
			in_json.push_back(name);
		}
	}
	const Array properties = contributions(web_types_of(Ref<ProjectIndexSnapshot>()), "css", "properties");
	Vector<String> in_file;
	for (const String &name : names_of(properties)) {
		if (name.begins_with("-godot-")) {
			in_file.push_back(name);
		}
	}
	in_json.sort();
	in_file.sort();
	CHECK(in_json.size() > 5);
	CHECK(in_file == in_json);
}

TEST_CASE("[HtmlUI][WebTypes] the pseudo-classes and pseudo-elements of the dialect come from the selector parser and the user agent style sheet") {
	const Dictionary root = web_types_of(Ref<ProjectIndexSnapshot>());
	const Array classes = contributions(root, "css", "pseudo-classes");
	for (const String &name : css_get_pseudo_class_names()) {
		if (name.begins_with("-godot-")) {
			INFO(name);
			const Dictionary c = find_named(classes, name);
			REQUIRE(!c.is_empty());
			CHECK(!String(c["description"]).is_empty());
		} else {
			CHECK(find_named(classes, name).is_empty()); // :hover and the rest are the IDE's.
		}
	}
	const Dictionary device = find_named(classes, "-godot-device");
	REQUIRE(!device.is_empty());
	CHECK(bool(device["arguments"]));
	for (const String &d : css_get_device_names()) {
		CHECK(String(device["description"]).contains("`" + d + "`"));
	}
	CHECK(!find_named(classes, "-godot-gamepad").is_empty());

	const Array elements = contributions(root, "css", "pseudo-elements");
	CHECK(elements.size() > 10);
	for (const String &name : names_of(elements)) {
		CHECK(name.begins_with("-godot-"));
		CHECK(!name.ends_with("-"));
	}
	CHECK(!find_named(elements, "-godot-select-text").is_empty());
	CHECK(!find_named(elements, "-godot-calendar-day").is_empty());
	// A comment in the style sheet that names `::-godot-*` or a one-colon pseudo-class does not make one.
	CHECK(find_named(elements, "-godot-native").is_empty());
	CHECK(find_named(elements, "-godot").is_empty());

	// The scan itself.
	const Vector<String> scanned = LangDialect::scan_pseudo_elements("a::-godot-one { } b::-godot-two-x , c::-godot-one:hover {} /* ::-godot-* and ::-godot- and ::-godot-media-* */ d::before {}");
	CHECK(scanned == Vector<String>({ "-godot-one", "-godot-two-x" }));
}

TEST_CASE("[HtmlUI][WebTypes] the project's components are elements, with the attributes their script reads, their slots and where the file is") {
	const Dictionary root = web_types_of(make_snapshot());
	const Array elements = contributions(root, "html", "elements");
	const Dictionary slot = find_named(elements, "inventory-slot");
	REQUIRE(!slot.is_empty());
	CHECK(String(slot["description"]).contains("res://components/inventory-slot.html"));
	const Array attributes = array(slot["attributes"]);
	CHECK(!find_named(attributes, "count").is_empty());
	// Any other attribute is accepted, so a component never earns a warning for one the script does not name.
	const Dictionary any = find_named(attributes, "Any attribute");
	REQUIRE(!any.is_empty());
	CHECK(String(any["pattern"]) == ".+");
	CHECK(bool(any["hide-from-completion"]));
	const Dictionary sections = dict(slot["description-sections"]);
	CHECK(String(sections["Slots"]).contains("`icon`"));
	CHECK(String(sections["Slots"]).contains("`default`"));
	CHECK(String(sections["Script"]).contains("components/inventory-slot.gd"));

	// A component with no script: its tag is there, with nothing but the any-attribute rule.
	const Dictionary card = find_named(elements, "plain-card");
	REQUIRE(!card.is_empty());
	CHECK(array(card["attributes"]).size() == 1);
	CHECK(!dict(card["description-sections"]).has("Script"));

	// Go to Declaration on the tag in Rider: `source` is the template, from the folder the file is written to.
	const Dictionary source = dict(slot["source"]);
	CHECK_EQ(String(source["file"]), String("../../components/inventory-slot.html"));
	CHECK_EQ(int(source["offset"]), 0);
	LangWebTypesOptions at_root;
	at_root.folder = "res://";
	CHECK_EQ(String(dict(find_named(contributions(web_types_of(make_snapshot(), at_root), "html", "elements"), "inventory-slot")["source"])["file"]), String("components/inventory-slot.html"));
	LangWebTypesOptions deeper;
	deeper.folder = "res://tools/ide";
	CHECK_EQ(String(dict(find_named(contributions(web_types_of(make_snapshot(), deeper), "html", "elements"), "inventory-slot")["source"])["file"]), String("../../components/inventory-slot.html"));
	// A file outside the project, or standard output, has no path to give.
	LangWebTypesOptions outside;
	outside.folder = String();
	CHECK_FALSE(find_named(contributions(web_types_of(make_snapshot(), outside), "html", "elements"), "inventory-slot").has("source"));

	// Without a snapshot there are no components, and the dialect's own elements are still there.
	CHECK(find_named(contributions(web_types_of(Ref<ProjectIndexSnapshot>()), "html", "elements"), "inventory-slot").is_empty());
}

TEST_CASE("[HtmlUI][WebTypes] a component added to the index appears in the next file with no change to the generator") {
	Ref<ProjectIndex> index;
	index.instantiate();
	CHECK(find_named(contributions(web_types_of(index->get_snapshot()), "html", "elements"), "brand-new").is_empty());
	index->update_file("res://components/brand-new.html", "<p>x</p>\n");
	index->update_file("res://components/brand-new.gd", "extends HtmlComponent\nfunc _ready(el):\n\tel.get_attribute(\"mood\")\n");
	const Array elements = contributions(web_types_of(index->get_snapshot()), "html", "elements");
	const Dictionary e = find_named(elements, "brand-new");
	REQUIRE(!e.is_empty());
	CHECK(!find_named(array(e["attributes"]), "mood").is_empty());
	index->remove_file("res://components/brand-new.html");
	CHECK(find_named(contributions(web_types_of(index->get_snapshot()), "html", "elements"), "brand-new").is_empty());
}

TEST_CASE("[HtmlUI][WebTypes] every name and pattern in the file is well formed") {
	// What the IDE would reject: a contribution with no name, a pattern that is not a string, a duplicate name in one list.
	const Dictionary root = web_types_of(make_snapshot());
	const char *lists[][2] = { { "html", "elements" }, { "html", "attributes" }, { "css", "properties" }, { "css", "pseudo-classes" }, { "css", "pseudo-elements" } };
	for (const auto &l : lists) {
		INFO(String(l[0]).path_join(l[1]));
		const Array list = contributions(root, l[0], l[1]);
		CHECK(list.size() > 0);
		Vector<String> seen;
		for (const Variant &v : list) {
			const Dictionary d = dict(v);
			REQUIRE(d.has("name"));
			CHECK(d["name"].get_type() == Variant::STRING);
			CHECK(!String(d["name"]).is_empty());
			CHECK(!seen.has(String(d["name"])));
			seen.push_back(d["name"]);
			if (d.has("pattern")) {
				CHECK(d["pattern"].get_type() == Variant::STRING);
				CHECK(!String(d["pattern"]).is_empty());
			}
		}
	}
}

TEST_CASE("[HtmlUI][WebTypes] VS Code custom data lists the same names, in the formats its language services read") {
	const LangDialect dialect = LangDialect::build(make_snapshot());
	const Dictionary html = dict(parse(LangWebTypes::generate_html_custom_data(dialect)));
	CHECK(double(html["version"]) == 1.1);
	const Array tags = array(html["tags"]);
	CHECK(!find_named(tags, "godot-slot").is_empty());
	CHECK(!find_named(tags, "inventory-slot").is_empty());
	const Dictionary godot_input = find_named(tags, "godot-input");
	CHECK(String(dict(godot_input["description"])["kind"]) == "markdown");
	CHECK(!find_named(array(godot_input["attributes"]), "action").is_empty());
	const Array global = array(html["globalAttributes"]);
	CHECK(!find_named(global, "bind:text").is_empty());
	CHECK(!find_named(global, "on:click").is_empty());
	// Names only: the pattern entries have no place in this format.
	CHECK(find_named(global, "on:<event>").is_empty());
	CHECK(find_named(global, "bind:attr.<name>").is_empty());

	const Dictionary css = dict(parse(LangWebTypes::generate_css_custom_data(dialect)));
	CHECK(double(css["version"]) == 1.1);
	CHECK(!find_named(array(css["properties"]), "-godot-stylebox").is_empty());
	CHECK(find_named(array(css["properties"]), "--theme-<name>").is_empty());
	CHECK(!find_named(array(css["pseudoClasses"]), ":-godot-gamepad").is_empty());
	CHECK(!find_named(array(css["pseudoClasses"]), ":-godot-device()").is_empty());
	CHECK(!find_named(array(css["pseudoElements"]), "::-godot-select-text").is_empty());
}

TEST_CASE("[HtmlUI][WebTypes] package.json gets the link and keeps everything else") {
	String text;
	String error;

	// No package.json: one is made, named from the project.
	CHECK(LangIdeFiles::link_web_types("", "./.godot/html_ui/web-types.json", "My Cool Game!", text, error) == OK);
	Dictionary made = dict(parse(text));
	CHECK(String(made["name"]) == "my-cool-game");
	CHECK(bool(made["private"]));
	CHECK(array(made["web-types"]) == Array({ "./.godot/html_ui/web-types.json" }));

	// An existing one: its fields and their order stay.
	const String existing = "{\n  \"name\": \"tool\",\n  \"scripts\": { \"build\": \"x\" },\n  \"version\": \"2.0.0\"\n}\n";
	CHECK(LangIdeFiles::link_web_types(existing, "./a/web-types.json", "p", text, error) == OK);
	CHECK(text.find("\"name\"") < text.find("\"scripts\""));
	CHECK(text.find("\"scripts\"") < text.find("\"version\""));
	CHECK(text.find("\"version\"") < text.find("\"web-types\""));
	Dictionary linked = dict(parse(text));
	CHECK(String(linked["version"]) == "2.0.0");
	CHECK(String(dict(linked["scripts"])["build"]) == "x");
	CHECK(array(linked["web-types"]) == Array({ "./a/web-types.json" }));

	// Linking again changes nothing.
	String again;
	CHECK(LangIdeFiles::link_web_types(text, "./a/web-types.json", "p", again, error) == OK);
	CHECK(again == text);

	// A string becomes a list with the old file kept; a path written without ./ counts as the same.
	CHECK(LangIdeFiles::link_web_types("{\"web-types\": \"./other.json\"}", "./a/web-types.json", "p", text, error) == OK);
	CHECK(array(dict(parse(text))["web-types"]) == Array({ "./other.json", "./a/web-types.json" }));
	CHECK(LangIdeFiles::link_web_types("{\"web-types\": [\"a/web-types.json\"]}", "./a/web-types.json", "p", text, error) == OK);
	CHECK(array(dict(parse(text))["web-types"]) == Array({ "a/web-types.json" }));

	// What cannot be read is refused, and the caller leaves the file alone.
	CHECK(LangIdeFiles::link_web_types("{ not json", "./a.json", "p", text, error) == ERR_PARSE_ERROR);
	CHECK(error.contains("left as it is"));
	CHECK(LangIdeFiles::link_web_types("[1]", "./a.json", "p", text, error) == ERR_PARSE_ERROR);
	CHECK(LangIdeFiles::link_web_types("{\"web-types\": 3}", "./a.json", "p", text, error) == ERR_PARSE_ERROR);
}

TEST_CASE("[HtmlUI][WebTypes] files are written only when their text changes") {
	const String folder = OS::get_singleton()->get_user_data_dir().path_join("web_types_test");
	DirAccess::make_dir_recursive_absolute(folder);
	const String path = folder.path_join("a/b/web-types.json");
	bool changed = true;
	CHECK(FileAccess::exists(path) == false);
	CHECK(LangIdeFiles::write_if_changed(path, "one\n", changed) == OK);
	CHECK(changed);
	CHECK(LangIdeFiles::write_if_changed(path, "one\n", changed) == OK);
	CHECK(!changed);
	CHECK(LangIdeFiles::write_if_changed(path, "two\n", changed) == OK);
	CHECK(changed);
	CHECK(FileAccess::get_file_as_string(path) == "two\n");

	LangIdeOptions options;
	options.web_types_path = path;
	options.write_custom_data = true;
	const LangIdeResult first = LangIdeFiles::generate(make_snapshot(), options);
	CHECK(first.error == OK);
	CHECK(first.written.size() == 3);
	CHECK(FileAccess::exists(folder.path_join("a/b/html-data.json")));
	CHECK(FileAccess::exists(folder.path_join("a/b/css-data.json")));
	const LangIdeResult second = LangIdeFiles::generate(make_snapshot(), options);
	CHECK(second.error == OK);
	CHECK(second.written.size() == 0);
	CHECK(second.unchanged.size() == 3);
	CHECK(dict(parse(FileAccess::get_file_as_string(path))).has("contributions"));

	// A package.json can only link a file inside the project.
	options.link_package_json = true;
	CHECK(LangIdeFiles::generate(make_snapshot(), options).error == ERR_INVALID_PARAMETER);

	DirAccess::remove_absolute(folder.path_join("a/b/web-types.json"));
	DirAccess::remove_absolute(folder.path_join("a/b/html-data.json"));
	DirAccess::remove_absolute(folder.path_join("a/b/css-data.json"));
}

} // namespace TestHtmlUIWebTypes

#endif // TOOLS_ENABLED
