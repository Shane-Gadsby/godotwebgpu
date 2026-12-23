/**************************************************************************/
/*  test_html_ui_localisation.h                                           */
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

#include "core/string/translation.h"
#include "core/string/translation_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_locale_format.h"
#include "modules/html_ui/view/html_view.h"

// Automatic translation of page text and attributes (view/html_localization.cpp): messages, contexts, plurals, translate="no",
// keys, the root's lang and dir, and a locale switch that translates the page again in one update.

namespace TestHtmlUILocalisation {

using namespace HtmlUI;

// Translations for the tests, removed (and the locale put back) when it goes out of scope.
struct Catalogue {
	Ref<Translation> fr, ar;
	String locale_before;

	Catalogue() {
		TranslationServer *ts = TranslationServer::get_singleton();
		locale_before = ts->get_locale();
		fr.instantiate();
		fr->set_locale("fr");
		fr->add_message("Welcome back.", "Bon retour.");
		fr->add_message("Open", "Ouvrir", "verb");
		fr->add_message("Open", "Ouvert", "adjective");
		fr->add_message("Open", "Ouvre");
		fr->add_message("Good morning, traveller", "Bonjour, voyageur");
		fr->add_message("TITLE", "Course de la lanterne");
		fr->add_message("Search", "Rechercher");
		fr->add_message("Items", "Objet"); // codespell:ignore objet
		fr->set_plural_rules_override("Plural-Forms: nplurals=2; plural=(n > 1);");
		Vector<String> forms;
		forms.push_back("%d objet"); // codespell:ignore objet
		forms.push_back("%d objets"); // codespell:ignore objets
		fr->add_plural_message("%d item", forms);
		ts->add_translation(fr);
		ar.instantiate();
		ar->set_locale("ar");
		ar->add_message("Welcome back.", String::utf8("مرحبا بعودتك."));
		ts->add_translation(ar);
	}
	~Catalogue() {
		TranslationServer *ts = TranslationServer::get_singleton();
		ts->remove_translation(fr);
		ts->remove_translation(ar);
		ts->set_locale(locale_before);
		ts->set_pseudolocalization_enabled(false);
	}
};

// What TranslationServer::set_locale() does with a main loop: the SceneTree tells every node in the tree. The test runner has no
// main loop, so the same notification is sent by hand.
static void switch_notified() {
	SceneTree::get_singleton()->notification(MainLoop::NOTIFICATION_TRANSLATION_CHANGED);
}

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

// What the page shows of an element's text: the text boxes below it, as layout made them.
static String shown(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const LayoutTree &t = p_view->get_layout_tree();
	const Dom &dom = p_view->get_dom();
	String out;
	for (NodeId n = dom.next_in_tree_order(e->get_node(), e->get_node()); n != INVALID_NODE; n = dom.next_in_tree_order(n, e->get_node())) {
		if (dom.get(n).type == NODE_TEXT) {
			const BoxId *box = t.node_to_box.getptr(n);
			if (box) {
				out += t.boxes[*box].text;
			}
		}
	}
	return out.strip_edges();
}

TEST_CASE("[HtmlUI][Localisation] page text is translated on load, and the source stays in the DOM") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = make_view("<p id='a'>Welcome   back.</p><p id='b'>\n   Welcome back.\n</p><p id='c'>Not in the catalogue</p><p id='n'>42</p>");
	CHECK(shown(view, "a") == "Bon retour."); // white space is collapsed before the lookup
	CHECK(shown(view, "b") == "Bon retour.");
	CHECK(shown(view, "c") == "Not in the catalogue");
	CHECK(shown(view, "n") == "42");
	CHECK(view->get_element_by_id("a")->get_text_content() == "Welcome   back.");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation][SceneTree] a locale switch translates the page again in one update") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("en");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->load_html_string("<p id='a'>Welcome back.</p><span id='lang'>x</span>");
	view->update_now();
	CHECK(shown(view, "a") == "Welcome back.");
	CHECK(view->get_document_element()->get_attribute("lang") == "en");

	TranslationServer::get_singleton()->set_locale("fr");
	switch_notified();
	view->update_now();
	CHECK(shown(view, "a") == "Bon retour.");
	CHECK(view->get_document_element()->get_attribute("lang") == "fr");

	TranslationServer::get_singleton()->set_locale("ar");
	switch_notified();
	view->update_now();
	CHECK(shown(view, "a") == String::utf8("مرحبا بعودتك."));
	CHECK(view->get_document_element()->get_attribute("lang") == "ar");
	CHECK(view->get_document_element()->get_computed_style("direction") == "rtl");
	CHECK(view->get_element_by_id("lang")->get_computed_style("direction") == "rtl");

	TranslationServer::get_singleton()->set_locale("en");
	switch_notified();
	view->update_now();
	CHECK(shown(view, "a") == "Welcome back.");
	CHECK(view->get_document_element()->get_computed_style("direction") == "ltr");
	CHECK_FALSE(view->get_document_element()->has_attribute("dir")); // the dir the locale set goes with it
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation][SceneTree] the auto translate mode of the view decides, as it does for a Control") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->load_html_string("<p id='a'>Welcome back.</p>");
	view->update_now();
	CHECK(shown(view, "a") == "Bon retour.");
	view->set_auto_translate_mode(::Node::AUTO_TRANSLATE_MODE_DISABLED);
	view->update_now();
	CHECK(shown(view, "a") == "Welcome back.");
	view->set_auto_translate_mode(::Node::AUTO_TRANSLATE_MODE_ALWAYS);
	view->update_now();
	CHECK(shown(view, "a") == "Bon retour.");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation] translate=no, and a nearer translate=yes inside it") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = make_view(
			"<div translate='no'><p id='a'>Welcome back.</p><p id='b' translate='yes'>Welcome back.</p><p id='c' translate='bogus'>Welcome back.</p></div>"
			"<p id='d' translate='no'>Welcome <b id='e'>back.</b></p><script id='s'>Welcome back.</script>");
	CHECK(shown(view, "a") == "Welcome back.");
	CHECK(shown(view, "b") == "Bon retour.");
	CHECK(shown(view, "c") == "Welcome back."); // an invalid value is no value: the ancestor decides
	CHECK(shown(view, "d") == "Welcome back.");
	// Changing the attribute translates (or stops translating) in the same update.
	view->get_element_by_id("a")->set_attribute("translate", "yes");
	view->update_now();
	CHECK(shown(view, "a") == "Bon retour.");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation] message context") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = make_view(
			"<p id='n'>Open</p><p id='v' data-tr-context='verb'>Open</p>"
			"<div data-tr-context='adjective'><p id='a'>Open</p><p id='x' data-tr-context='verb'>Open</p></div>");
	CHECK(shown(view, "n") == "Ouvre");
	CHECK(shown(view, "v") == "Ouvrir");
	CHECK(shown(view, "a") == "Ouvert"); // inherited
	CHECK(shown(view, "x") == "Ouvrir"); // the nearest wins
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation] data-tr keys, with the page's own text as the default") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = make_view("<h1 id='a' data-tr='TITLE'>Lantern Run</h1><h1 id='b' data-tr='MISSING_KEY'>Lantern Run</h1>");
	CHECK(shown(view, "a") == "Course de la lanterne");
	CHECK(shown(view, "b") == "Lantern Run");
	TranslationServer::get_singleton()->set_locale("en");
	view->retranslate();
	view->update_now();
	CHECK(shown(view, "a") == "Lantern Run");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation] plurals take their count from data-tr-n, and %d is filled in") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = make_view(
			"<p id='one' data-tr-plural='%d items' data-tr-n='1'>%d item</p>"
			"<p id='many' data-tr-plural='%d items' data-tr-n='5'>%d item</p>");
	CHECK(shown(view, "one") == "1 objet"); // codespell:ignore objet
	CHECK(shown(view, "many") == "5 objets"); // codespell:ignore objets
	view->get_element_by_id("one")->set_attribute("data-tr-n", "7"); // a binding writes the count like this
	view->update_now();
	CHECK(shown(view, "one") == "7 objets"); // codespell:ignore objets
	TranslationServer::get_singleton()->set_locale("en");
	view->retranslate();
	view->update_now();
	CHECK(shown(view, "one") == "7 items");
	view->get_element_by_id("one")->set_attribute("data-tr-n", "1");
	view->update_now();
	CHECK(shown(view, "one") == "1 item");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation] attributes: placeholder, title, button values and option labels") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = make_view(
			"<input id='i' placeholder='Search' title='Search'><input id='b' type='button' value='Search'><input id='t' type='text' value='Search'>"
			"<input id='k' placeholder='Search' translate='no'><select id='s'><option>Search</option></select>");
	Dom &dom = view->get_dom();
	const NodeId i = view->get_element_by_id("i")->get_node();
	CHECK(dom.get_display_attribute(i, "placeholder") == "Rechercher");
	CHECK(dom.get_display_attribute(i, "title") == "Rechercher");
	CHECK(dom.get_display_attribute(view->get_element_by_id("b")->get_node(), "value") == "Rechercher");
	CHECK(dom.get_display_attribute(view->get_element_by_id("t")->get_node(), "value") == "Search"); // a text field's value is the user's
	CHECK(dom.get_display_attribute(view->get_element_by_id("k")->get_node(), "placeholder") == "Search");
	CHECK(view->get_element_by_id("i")->get_attribute("placeholder") == "Search"); // the source
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation] the text a binding writes is the data's, unless translate=yes asks") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	Dictionary model;
	model["greeting"] = "Welcome back.";
	view->set_model(model);
	view->load_html_string("<p id='a' bind:text='greeting'></p><p id='b' bind:text='greeting' translate='yes'></p><p id='c'>Welcome back.</p>");
	view->update_now();
	CHECK(shown(view, "a") == "Welcome back.");
	CHECK(shown(view, "b") == "Bon retour.");
	CHECK(shown(view, "c") == "Bon retour.");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation] text and attributes written by {{ }} are the data's too, unless translate=yes asks") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	Dictionary model;
	model["greeting"] = "Welcome back.";
	model["term"] = "Search";
	view->set_model(model);
	view->load_html_string("<p id='a'>{{ greeting }}</p><p id='b' translate='yes'>{{ greeting }}</p><p id='c' title='{{ term }}'>x</p><p id='d' translate='yes' title='{{ term }}'>x</p>");
	view->update_now();
	CHECK(shown(view, "a") == "Welcome back.");
	CHECK(shown(view, "b") == "Bon retour.");
	Dom &dom = view->get_dom();
	CHECK(dom.get_display_attribute(view->get_element_by_id("c")->get_node(), "title") == "Search");
	CHECK(dom.get_display_attribute(view->get_element_by_id("d")->get_node(), "title") == "Rechercher");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation] lang on the root follows the locale, :lang() matches it, and the opt-outs") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("fr");
	HtmlView *view = make_view("<style>p:lang(fr) { color: rgb(1, 2, 3) } p:lang(en) { color: rgb(4, 5, 6) }</style><p id='a'>x</p><p id='b' lang='en'>x</p>");
	CHECK(view->get_document_element()->get_attribute("lang") == "fr");
	CHECK(view->get_element_by_id("a")->get_computed_style("color") == "rgb(1, 2, 3)");
	CHECK(view->get_element_by_id("b")->get_computed_style("color") == "rgb(4, 5, 6)");
	view->set_auto_lang(false);
	view->load_html_string("<html lang='de'><body><p id='a'>x</p></body></html>");
	view->update_now();
	CHECK(view->get_document_element()->get_attribute("lang") == "de");
	memdelete(view);

	// The author's own dir on <html> stays; so does everything when auto_direction is off.
	TranslationServer::get_singleton()->set_locale("ar");
	view = make_view("<html dir='ltr'><body><p id='a'>x</p></body></html>");
	CHECK(view->get_element_by_id("a")->get_computed_style("direction") == "ltr");
	memdelete(view);
	view = memnew(HtmlView);
	view->set_auto_direction(false);
	view->set_size(Size2(800, 600));
	view->load_html_string("<p id='a'>x</p>");
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_computed_style("direction") == "ltr");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation] pseudolocalisation reaches the page's text") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("en");
	TranslationServer::get_singleton()->set_pseudolocalization_enabled(true);
	HtmlView *view = make_view("<p id='a'>Welcome</p><p id='b' translate='no'>Welcome</p>");
	CHECK(shown(view, "a") != "Welcome");
	CHECK(shown(view, "a").length() >= 7);
	CHECK(shown(view, "b") == "Welcome");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation] number, percent and date formats follow the locale") {
	CHECK(HtmlView::format_number(1234567.891, 2, "en") == "1,234,567.89");
	CHECK(HtmlView::format_number(1234567.891, 2, "de") == "1.234.567,89");
	CHECK(HtmlView::format_number(1234567.891, 2, "fr") == String("1") + String::chr(0x202F) + "234" + String::chr(0x202F) + "567,89");
	CHECK(HtmlView::format_number(1234567.891, 2, "ru_RU") == String("1") + String::chr(0xA0) + "234" + String::chr(0xA0) + "567,89");
	CHECK(HtmlView::format_number(1234567.891, 2, "hi") == "12,34,567.89");
	CHECK(HtmlView::format_number(1234567.891, 2, "en_IN") == "12,34,567.89");
	CHECK(HtmlView::format_number(999, -1, "en") == "999");
	CHECK(HtmlView::format_number(1000.5, -1, "en") == "1,000.5");
	CHECK(HtmlView::format_number(-1234.5, 1, "en") == "-1,234.5");
	CHECK(HtmlView::format_number(1234.5, 1, "ar") == "1,234.5"); // Chrome 159 writes plain ar with Western digits (task 297)
	CHECK(HtmlView::format_number(1234.5, 1, "ar_EG") == String::utf8("١٬٢٣٤٫٥")); // and the Mashreq with Arabic-Indic digits and separators
	CHECK(HtmlView::format_percent(0.256, 0, "en") == "26%");
	CHECK(HtmlView::format_percent(0.256, 1, "de") == String("25,6") + String::chr(0xA0) + "%");
	// UTC: 2026-12-12 15:04:00
	const double stamp = 1797087840.0;
	CHECK(LocaleFormat::format_date(stamp, "iso", "en", false) == "2026-12-12");
	CHECK(LocaleFormat::format_date(stamp, "short", "en_US", false) == "12/12/2026");
	CHECK(LocaleFormat::format_date(stamp, "short", "en_GB", false) == "12/12/2026");
	CHECK(LocaleFormat::format_date(stamp, "short", "de", false) == "12.12.2026");
	CHECK(LocaleFormat::format_date(stamp, "short", "ja", false) == "2026/12/12");
	CHECK(LocaleFormat::format_date(stamp, "long", "en", false) == "December 12, 2026");
	CHECK(LocaleFormat::format_date(stamp, "long", "fr", false) == "12 December 2026"); // month names come from the catalogue
	CHECK(LocaleFormat::format_date(stamp, "time", "en", false) == "3:04 PM");
	CHECK(LocaleFormat::format_date(stamp, "time", "de", false) == "15:04");
}

TEST_CASE("[HtmlUI][Localisation] bindings call the format helpers, and a locale switch evaluates them again") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("en");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	Dictionary model;
	model["score"] = 1234567;
	model["hp"] = 0.5;
	view->set_model(model);
	view->load_html_string("<p id='a' bind:text='format_number(score)'></p><p id='b' bind:text='format_percent(hp)'></p>");
	view->update_now();
	CHECK(shown(view, "a") == "1,234,567");
	CHECK(shown(view, "b") == "50%");
	TranslationServer::get_singleton()->set_locale("de");
	view->retranslate();
	view->update_now();
	CHECK(shown(view, "a") == "1.234.567");
	CHECK(shown(view, "b") == String("50") + String::chr(0xA0) + "%");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation] text that does not fit its box is found, for checking a layout against longer translations") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("en");
	HtmlView *view = make_view(
			"<style>body{margin:0;font:16px sans-serif} .box{width:60px;height:24px;overflow:hidden} .fixed{width:60px} .ok{width:300px}</style>"
			"<div id='a' class='box'>Short</div><div id='b' class='box'>A considerably longer label than fits</div>"
			"<div id='c' class='fixed'><span style='white-space:nowrap'>No wrapping in this one</span></div><div id='d' class='ok'>Plenty of room</div>"
			"<div id='e' style='width:80px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap'>Cut off with dots</div>");
	const Array list = view->find_text_overflows();
	HashSet<String> ids;
	for (int i = 0; i < list.size(); i++) {
		const Dictionary d = list[i];
		const Ref<HtmlElement> e = d["element"];
		ids.insert(e->get_attribute("id"));
	}
	CHECK_FALSE(ids.has("a"));
	CHECK(ids.has("b"));
	CHECK(ids.has("c"));
	CHECK_FALSE(ids.has("d"));
	CHECK(ids.has("e"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Localisation] text nobody can see and text a scroll container scrolls to are not reported as not fitting") {
	Catalogue cat;
	TranslationServer::get_singleton()->set_locale("en");
	HtmlView *view = make_view(
			"<style>body{margin:0;font:16px sans-serif} .box{width:60px;height:24px;overflow:hidden}</style>"
			"<div id='a' class='box'>A considerably longer label than fits</div>"
			"<div id='b' class='box' style='visibility:hidden'>A considerably longer label than fits</div>"
			"<div id='c' style='width:80px;height:40px;overflow:auto'>One line of text that is far wider than the box, kept on a line<br>two<br>three<br>four</div>"
			"<select id='d'><option>A very long first option that sets the width of nothing</option><option>Short</option></select>");
	const Array list = view->find_text_overflows();
	HashSet<String> ids;
	for (int i = 0; i < list.size(); i++) {
		const Dictionary d = list[i];
		const Ref<HtmlElement> e = d["element"];
		ids.insert(e->get_attribute("id"));
	}
	CHECK(ids.has("a"));
	CHECK_FALSE(ids.has("b"));
	CHECK_FALSE(ids.has("c"));
	CHECK_FALSE(ids.has("d"));
	CHECK(ids.size() == 1);
	memdelete(view);
}

} // namespace TestHtmlUILocalisation
