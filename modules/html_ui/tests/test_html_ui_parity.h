/**************************************************************************/
/*  test_html_ui_parity.h                                                 */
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

#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"
#include "scene/resources/font.h"

// Parity dump: parse -> style -> layout driven directly (no HtmlView), one JSON per fixture of the parity harness
// (modules/html_ui/tests/parity). Does nothing unless HTML_UI_PARITY_DIR names that folder; HTML_UI_PARITY_FIXTURES
// (comma separated names, no extension) narrows it. Then run `node compare.mjs` in the parity folder.

namespace TestHtmlUIParity {

using namespace HtmlUI;

static String ident_or_string(const CssTokenList &p_value) {
	for (int i = 0; i < p_value.size(); i++) {
		if (p_value[i].type == CSS_TOKEN_IDENT || p_value[i].type == CSS_TOKEN_STRING) {
			return p_value[i].value;
		}
	}
	return String();
}

static String face_url(const CssTokenList &p_value) {
	for (int i = 0; i < p_value.size(); i++) {
		if (p_value[i].type == CSS_TOKEN_URL) {
			return p_value[i].value;
		}
		if (p_value[i].type == CSS_TOKEN_FUNCTION && p_value[i].value.to_lower() == "url" && i + 1 < p_value.size()) {
			return p_value[i + 1].value;
		}
	}
	return String();
}

static int face_weight(const CssTokenList &p_value) {
	for (int i = 0; i < p_value.size(); i++) {
		if (p_value[i].type == CSS_TOKEN_NUMBER) {
			return (int)p_value[i].number;
		}
		if (p_value[i].type == CSS_TOKEN_IDENT && p_value[i].value.to_lower() == "bold") {
			return 700;
		}
	}
	return 400;
}

TEST_CASE("[HtmlUI][ParityDump] parse, style and lay out every parity fixture") {
	String dir = OS::get_singleton()->get_environment("HTML_UI_PARITY_DIR");
	if (dir.is_empty()) {
		return;
	}
	Vector<String> only;
	String filter = OS::get_singleton()->get_environment("HTML_UI_PARITY_FIXTURES");
	if (!filter.is_empty()) {
		only = filter.split(",", false);
	}
	Ref<DirAccess> da = DirAccess::open(dir.path_join("fixtures"));
	REQUIRE(da.is_valid());
	Vector<String> names;
	da->list_dir_begin();
	for (String f = da->get_next(); !f.is_empty(); f = da->get_next()) {
		if (f.ends_with(".html")) {
			names.push_back(f.get_basename());
		}
	}
	names.sort();
	DirAccess::make_dir_recursive_absolute(dir.path_join("results"));

	HashMap<String, Ref<FontFile>> font_cache;
	int written = 0;
	for (const String &name : names) {
		if (!only.is_empty() && !only.has(name)) {
			continue;
		}
		String fixture_path = dir.path_join("fixtures").path_join(name + ".html");
		String source = FileAccess::get_file_as_string(fixture_path);
		Dom dom;
		REQUIRE(html_parse_document(source, dom) == OK);

		// <style> blocks in tree order.
		Vector<CssStyleSheetData *> sheets;
		for (NodeId n = dom.get_document(); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
			if (dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == "style") {
				CssStyleSheetData *sheet = memnew(CssStyleSheetData);
				css_parse_stylesheet(dom.get_text_content(n), *sheet);
				sheets.push_back(sheet);
			}
		}

		// @font-face: the fixtures use a relative url() to the woff2 files.
		FontResolver::clear_font_faces();
		for (CssStyleSheetData *sheet : sheets) {
			for (const CssRule &rule : sheet->rules) {
				if (rule.type != CSS_RULE_FONT_FACE) {
					continue;
				}
				String family, url;
				int weight = 400;
				for (const CssDeclaration &d : rule.declarations) {
					if (d.name == "font-family") {
						family = ident_or_string(d.value);
					} else if (d.name == "src") {
						url = face_url(d.value);
					} else if (d.name == "font-weight") {
						weight = face_weight(d.value);
					}
				}
				if (family.is_empty() || url.is_empty()) {
					continue;
				}
				String path = dir.path_join("fixtures").path_join(url).simplify_path();
				Ref<FontFile> *cached = font_cache.getptr(path);
				if (!cached) {
					Ref<FontFile> ff;
					ff.instantiate();
					Error err = ff->load_dynamic_font(path);
					if (err != OK) {
						WARN_PRINT(vformat("parity: cannot load %s (%d)", path, (int)err));
					}
					cached = &font_cache.insert(path, ff)->value;
				}
				FontResolver::register_font_face(family, weight, FONT_STYLE_NORMAL, *cached);
			}
		}

		StyleEngine engine;
		Vector<StyleSheetEntry> entries;
		for (int i = 0; i < sheets.size(); i++) {
			StyleSheetEntry e;
			e.sheet = sheets[i];
			e.order = i;
			entries.push_back(e);
		}
		engine.set_sheets(entries);
		MediaEnvironment env;
		env.viewport_size = Vector2(800, 600);
		engine.set_environment(env);
		StyleResult styles;
		engine.update(dom, styles, true);

		LayoutTree tree;
		LayoutEngine layout;
		layout.base_path = fixture_path;
		layout.layout(dom, styles, Vector2(800, 600), tree);
		// HtmlView applies the scroll offsets (0 here) after every layout; sticky boxes already sit away from their static
		// position at scroll 0 when they are stuck to the bottom or right edge of the viewport.
		layout.apply_sticky_offsets(dom, styles, tree);
		Dictionary dump = tree.dump(dom);
		Ref<FileAccess> out = FileAccess::open(dir.path_join("results").path_join(name + ".json"), FileAccess::WRITE);
		REQUIRE(out.is_valid());
		out->store_string(JSON::stringify(dump, " "));
		out.unref();
		written++;
		tree.clear();
		for (CssStyleSheetData *sheet : sheets) {
			memdelete(sheet);
		}
	}
	FontResolver::clear_font_faces();
	CHECK(written > 0);
}

// The style engine's ex, ch, cap and line-height: normal come from the real font (Chrome's numbers for Inter, whole-pixel
// ascent and descent, fractional x-height and advance).
TEST_CASE("[HtmlUI][ParityFontMetrics] the style engine reads real font metrics") {
	Ref<FontFile> ff;
	ff.instantiate();
	REQUIRE(ff->load_dynamic_font("thirdparty/fonts/Inter_Regular.woff2") == OK);
	FontResolver::clear_font_faces();
	FontResolver::register_font_face("MetricsInter", 400, FONT_STYLE_NORMAL, ff);
	ComputedStyle s;
	s.font_family.push_back("MetricsInter");
	s.font_size = 16.0f;
	FontMetrics m = css_get_font_metrics(s);
	CHECK(m.ascent == 16.0f);
	CHECK(m.descent == 4.0f);
	CHECK(m.zero_advance == doctest::Approx(10.094f).epsilon(0.01));
	CHECK(m.x_height == doctest::Approx(8.73f).epsilon(0.02));
	CHECK(m.cap_height == doctest::Approx(11.64f).epsilon(0.02));
	CHECK(s.computed_line_height() == 20.0f); // line-height: normal
	s.font_size = 10.0f; // fractional metrics round: ascent 9.69 -> 10, descent 2.41 -> 2
	m = css_get_font_metrics(s);
	CHECK(m.ascent == 10.0f);
	CHECK(m.descent == 2.0f);
	FontResolver::clear_font_faces();
}

} // namespace TestHtmlUIParity
