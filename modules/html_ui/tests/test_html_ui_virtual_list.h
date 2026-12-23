/**************************************************************************/
/*  test_html_ui_virtual_list.h                                           */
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

#include "core/os/memory.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_pad_nav.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 631: bind:virtual beside bind:for builds only the rows in view and an overscan, recycles them as the list scrolls, and keeps the
// whole list's size, position and count for scroll bars, focus and screen readers. Counts, never times: nodes, boxes, bindings evaluated,
// rows made, recycled and removed (the [Scale][Guard] way: a list ten and a hundred times as long costs the same), and what is on screen
// is held against the rows a plain bind:for makes for the same scroll offset.

namespace TestHtmlUIVirtualList {

using namespace HtmlUI;

static const char *VIRTUAL_CSS = "body{margin:0;font:12px sans-serif}#l{width:400px;height:480px;overflow:auto}.row{height:48px;box-sizing:border-box;display:flex;gap:4px;background:#234;color:#eee}.row.hot{background:#a33}.row b{width:80px}.row i{width:40px}";

static String list_body(bool p_virtual, const String &p_extra_attributes = String()) {
	return String("<div id='l'><template bind:for='r in rows' bind:key='r.id'") + (p_virtual ? " bind:virtual='48px'" : "") + p_extra_attributes + "><div class='row' bind:class.hot='r.hp > 50' bind:attr.title='r.tag'><b bind:text='r.name'></b><i bind:text='r.hp + 1'></i><span>{{ r.tag }}</span></div></template></div>";
}

static Dictionary make_row(int p_id) {
	Dictionary d;
	d["id"] = p_id;
	d["name"] = vformat("row %d", p_id);
	d["hp"] = 10 + (p_id * 7) % 90;
	d["tag"] = vformat("t%d", p_id);
	return d;
}

static Array make_rows(int p_count) {
	Array rows;
	rows.resize(p_count);
	for (int i = 0; i < p_count; i++) {
		rows[i] = make_row(i);
	}
	return rows;
}

static HtmlView *make_view(const String &p_body, const Array &p_rows, bool p_paint_cache = true, const Size2 &p_size = Size2(420, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->get_paint_cache_mut().enabled = p_paint_cache;
	view->add_stylesheet_string(VIRTUAL_CSS);
	Dictionary model;
	model["rows"] = p_rows;
	view->set_model(model);
	view->load_html_string(p_body);
	view->update_now();
	return view;
}

static int64_t stat(HtmlView *p_view, const char *p_name) {
	return (int64_t)p_view->get_binding_stats()[p_name];
}

static int64_t update_stat(HtmlView *p_view, const char *p_name) {
	return (int64_t)p_view->get_update_stats()[p_name];
}

struct Counts {
	int64_t evaluations = 0, key_evaluations = 0, created = 0, removed = 0, moved = 0, recycled = 0, hashes = 0;
	static Counts read(HtmlView *p_view) {
		Counts c;
		c.evaluations = stat(p_view, "evaluations");
		c.key_evaluations = stat(p_view, "key_evaluations");
		c.created = stat(p_view, "rows_created");
		c.removed = stat(p_view, "rows_removed");
		c.moved = stat(p_view, "rows_moved");
		c.recycled = stat(p_view, "rows_recycled");
		c.hashes = stat(p_view, "reconcile_hashes");
		return c;
	}
	Counts operator-(const Counts &p_o) const {
		Counts c;
		c.evaluations = evaluations - p_o.evaluations;
		c.key_evaluations = key_evaluations - p_o.key_evaluations;
		c.created = created - p_o.created;
		c.removed = removed - p_o.removed;
		c.moved = moved - p_o.moved;
		c.recycled = recycled - p_o.recycled;
		c.hashes = hashes - p_o.hashes;
		return c;
	}
	String text() const {
		return vformat("evaluations %d, key evaluations %d, rows made %d removed %d moved %d recycled %d, key hashes %d", evaluations, key_evaluations, created, removed, moved, recycled, hashes);
	}
};

static Ref<HtmlElement> list_of(HtmlView *p_view) {
	return p_view->query_selector("#l");
}

static void scroll_list(HtmlView *p_view, float p_y) {
	list_of(p_view)->scroll_to(Vector2(0, p_y));
	p_view->update_now();
}

// The rows built, each as its title (the tag of the item) and its outer HTML.
static Vector<String> row_titles(HtmlView *p_view) {
	Vector<String> titles;
	TypedArray<HtmlElement> rows = p_view->query_selector_all(".row");
	for (int i = 0; i < rows.size(); i++) {
		Ref<HtmlElement> e = rows[i];
		titles.push_back(e->get_attribute("title"));
	}
	return titles;
}

// What the rows in view look like (their place on the screen and their markup), by title.
static HashMap<String, String> visible_rows(HtmlView *p_view) {
	HashMap<String, String> out;
	const Rect2 port = list_of(p_view)->get_bounding_rect();
	TypedArray<HtmlElement> rows = p_view->query_selector_all(".row");
	for (int i = 0; i < rows.size(); i++) {
		Ref<HtmlElement> e = rows[i];
		const Rect2 r = e->get_bounding_rect();
		if (r.position.y + r.size.y > port.position.y + 0.5f && r.position.y < port.position.y + port.size.y - 0.5f) {
			out[e->get_attribute("title")] = vformat("%s | %s", String(Variant(r)), e->get_outer_html());
		}
	}
	return out;
}

static void check_same_screen(HtmlView *p_virtual, HtmlView *p_plain, const String &p_label) {
	const HashMap<String, String> want = visible_rows(p_plain);
	const HashMap<String, String> have = visible_rows(p_virtual);
	CHECK_MESSAGE(want.size() >= 9, p_label, ": the plain list shows ", want.size(), " rows");
	CHECK_MESSAGE(have.size() == want.size(), p_label, ": the virtual list shows ", have.size(), " rows, the plain one ", want.size());
	for (const KeyValue<String, String> &kv : want) {
		HashMap<String, String>::ConstIterator it = have.find(kv.key);
		CHECK_MESSAGE(bool(it), p_label, ": row ", kv.key, " is not built");
		if (it) {
			CHECK_MESSAGE(it->value == kv.value, p_label, ": row ", kv.key, " differs: ", it->value, " against ", kv.value);
		}
	}
}

TEST_CASE("[HtmlUI][Binding][Virtual] a list of 100,000 builds the rows in view and the overscan, and is as long as the whole list") {
	HtmlView *view = make_view(list_body(true), make_rows(100000));
	Ref<HtmlElement> list = list_of(view);
	const Vector2i range = list->get_virtual_range();
	CHECK_MESSAGE(range == Vector2i(0, 15), "the rows built: ", range); // 480 / 48 = 10 in view, one more for a partial row, 4 of overscan after
	CHECK(row_titles(view).size() == 15);
	CHECK_MESSAGE(list->get_scroll_size().y == doctest::Approx(4800000.0f), "scroll height: ", list->get_scroll_size().y);
	CHECK_MESSAGE(int64_t(view->get_dom().get_live_node_count()) < 400, "nodes: ", int64_t(view->get_dom().get_live_node_count()));
	Ref<HtmlElement> third = list->get_virtual_row(3);
	CHECK(third.is_valid());
	CHECK(list->get_virtual_row(15).is_null());
	if (third.is_valid()) {
		CHECK(third->get_attribute("title") == "t3");
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding][Virtual][Scale][Guard] the nodes, boxes, bindings and memory of a list do not grow with its length") {
	struct Cost {
		int64_t nodes = 0, boxes = 0, evaluations = 0, key_evaluations = 0, hashes = 0, restyled = 0, bytes = 0, rows = 0;
		double first_update_ms = 0;
	};
	// A warm-up, so that the first view's one-time tables are not charged to the smallest list.
	memdelete(make_view(list_body(true), make_rows(10)));
	Cost costs[3];
	const int sizes[3] = { 1000, 10000, 100000 };
	for (int i = 0; i < 3; i++) {
		const Array rows = make_rows(sizes[i]); // (the model is the game's: not the view's cost)
		const uint64_t heap_before = Memory::get_mem_usage();
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		HtmlView *view = make_view(list_body(true), rows);
		costs[i].first_update_ms = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
		costs[i].bytes = (int64_t)Memory::get_mem_usage() - (int64_t)heap_before;
		costs[i].nodes = view->get_dom().get_live_node_count();
		costs[i].boxes = update_stat(view, "boxes");
		costs[i].evaluations = stat(view, "evaluations");
		costs[i].key_evaluations = stat(view, "key_evaluations");
		costs[i].hashes = stat(view, "reconcile_hashes");
		costs[i].restyled = update_stat(view, "restyled_elements");
		costs[i].rows = list_of(view)->get_virtual_range().y;
		MESSAGE(sizes[i], " rows: ", costs[i].rows, " built, ", costs[i].nodes, " nodes, ", costs[i].boxes, " boxes, ", costs[i].evaluations, " evaluations, ", costs[i].key_evaluations, " key evaluations, ", costs[i].hashes, " key hashes, ", costs[i].restyled, " restyled, ", costs[i].bytes, " bytes, first update ", costs[i].first_update_ms, " ms (timing: bq only)");
		memdelete(view);
	}
	for (int i = 1; i < 3; i++) {
		CHECK_MESSAGE(costs[i].nodes == costs[0].nodes, "nodes at ", sizes[i], ": ", costs[i].nodes, " against ", costs[0].nodes);
		CHECK_MESSAGE(costs[i].boxes == costs[0].boxes, "boxes at ", sizes[i], ": ", costs[i].boxes, " against ", costs[0].boxes);
		CHECK_MESSAGE(costs[i].evaluations == costs[0].evaluations, "evaluations at ", sizes[i], ": ", costs[i].evaluations, " against ", costs[0].evaluations);
		CHECK_MESSAGE(costs[i].key_evaluations == costs[0].key_evaluations, "key evaluations at ", sizes[i], ": ", costs[i].key_evaluations, " against ", costs[0].key_evaluations);
		CHECK_MESSAGE(costs[i].hashes == costs[0].hashes, "key hashes at ", sizes[i], ": ", costs[i].hashes, " against ", costs[0].hashes);
		CHECK_MESSAGE(costs[i].restyled == costs[0].restyled, "restyled at ", sizes[i], ": ", costs[i].restyled, " against ", costs[0].restyled);
		CHECK_MESSAGE(costs[i].bytes <= costs[0].bytes + costs[0].bytes / 4 + 65536, "memory at ", sizes[i], ": ", costs[i].bytes, " against ", costs[0].bytes);
	}
	// The control (the counts can fail): a plain bind:for over the same 1,000 and 3,000 rows follows the list.
	int64_t plain_nodes[2];
	const int plain_sizes[2] = { 500, 2000 };
	for (int i = 0; i < 2; i++) {
		HtmlView *view = make_view(list_body(false), make_rows(plain_sizes[i]));
		plain_nodes[i] = view->get_dom().get_live_node_count();
		memdelete(view);
	}
	CHECK_MESSAGE(plain_nodes[1] > plain_nodes[0] * 3, "a plain list: ", plain_nodes[0], " nodes for 500 rows, ", plain_nodes[1], " for 2,000");
	CHECK_MESSAGE(plain_nodes[1] > costs[2].nodes * 5, "a plain list of 2,000 has ", plain_nodes[1], " nodes, a virtual list of 100,000 ", costs[2].nodes);
}

TEST_CASE("[HtmlUI][Binding][Virtual][Scale][Guard] scrolling one row recycles one row, however long the list") {
	for (const int size : { 2000, 100000 }) {
		HtmlView *view = make_view(list_body(true), make_rows(size));
		scroll_list(view, 48.0f * 100); // somewhere in the middle
		CHECK_MESSAGE(list_of(view)->get_virtual_range() == Vector2i(96, 115), "the rows built after the jump: ", list_of(view)->get_virtual_range());
		const Counts before = Counts::read(view);
		scroll_list(view, 48.0f * 101);
		const Counts one = Counts::read(view) - before;
		MESSAGE(size, " rows, one row down: ", one.text());
		CHECK_MESSAGE(list_of(view)->get_virtual_range() == Vector2i(97, 116), "the rows built after one row: ", list_of(view)->get_virtual_range());
		CHECK_MESSAGE(one.recycled == 1, "rows recycled: ", one.recycled);
		CHECK_MESSAGE((one.created == 0 && one.removed == 0), "rows made ", one.created, ", removed ", one.removed);
		CHECK_MESSAGE(one.key_evaluations == 19, "keys worked out: ", one.key_evaluations); // the window's, not the list's
		CHECK_MESSAGE(one.evaluations <= 8, "bindings evaluated: ", one.evaluations); // the list's own and the five of the one row
		CHECK_MESSAGE(one.hashes <= 30, "key hashes: ", one.hashes);
		// A scroll inside the same row changes nothing.
		const Counts mid = Counts::read(view);
		scroll_list(view, 48.0f * 101 + 20);
		CHECK_MESSAGE(list_of(view)->get_virtual_range() == Vector2i(97, 116), "after a scroll inside a row: ", list_of(view)->get_virtual_range());
		const Counts same = Counts::read(view) - mid;
		CHECK_MESSAGE((same.evaluations == 0 && same.recycled == 0 && same.created == 0 && same.removed == 0), "a scroll inside a row: ", same.text());
		// A jump over the whole window rebinds every row and makes none.
		const Counts jump_before = Counts::read(view);
		scroll_list(view, 48.0f * 1000);
		const Counts jump = Counts::read(view) - jump_before;
		MESSAGE(size, " rows, a jump: ", jump.text());
		CHECK_MESSAGE(jump.recycled == 19, "rows recycled by a jump: ", jump.recycled);
		CHECK_MESSAGE((jump.created == 0 && jump.removed == 0), "a jump made ", jump.created, " and removed ", jump.removed);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Binding][Virtual] the rows in view are the rows a plain bind:for makes, at any scroll offset") {
	const Array rows = make_rows(3000);
	HtmlView *virt = make_view(list_body(true), rows, true, Size2(420, 1100));
	HtmlView *plain = make_view(list_body(false), rows, true, Size2(420, 1100));
	check_same_screen(virt, plain, "at the top");
	for (const float y : { 48.0f * 7 + 13.0f, 48.0f * 1500, 48.0f * 1500 + 47.0f, 48.0f * 2989, 1.0e9f, 0.0f, 48.0f * 3.0f }) {
		scroll_list(virt, y);
		scroll_list(plain, y);
		CHECK(list_of(virt)->get_scroll_position().y == list_of(plain)->get_scroll_position().y);
		check_same_screen(virt, plain, vformat("at %s", String::num(y)));
	}
	// Resized: a taller list builds more rows.
	list_of(virt)->set_attribute("style", "height:960px");
	list_of(plain)->set_attribute("style", "height:960px");
	virt->update_now();
	plain->update_now();
	CHECK_MESSAGE(list_of(virt)->get_virtual_range().y - list_of(virt)->get_virtual_range().x >= 20, "after the resize: ", list_of(virt)->get_virtual_range());
	check_same_screen(virt, plain, "after a resize");
	memdelete(virt);
	memdelete(plain);
}

TEST_CASE("[HtmlUI][Binding][Virtual] a model change updates the rows in view, whatever the list's length") {
	const Array rows = make_rows(100000);
	Dictionary model;
	model["rows"] = rows;
	HtmlView *view = make_view(list_body(true), rows);
	scroll_list(view, 48.0f * 500);
	const auto fresh_matches = [&](const String &p_label) {
		HtmlView *fresh = make_view(list_body(true), rows);
		scroll_list(fresh, list_of(view)->get_scroll_position().y);
		CHECK_MESSAGE(row_titles(view) == row_titles(fresh), p_label, ": the rows are not the rows of a fresh view");
		const HashMap<String, String> want = visible_rows(fresh);
		const HashMap<String, String> have = visible_rows(view);
		CHECK_MESSAGE(have.size() == want.size(), p_label, ": rows in view ", have.size(), " against ", want.size());
		for (const KeyValue<String, String> &kv : want) {
			HashMap<String, String>::ConstIterator it = have.find(kv.key);
			CHECK_MESSAGE((it && it->value == kv.value), p_label, ": row ", kv.key, " differs");
		}
		memdelete(fresh);
	};
	{
		Counts before = Counts::read(view);
		Dictionary d = rows[503];
		d["name"] = "renamed";
		view->notify_changed("rows[503].name");
		view->update_now();
		const Counts c = Counts::read(view) - before;
		CHECK_MESSAGE(c.evaluations == 1, "one field of a row in view: ", c.text());
		CHECK_MESSAGE((c.created == 0 && c.recycled == 0), "one field of a row in view: ", c.text());
		fresh_matches("a field of a row in view");
	}
	{
		Counts before = Counts::read(view);
		Dictionary d = rows[99000];
		d["name"] = "far";
		view->notify_changed("rows[99000].name");
		view->update_now();
		const Counts c = Counts::read(view) - before;
		CHECK_MESSAGE(c.evaluations == 0, "a field of a row that is not built: ", c.text());
	}
	{
		Array live = rows;
		const Counts before = Counts::read(view);
		live.insert(0, make_row(1000000)); // the list grows at its front, out of sight: every row's index moves by one
		view->notify_list_changed("rows");
		view->update_now();
		const Counts c = Counts::read(view) - before;
		MESSAGE("an item inserted at the front: ", c.text());
		CHECK_MESSAGE(c.created == 0, "rows made: ", c.created);
		CHECK_MESSAGE(c.recycled <= 2, "rows recycled: ", c.recycled);
		CHECK_MESSAGE(c.evaluations <= 20, "bindings evaluated: ", c.evaluations);
		CHECK_MESSAGE(c.key_evaluations == 19, "keys worked out: ", c.key_evaluations);
		HtmlView *fresh = make_view(list_body(true), live);
		scroll_list(fresh, list_of(view)->get_scroll_position().y);
		CHECK(row_titles(view) == row_titles(fresh));
		memdelete(fresh);
		live.remove_at(0);
		view->notify_list_changed("rows");
		view->update_now();
	}
	{
		// An item removed and one moved inside the window.
		Array live = rows;
		const Variant removed_item = live[505];
		const Counts before = Counts::read(view);
		live.remove_at(505);
		view->notify_list_changed("rows");
		view->update_now();
		const Counts removed = Counts::read(view) - before;
		MESSAGE("an item removed in view: ", removed.text());
		CHECK_MESSAGE((removed.created == 0 && removed.removed == 0), "removing: ", removed.text());
		CHECK_MESSAGE(removed.recycled == 1, "removing recycles one: ", removed.text());
		CHECK_MESSAGE(removed.evaluations <= 8, "removing: ", removed.text());
		HtmlView *fresh = make_view(list_body(true), live);
		scroll_list(fresh, list_of(view)->get_scroll_position().y);
		CHECK(row_titles(view) == row_titles(fresh));
		memdelete(fresh);
		live.insert(505, removed_item);
		view->notify_list_changed("rows");
		view->update_now();
		const Variant a = live[502], b = live[508];
		live[502] = b;
		live[508] = a;
		const Counts moved_before = Counts::read(view);
		view->notify_list_changed("rows");
		view->update_now();
		const Counts moved = Counts::read(view) - moved_before;
		MESSAGE("two items swapped in view: ", moved.text());
		CHECK_MESSAGE((moved.created == 0 && moved.removed == 0 && moved.recycled == 0), "swapping: ", moved.text());
		CHECK_MESSAGE(moved.evaluations <= 4, "swapping: ", moved.text());
		fresh = make_view(list_body(true), live);
		scroll_list(fresh, list_of(view)->get_scroll_position().y);
		CHECK(row_titles(view) == row_titles(fresh));
		memdelete(fresh);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding][Virtual] a list that shrinks to a few rows builds those and no spacer height") {
	Array rows = make_rows(50000);
	HtmlView *view = make_view(list_body(true), rows);
	scroll_list(view, 48.0f * 20000);
	rows.resize(3);
	view->notify_list_changed("rows");
	view->update_now();
	CHECK_MESSAGE(row_titles(view).size() == 3, "rows built: ", row_titles(view).size());
	CHECK_MESSAGE(list_of(view)->get_scroll_position().y == 0, "scroll after the list shrank: ", list_of(view)->get_scroll_position().y);
	CHECK(row_titles(view).has("t0"));
	rows.clear();
	view->notify_list_changed("rows");
	view->update_now();
	CHECK(row_titles(view).is_empty());
	CHECK(list_of(view)->get_scroll_size().y <= list_of(view)->get_client_size().y);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding][Virtual] scroll_to_index puts an item where asked and builds its row") {
	HtmlView *view = make_view(list_body(true), make_rows(100000));
	Ref<HtmlElement> list = list_of(view);
	CHECK(list->scroll_to_index(50000));
	CHECK_MESSAGE(list->get_scroll_position().y == doctest::Approx(48.0f * 50000), "start: ", list->get_scroll_position().y);
	Ref<HtmlElement> at_start = list->get_virtual_row(50000);
	CHECK(at_start.is_valid());
	if (at_start.is_valid()) {
		CHECK(at_start->get_attribute("title") == "t50000");
		CHECK(at_start->get_bounding_rect().position.y == doctest::Approx(list->get_bounding_rect().position.y));
	}
	CHECK(list->scroll_to_index(70000, "end"));
	CHECK_MESSAGE(list->get_scroll_position().y == doctest::Approx(48.0f * 70001 - 480.0f), "end: ", list->get_scroll_position().y);
	CHECK(list->scroll_to_index(70000, "center"));
	CHECK_MESSAGE(list->get_scroll_position().y == doctest::Approx(48.0f * 70000 - 216.0f), "center: ", list->get_scroll_position().y);
	const float before = list->get_scroll_position().y;
	CHECK(list->scroll_to_index(70002, "nearest"));
	CHECK_MESSAGE(list->get_scroll_position().y == before, "nearest, in view: ", list->get_scroll_position().y);
	CHECK(list->scroll_to_index(70020, "nearest"));
	CHECK_MESSAGE(list->get_scroll_position().y == doctest::Approx(48.0f * 70021 - 480.0f), "nearest, below: ", list->get_scroll_position().y);
	CHECK(list->scroll_to_index(99999, "end"));
	CHECK(list->get_virtual_row(99999).is_valid());
	CHECK(!list->scroll_to_index(100000));
	CHECK(!list->scroll_to_index(-1));
	CHECK(list->scroll_to_index(0));
	CHECK(list->get_virtual_range().x == 0);
	// Not a virtual list's container.
	CHECK(!view->query_selector("body")->scroll_to_index(1));
	CHECK(view->query_selector("body")->get_virtual_range() == Vector2i());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding][Virtual] a screen reader is told the real size of the list and the real place of each row") {
	const String body = "<ul id='l'><li bind:for='r in rows' bind:key='r.id' bind:virtual='48px' class='row' bind:attr.title='r.tag'>{{ r.name }}</li></ul>";
	HtmlView *view = make_view(body, make_rows(100000));
	view->add_stylesheet_string("ul#l{margin:0;padding:0;list-style:none} li.row{display:block}");
	view->update_now();
	String text = view->get_accessibility_tree_text();
	CHECK_MESSAGE(text.contains("items=100000"), "the list: ", text.substr(0, 400));
	CHECK_MESSAGE((text.contains("item=1]") || text.contains("item=1 ") || text.contains("item=1,")), "the first row: ", text.substr(0, 600));
	CHECK(text.contains("item=15"));
	CHECK(!text.contains("item=16"));
	list_of(view)->scroll_to_index(60000);
	text = view->get_accessibility_tree_text();
	CHECK_MESSAGE(text.contains("items=100000"), "the list after a scroll");
	CHECK_MESSAGE(text.contains("item=60001"), "the row at 60000 is the 60,001st");
	CHECK(!text.contains("item=1]"));
	memdelete(view);
}

static Ref<InputEventKey> key_event(Key p_key) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_pressed(true);
	return k;
}

static String button_body() {
	return "<div id='l'><template bind:for='r in rows' bind:key='r.id' bind:virtual='48px'><div class='row' bind:attr.title='r.tag'><button bind:text='r.name'></button></div></template></div>";
}

TEST_CASE("[SceneTree][HtmlUI][Binding][Virtual][Input] Tab and the pad step the focus past the rows in view, and the rows follow") {
	TestHtmlUIPadNav::PadMap map;
	HtmlView *view = make_view(button_body(), make_rows(100000));
	view->add_stylesheet_string("button{height:48px;margin:0;display:block}");
	view->update_now();
	Ref<HtmlElement> list = list_of(view);
	view->query_selector(".row button")->focus();
	const auto focused_text = [&]() {
		Ref<HtmlElement> f = view->get_focused_element();
		return f.is_valid() ? f->get_text_content() : String("<none>");
	};
	CHECK(focused_text() == "row 0");
	for (int i = 1; i <= 40; i++) {
		view->gui_input(key_event(Key::TAB));
		view->update_now();
		CHECK_MESSAGE(focused_text() == vformat("row %d", i), "Tab ", i, " gave ", focused_text());
	}
	CHECK_MESSAGE(list->get_scroll_position().y > 0, "the list followed the focus: ", list->get_scroll_position().y);
	Ref<HtmlElement> f = view->get_focused_element();
	const Rect2 port = list->get_bounding_rect();
	const Rect2 at = f->get_bounding_rect();
	CHECK_MESSAGE((at.position.y >= port.position.y - 0.5f && at.position.y + at.size.y <= port.position.y + port.size.y + 0.5f), "the focused row is in view: ", at, " in ", port);
	CHECK_MESSAGE(list->get_virtual_range().y >= 41 + 3, "rows are built ahead of the focus: ", list->get_virtual_range());
	// The pad steps on from there.
	for (int i = 41; i <= 60; i++) {
		view->gui_input(TestHtmlUIPadNav::dpad(JoyButton::DPAD_DOWN, true));
		view->gui_input(TestHtmlUIPadNav::dpad(JoyButton::DPAD_DOWN, false));
		view->update_now();
		CHECK_MESSAGE(focused_text() == vformat("row %d", i), "pad down ", i, " gave ", focused_text());
	}
	// A row that holds the focus is never rebound to another item under it: scrolled far away, the focus is let go.
	scroll_list(view, 48.0f * 9000);
	CHECK_MESSAGE(focused_text() == "<none>", "the focus after the row went: ", focused_text());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding][Virtual] a list of rows set up the other ways: the element form, an overscan, a changed model and a freed list") {
	// The attribute on the repeated element itself, and an overscan of its own.
	HtmlView *view = make_view("<div id='l'><div class='row' bind:for='r in rows' bind:key='r.id' bind:virtual='48px' bind:overscan='1' bind:attr.title='r.tag'>{{ r.name }}</div></div>", make_rows(5000));
	CHECK_MESSAGE(list_of(view)->get_virtual_range() == Vector2i(0, 12), "overscan 1: ", list_of(view)->get_virtual_range());
	// A new model: the rows are made from it.
	Dictionary other;
	other["rows"] = make_rows(30);
	view->set_model(other);
	view->update_now();
	CHECK_MESSAGE(list_of(view)->get_virtual_range() == Vector2i(0, 12), "a new model: ", list_of(view)->get_virtual_range());
	// The page's markup replaced: the list is gone with its spacers and its record.
	view->load_html_string("<p>none</p>");
	view->update_now();
	CHECK(view->query_selector_all("[data-virtual-spacer]").is_empty());
	CHECK(view->query_selector_all(".row").is_empty());
	memdelete(view);
	// Unkeyed: rows are matched by their place.
	HtmlView *unkeyed = make_view("<div id='l'><div class='row' bind:for='r in rows' bind:virtual='48px' bind:attr.title='r.tag'>{{ r.name }}</div></div>", make_rows(5000));
	scroll_list(unkeyed, 48.0f * 300);
	const Counts before = Counts::read(unkeyed);
	scroll_list(unkeyed, 48.0f * 301);
	const Counts one = Counts::read(unkeyed) - before;
	CHECK_MESSAGE((one.recycled == 1 && one.created == 0 && one.removed == 0), "unkeyed, one row down: ", one.text());
	CHECK(row_titles(unkeyed).has("t297"));
	memdelete(unkeyed);
}

static double median_of(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

// Timing goes through the build queue (pb proc media-bench): the same binary twice, HTML_UI_BENCH_631 = "plain" or "virtual", on the 5,000-row list of the
// list bench screen (and, virtual only, on 100,000). Does nothing when the variable is not set.
TEST_CASE("[HtmlUI][Bench631] a long list: the first update, a row of scroll and an item at the front (task 631)") {
	const String mode = OS::get_singleton()->get_environment("HTML_UI_BENCH_631");
	if (mode.is_empty()) {
		return;
	}
	const bool use_virtual = mode == "virtual";
	String result; // one line, so a bench harness reading the last JSON line finds every size
	for (const int size : { 5000, 100000 }) {
		if (size > 5000 && !use_virtual) {
			continue;
		}
		const Array rows = make_rows(size);
		Vector<double> firsts, scrolls, inserts;
		int64_t nodes = 0;
		for (int round = 0; round < 7; round++) {
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			HtmlView *view = make_view(list_body(use_virtual), rows);
			if (round > 0) {
				firsts.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
			}
			nodes = view->get_dom().get_live_node_count();
			if (round == 6) {
				for (int i = 0; i < 40; i++) {
					list_of(view)->scroll_to(Vector2(0, 48.0f * (200 + i)));
					const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
					view->update_now();
					scrolls.push_back(double(OS::get_singleton()->get_ticks_usec() - t1));
				}
				Array live = rows;
				for (int i = 0; i < 10; i++) {
					live.insert(0, make_row(10000000 + i));
					const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
					view->notify_list_changed("rows");
					view->update_now();
					inserts.push_back(double(OS::get_singleton()->get_ticks_usec() - t2));
				}
			}
			memdelete(view);
		}
		result += vformat("%s\"b631_%d\":{\"first_us\":%.1f,\"scroll_us\":%.1f,\"insert_us\":%.1f,\"nodes\":%d}", result.is_empty() ? "" : ",", size, median_of(firsts), median_of(scrolls), median_of(inserts), nodes);
	}
	print_line("BENCH_RESULT {" + result + "}");
}

} // namespace TestHtmlUIVirtualList
