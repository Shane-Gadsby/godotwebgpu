/**************************************************************************/
/*  test_html_ui_incremental_bails.h                                      */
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

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 620: a partial layout that gives up (the page is laid out in full instead) counts why, in LayoutTree::incremental_bails, one counter per
// reason of the IncrementalBail enum.

namespace TestHtmlUIIncrementalBails {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static uint32_t total_bails(const LayoutTree &p_tree) {
	uint32_t total = 0;
	for (int i = 0; i < INCREMENTAL_BAIL_COUNT; i++) {
		total += p_tree.incremental_bails[i];
	}
	return total;
}

TEST_CASE("[HtmlUI][Incremental] a layout that gives up the partial path counts the reason") {
	// A table with collapsed borders: its borders are resolved from the cells' styles for the whole table, so a change to a style anywhere is
	// laid out in full.
	HtmlView *view = make_view("<style>table{border-collapse:collapse}td{border:1px solid #000}</style><p id=a>x</p><table><tr><td>1</td></tr></table>");
	const LayoutTree &tree = view->get_layout_tree();
	const uint32_t bails = tree.incremental_bails[INCREMENTAL_BAIL_COLLAPSED_TABLES];
	const uint32_t full = tree.full_layouts;
	const uint32_t total = total_bails(tree); // (the first layout of the page gave up too: there was nothing retained to lay out in part)
	view->get_element_by_id("a")->set_style("height", "30px");
	view->update_now();
	CHECK(tree.incremental_bails[INCREMENTAL_BAIL_COLLAPSED_TABLES] == bails + 1);
	CHECK(tree.full_layouts == full + 1);
	CHECK(total_bails(tree) == total + 1); // (and no other reason is counted for it)
	memdelete(view);
}

TEST_CASE("[HtmlUI][Incremental] a layout that is done in part counts no reason") {
	HtmlView *view = make_view("<style>#a{width:100px;height:20px;overflow:hidden}</style><div id=a><p id=b>x</p></div><p>after</p>");
	const LayoutTree &tree = view->get_layout_tree();
	const uint32_t total = total_bails(tree);
	const uint32_t partial = tree.incremental_layouts;
	view->get_element_by_id("b")->set_style("height", "30px");
	view->update_now();
	CHECK(tree.incremental_layouts == partial + 1);
	CHECK(total_bails(tree) == total);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Incremental] get_update_stats() reports the bails, in all and by reason") {
	HtmlView *view = make_view("<style>table{border-collapse:collapse}td{border:1px solid #000}</style><p id=a>x</p><table><tr><td>1</td></tr></table>");
	const Dictionary before = view->get_update_stats();
	const Dictionary reasons_before = before["incremental_bail_reasons"];
	CHECK(reasons_before.size() == INCREMENTAL_BAIL_COUNT - 1); // (every key is always there, under a name of its own)
	view->get_element_by_id("a")->set_style("height", "30px");
	view->update_now();
	const Dictionary after = view->get_update_stats();
	const Dictionary reasons_after = after["incremental_bail_reasons"];
	CHECK((int64_t)after["incremental_bails"] == (int64_t)before["incremental_bails"] + 1);
	CHECK((int64_t)reasons_after["collapsed_tables"] == (int64_t)reasons_before["collapsed_tables"] + 1);
	int64_t sum = 0;
	for (const KeyValue<Variant, Variant> &kv : reasons_after) {
		sum += (int64_t)kv.value;
	}
	CHECK(sum == (int64_t)after["incremental_bails"]);
	memdelete(view);
}

} // namespace TestHtmlUIIncrementalBails
