/**************************************************************************/
/*  test_html_ui_source_spans.h                                           */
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

#include "core/config/project_settings.h"
#include "core/os/memory.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// html_ui/debug/keep_source_spans (task 938): off, a view keeps nothing of where its nodes came from in the page's text. The page
// behaves the same (`{{ }}` in parsed text is still bound), and only the line numbers of warnings are lost.

namespace TestHtmlUISourceSpans {

using namespace HtmlUI;

struct Warnings {
	String all;
	ErrorHandlerList handler;
	Warnings() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~Warnings() { remove_error_handler(&handler); }
	static void _handle(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<Warnings *>(p_self)->all += String::utf8(p_errorexp && p_errorexp[0] ? p_errorexp : p_error) + "\n";
	}
};

struct KeepSpans {
	Variant was = ProjectSettings::get_singleton()->get_setting("html_ui/debug/keep_source_spans");
	explicit KeepSpans(bool p_keep) { ProjectSettings::get_singleton()->set_setting("html_ui/debug/keep_source_spans", p_keep); }
	~KeepSpans() { ProjectSettings::get_singleton()->set_setting("html_ui/debug/keep_source_spans", was); }
};

static HtmlView *make_view(const String &p_html, const Variant &p_model) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_model(p_model);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static String text_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	return e.is_valid() ? e->get_text_content() : String("<missing>");
}

TEST_CASE("[HtmlUI][SourceSpans] without source spans a view keeps none, behaves the same and warns without a line") {
	const String html = "<body>\n<p id=\"a\">n is {{ n }}</p>\n<ul id=\"l\"><li bind:for=\"x in items\">{{ x }}!</li></ul>\n<div id=\"h\"></div>\n<span bind:text=\"nothing.here\"></span>\n</body>";
	Dictionary model;
	model["n"] = 7;
	Array items;
	items.push_back("u");
	items.push_back("v");
	model["items"] = items;

	for (int keep = 0; keep < 2; keep++) {
		KeepSpans setting(keep == 1);
		Warnings warnings;
		HtmlView *view = make_view(html, model);
		CHECK(view->get_dom().is_keeping_source_spans() == (keep == 1));
		CHECK((view->get_dom().get_source_bytes() > 0) == (keep == 1));
		CHECK(text_of(view, "a") == "n is 7");
		CHECK(text_of(view, "l") == "u!v!");
		CHECK_MESSAGE(warnings.all.contains("nothing.here"), "the broken binding is reported");
		CHECK_MESSAGE(warnings.all.contains("<string>:5:") == (keep == 1), warnings.all);
		// Text a script writes is data with or without the spans; markup it writes is bound.
		Ref<HtmlElement> h = view->get_element_by_id("h");
		h->set_text_content("{{ n }}");
		view->update_now();
		CHECK(h->get_text_content() == "{{ n }}");
		h->set_inner_html("<b id=\"i\">{{ n }}</b>");
		view->update_now();
		CHECK(text_of(view, "i") == "7");
		memdelete(view);
	}
}

// What the spans cost a view (printed for the class reference and the agent guide).
TEST_CASE("[HtmlUI][SourceSpans][Footprint] a view without source spans is smaller") {
	String html = "<body>";
	for (int i = 0; i < 100; i++) {
		html += vformat("<div class=\"row\" id=\"r%d\"><span class=\"name\" title=\"t\">Item %d</span><b data-x=\"1\">x</b></div>\n", i, i);
	}
	html += "</body>";
	int64_t bytes[2] = {};
	uint64_t spans = 0;
	const int views = 50;
	// The first round only warms what all views share (fonts, shaped text, caches), so it is not counted.
	for (int round = 0; round < 3; round++) {
		const int keep = round == 2 ? 1 : 0;
		KeepSpans setting(keep == 1);
		LocalVector<HtmlView *> made;
		made.reserve(views);
		const uint64_t before = Memory::get_mem_usage();
		for (int i = 0; i < views; i++) {
			made.push_back(make_view(html, Variant()));
		}
		bytes[keep] = (int64_t)(Memory::get_mem_usage() - before) / views;
		spans = made[0]->get_dom().get_source_bytes();
		for (HtmlView *v : made) {
			memdelete(v);
		}
	}
	print_line(vformat("SOURCESPANS a view of 100 rows (401 elements): %d bytes with spans, %d without (%d saved; the two tables hold %d)", bytes[1], bytes[0], bytes[1] - bytes[0], (int64_t)spans));
	if (Memory::get_mem_usage() != 0) {
		CHECK(bytes[1] - bytes[0] >= 10000);
	}
}

} // namespace TestHtmlUISourceSpans
