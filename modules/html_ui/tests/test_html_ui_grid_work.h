/**************************************************************************/
/*  test_html_ui_grid_work.h                                              */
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

#include "core/os/os.h"
#include "core/string/print_string.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/layout/layout_work_stats.h"
#include "modules/html_ui/tests/test_html_ui_table_grid_work.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 704 (item 27 of the first-principles review): a grid measures only what its tracks read, the minimum and maximum widths of a grid come from
// one set-up, and a multi-column container does not walk its run for table rows when it has none. Each case counts the work
// (layout/layout_work_stats.h) and asserts the count that follows; the counts before are in the pending note.

namespace TestHtmlUIGridWork {

using namespace HtmlUI;
using TestHtmlUITableGridWork::make_view;

// A grid of 200 items.
static String grid_page(int p_items) {
	String h = "<!DOCTYPE html><div id='g' class='g'>";
	for (int i = 0; i < p_items; i++) {
		h += vformat("<div class='i' id='i%d'>Item %d</div>", i, i);
	}
	return h + "</div>";
}

static const char *GRID_FIXED_CSS = "body{margin:0;font:14px sans-serif}.g{display:grid;grid-template-columns:repeat(8,64px);grid-auto-rows:64px;gap:4px}.i{border:1px solid #888}";
static const char *GRID_AUTO_CSS = "body{margin:0;font:14px sans-serif}.g{display:grid;grid-template-columns:repeat(8,auto);gap:4px}.i{border:1px solid #888}";

TEST_CASE("[HtmlUI][GridWork] a grid of fixed tracks does not measure its items to size them") {
	const LayoutWorkStats start = layout_work();
	HtmlView *view = make_view(GRID_FIXED_CSS, grid_page(200));
	view->update_now();
	const int64_t contributions = layout_work().grid_contributions - start.grid_contributions;
	const int64_t heights = layout_work().grid_height_measures - start.grid_height_measures;
	const int64_t setups = layout_work().grid_setups - start.grid_setups;
	const int64_t tracks = layout_work().grid_tracks_sized - start.grid_tracks_sized;
	MESSAGE("704 first layout of a fixed 200-item grid: ", contributions, " contributions, ", heights, " height measures, ", setups, " set-ups, ", tracks, " tracks sized");
	CHECK_MESSAGE(contributions == 0, "contributions asked: ", contributions);
	CHECK_MESSAGE(heights == 0, "items laid out to find their height: ", heights);
	CHECK_MESSAGE(setups <= 1, "set-ups: ", setups);
	const LayoutWorkStats edit_start = layout_work();
	view->get_element_by_id("i77")->set_text_content("Another item");
	view->update_now();
	const int64_t edit_contributions = layout_work().grid_contributions - edit_start.grid_contributions;
	const int64_t edit_setups = layout_work().grid_setups - edit_start.grid_setups;
	MESSAGE("704 one item edited: ", edit_contributions, " contributions, ", edit_setups, " set-ups");
	CHECK_MESSAGE(edit_contributions == 0, "contributions asked for one edit: ", edit_contributions);
	CHECK_MESSAGE(edit_setups <= 1, "set-ups for one edit: ", edit_setups);
	// Control: tracks that read the content do ask the items.
	const LayoutWorkStats auto_start = layout_work();
	HtmlView *autov = make_view(GRID_AUTO_CSS, grid_page(200));
	autov->update_now();
	CHECK(layout_work().grid_contributions - auto_start.grid_contributions >= 200);
	memdelete(view);
	memdelete(autov);
}

// A grid that is measured by its parent (an inline grid in a row flex) was set up for each question: both widths, and again in its own layout.
TEST_CASE("[HtmlUI][GridWork] an inline grid in a flex row is set up once for both widths") {
	String h = "<!DOCTYPE html><div class='f'><div class='g' id='g'>";
	for (int i = 0; i < 100; i++) {
		h += vformat("<span>item %d</span>", i);
	}
	h += "</div><p>beside</p></div>";
	const char *css = "body{margin:0;font:14px sans-serif}.f{display:flex;width:600px}.g{display:inline-grid;grid-template-columns:repeat(10,auto)}";
	const LayoutWorkStats start = layout_work();
	HtmlView *view = make_view(css, h);
	view->update_now();
	const int64_t setups = layout_work().grid_setups - start.grid_setups;
	MESSAGE("704 inline grid of 100 items in a flex row: ", setups, " set-ups");
	CHECK_MESSAGE(setups <= 3, "set-ups: ", setups); // (4 before: both widths from one set-up, and the flex row asks the grid at two widths still: task 672)
	memdelete(view);
}

// Task 704 (GRID-21): a multi-column container with no table rows does not walk its run for them.
static String article_page(int p_paragraphs) {
	String h = "<!DOCTYPE html><div id='a' class='a'>";
	for (int i = 0; i < p_paragraphs; i++) {
		h += vformat("<p id='p%d'>Paragraph %d of the article, with enough words in it to take several lines of a narrow column when it is laid out in three of them side by side.</p>", i, i);
	}
	return h + "</div>";
}

TEST_CASE("[HtmlUI][MulticolWork] columns of text are searched for table rows once, not twice") {
	const char *css = "body{margin:0;font:14px sans-serif}.a{column-count:3;column-gap:20px;width:600px}p{margin:0 0 6px}";
	const LayoutWorkStats start = layout_work();
	HtmlView *view = make_view(css, article_page(100));
	view->update_now();
	const int64_t visits = layout_work().mc_mark_visits - start.mc_mark_visits;
	const int64_t steps = layout_work().mc_line_steps - start.mc_line_steps;
	MESSAGE("704 first layout of a 3-column article of 100 paragraphs: ", visits, " boxes visited for table rows, ", steps, " line tops compared");
	CHECK_MESSAGE(visits <= 110, "boxes visited for table rows (100 paragraphs, once): ", visits);
	const LayoutWorkStats edit_start = layout_work();
	view->get_element_by_id("p40")->set_text_content("A shorter paragraph.");
	view->update_now();
	MESSAGE("704 one paragraph edited: ", layout_work().mc_mark_visits - edit_start.mc_mark_visits, " visits, ", layout_work().mc_line_steps - edit_start.mc_line_steps, " line tops compared");
	CHECK_MESSAGE(layout_work().mc_mark_visits - edit_start.mc_mark_visits <= 220, "boxes visited for table rows after one edit");
	HtmlView *fresh = make_view(css, article_page(100));
	fresh->get_element_by_id("p40")->set_text_content("A shorter paragraph.");
	fresh->update_now();
	CHECK(view->dump_layout().hash() == fresh->dump_layout().hash());
	memdelete(view);
	memdelete(fresh);
}

} // namespace TestHtmlUIGridWork
